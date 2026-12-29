#include "entry.h"

#include "components/schedule/local_time.h"

#include <algorithm>
#include <iostream>
#include <thread>
#include <utility>

namespace scheduler::components {
namespace {

using scheduler::schedule_handler::ScheduleEntry;
using scheduler::schedule_handler::ScheduleError;

}

EntryController::EntryController(slint::ComponentHandle<AppWindow> ui, scheduler::schedule_handler::ScheduleService& schedule_service,
    ScheduleController& schedule, ConfirmController& confirm, scheduler::settings::SettingsService& settings,
    const scheduler::features::EntryFormFeatures& features)
    : ui_(ui), schedule_service_(schedule_service), schedule_(schedule), confirm_(confirm),
      fields_(features, settings, true) {

    ui->set_edit_fields(fields_.model());
    ui->on_edit_field_edited([this](slint::SharedString key, slint::SharedString value) {
        fields_.set_value(std::string(key), std::string(value));
    });
    for (const auto& feature : features) {
        if (!feature->setting().empty()) {
            settings.on_change(feature->setting(), [this](bool) { fields_.rebuild(); });
        }
    }

    ui->on_entry_open_requested([this](slint::SharedString id) {
        open(std::string(id));
    });
    ui->on_entry_save_requested([this]() {
        save();
    });
    ui->on_entry_delete_requested([this]() {
        ask_delete();
    });
}

void EntryController::open(const std::string& schedule_id) {
    auto ui = ui_.lock();
    auto entry = schedule_.shown_entry(schedule_id);
    if (!ui || !entry) {
        return;
    }
    ++session_;
    base_ = std::move(*entry);
    (*ui)->set_edit_error("");
    (*ui)->set_is_entry_busy(false);
    (*ui)->set_is_entry_deleting(false);
    fill_form();
    (*ui)->invoke_show_entry();
}

void EntryController::fill_form() {
    auto ui = ui_.lock();
    if (!ui) {
        return;
    }
    const auto times = scheduler::features::read_times(base_);
    const auto start = scheduler::timezones::date_of(times.day);
    auto date = (*ui)->get_edit_date();
    date.year = start.year;
    date.month = start.month;
    date.day = start.day;

    (*ui)->set_edit_title(slint::SharedString(base_.title));
    (*ui)->set_edit_date(date);
    (*ui)->set_edit_all_day(times.info.all_day);
    // An all-day event has no times to show if it is made a timed one.
    (*ui)->set_edit_start(times.info.all_day ? -1 : times.start_minutes);
    (*ui)->set_edit_end(times.info.all_day ? -1 : times.end_minutes);
    (*ui)->set_edit_zone(slint::SharedString(times.info.zone));
    (*ui)->set_edit_location(slint::SharedString(base_.description));
    fields_.load(base_);

    std::string hint;
    if (times.span_days > 0) {
        hint = "Ends " + std::to_string(times.span_days) + (times.span_days == 1 ? " day" : " days") + " after it starts.";
    }
    (*ui)->set_edit_hint(slint::SharedString(hint));
}

void EntryController::save() {
    auto ui = ui_.lock();
    if (!ui || (*ui)->get_is_entry_busy()) {
        return;
    }
    (*ui)->set_edit_error("");

    const auto date = (*ui)->get_edit_date();
    const auto saved = scheduler::features::read_times(base_);
    scheduler::features::EntryTimes times = saved;
    times.info.all_day = (*ui)->get_edit_all_day();
    times.info.zone = std::string((*ui)->get_edit_zone());
    times.day = scheduler::timezones::day_number({date.year, date.month, date.day});
    times.start_minutes = (*ui)->get_edit_start();
    times.end_minutes = (*ui)->get_edit_end();
    if (times.info.all_day) {
        times.span_days = 0;
    }

    ScheduleEntry updated = base_;
    updated.title = std::string((*ui)->get_edit_title());
    updated.description = std::string((*ui)->get_edit_location());
    // Untouched times keep their exact values, seconds included.
    const bool times_changed = times.info.all_day != saved.info.all_day || times.info.zone != saved.info.zone
        || times.day != saved.day
        || (!times.info.all_day && (times.start_minutes != saved.start_minutes || times.end_minutes != saved.end_minutes));
    if (times_changed) {
        if (!scheduler::features::write_times(updated, times)) {
            (*ui)->set_edit_error("The time couldn't be saved.");
            return;
        }
        if (updated.end_epoch <= updated.start_epoch) {
            (*ui)->set_edit_error("The end time must be after the start time.");
            return;
        }
    }

    if (const auto error = fields_.apply_changes(updated, base_)) {
        (*ui)->set_edit_error(slint::SharedString(*error));
        return;
    }

    // Days of this device's calendar, which the agenda goes by.
    const std::int64_t old_day = day_of(scheduler::features::local_span(base_).start);
    const std::int64_t day = day_of(scheduler::features::local_span(updated).start);
    // Moving to a later day is a push back, and is held to the same limit.
    if (day > old_day) {
        if (const auto error = fields_.moved(updated, base_.start_epoch)) {
            (*ui)->set_edit_error(slint::SharedString(*error));
            return;
        }
    }

    (*ui)->set_is_entry_deleting(false);
    (*ui)->set_is_entry_busy(true);
    const std::uint64_t session = session_;
    const std::string username((*ui)->get_current_username());
    const bool moved = day != old_day;

    std::thread([this, updated = std::move(updated), session, username, moved, day]() {
        auto result = schedule_service_.update_entry(updated);

        slint::invoke_from_event_loop([this, result = std::move(result), session, username, moved, day]() {
            auto ui = ui_.lock();
            if (!ui || !(*ui)->get_is_authenticated() || std::string((*ui)->get_current_username()) != username) {
                return;
            }
            const bool current = is_current(session, username);
            if (current) {
                (*ui)->set_is_entry_busy(false);
            }
            if (!result.success) {
                std::cerr << "Failed to change schedule entry: " << result.error.message << std::endl;
                if (current) {
                    handle_error(result.error);
                }
                return;
            }
            if (current) {
                (*ui)->invoke_close_entry();
            }
            if (moved) {
                schedule_.show_day(day);
            } else {
                schedule_.refresh_current_day();
            }
        });
    }).detach();
}

void EntryController::ask_delete() {
    auto ui = ui_.lock();
    if (!ui || (*ui)->get_is_entry_busy()) {
        return;
    }
    const std::uint64_t session = session_;
    const std::string username((*ui)->get_current_username());
    confirm_.ask("Delete this event?", [this, session, username]() {
        if (is_current(session, username)) {
            remove();
        }
    });
}

void EntryController::remove() {
    auto ui = ui_.lock();
    if (!ui || (*ui)->get_is_entry_busy()) {
        return;
    }
    (*ui)->set_edit_error("");
    (*ui)->set_is_entry_deleting(true);
    (*ui)->set_is_entry_busy(true);
    const std::uint64_t session = session_;
    const std::string username((*ui)->get_current_username());

    std::thread([this, id = base_.schedule_id, version = base_.version, session, username]() {
        auto result = schedule_service_.delete_entry(id, version);

        slint::invoke_from_event_loop([this, result = std::move(result), session, username]() {
            auto ui = ui_.lock();
            if (!ui || !(*ui)->get_is_authenticated() || std::string((*ui)->get_current_username()) != username) {
                return;
            }
            const bool current = is_current(session, username);
            if (current) {
                (*ui)->set_is_entry_busy(false);
            }
            if (!result.success) {
                std::cerr << "Failed to delete schedule entry: " << result.error.message << std::endl;
                if (current) {
                    handle_error(result.error);
                }
                return;
            }
            if (current) {
                (*ui)->invoke_close_entry();
            }
            schedule_.refresh_current_day();
        });
    }).detach();
}

void EntryController::handle_error(const ScheduleError& error) {
    auto ui = ui_.lock();
    if (!ui) {
        return;
    }
    if (error.http_status == 404) {
        close_as_gone();
    } else if (error.http_status == 409) {
        reload();
    } else {
        (*ui)->set_edit_error(slint::SharedString(error.message));
    }
}

// The server has no route for a single entry, so the whole schedule is fetched.
void EntryController::reload() {
    auto ui = ui_.lock();
    if (!ui) {
        return;
    }
    (*ui)->set_is_entry_deleting(false);
    (*ui)->set_is_entry_busy(true);
    const std::uint64_t session = session_;
    const std::string username((*ui)->get_current_username());

    std::thread([this, id = base_.schedule_id, session, username]() {
        auto result = schedule_service_.get_entries();

        slint::invoke_from_event_loop([this, result = std::move(result), id, session, username]() {
            auto ui = ui_.lock();
            if (!ui || !is_current(session, username)) {
                return;
            }
            (*ui)->set_is_entry_busy(false);
            if (!result.success) {
                (*ui)->set_edit_error(slint::SharedString("This event changed elsewhere, and reloading it failed: "
                    + result.error.message));
                return;
            }
            const auto latest = std::find_if(result.entries.begin(), result.entries.end(), [&](const ScheduleEntry& entry) {
                return entry.schedule_id == id;
            });
            if (latest == result.entries.end()) {
                close_as_gone();
                return;
            }
            schedule_.refresh_current_day();
            confirm_.ask("This event was changed elsewhere. Reload it and lose your edits?",
                [this, entry = *latest, session, username]() {
                    auto ui = ui_.lock();
                    if (!ui || !is_current(session, username)) {
                        return;
                    }
                    base_ = entry;
                    fill_form();
                },
                [this, entry = *latest, session, username]() {
                    auto ui = ui_.lock();
                    if (!ui || !is_current(session, username)) {
                        return;
                    }
                    base_ = entry;
                    (*ui)->set_edit_error("Changed elsewhere. Save or Delete again to overwrite that change.");
                });
        });
    }).detach();
}

void EntryController::close_as_gone() {
    if (auto ui = ui_.lock()) {
        (*ui)->invoke_close_entry();
    }
    schedule_.refresh_current_day();
}

bool EntryController::is_current(std::uint64_t session, const std::string& username) const {
    auto ui = ui_.lock();
    return ui && session == session_ && (*ui)->get_is_authenticated()
        && std::string((*ui)->get_current_username()) == username;
}

}
