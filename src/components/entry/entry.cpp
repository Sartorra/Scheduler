#include "entry.h"

#include "components/reminder_choice.h"
#include "components/schedule/local_time.h"

#include <algorithm>
#include <iostream>
#include <thread>
#include <utility>

namespace scheduler::components {
namespace {

using scheduler::schedule_handler::ScheduleEntry;
using scheduler::schedule_handler::ScheduleError;

std::tm local_tm_of(std::int64_t epoch) {
    return to_local_tm(static_cast<std::time_t>(epoch));
}

int minutes_of(std::int64_t epoch) {
    const std::tm tm = local_tm_of(epoch);
    return tm.tm_hour * 60 + tm.tm_min;
}

}

EntryController::EntryController(slint::ComponentHandle<AppWindow> ui, scheduler::schedule_handler::ScheduleService& schedule_service,
    ScheduleController& schedule, ConfirmController& confirm, const scheduler::settings::SettingsService& settings)
    : ui_(ui), schedule_service_(schedule_service), schedule_(schedule), confirm_(confirm), settings_(settings) {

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

int EntryController::saved_reminder_index() const {
    return reminder_index(reminder_.read(base_).value_or(scheduler::features::Reminder{}).minutes);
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
    const std::tm start = local_tm_of(base_.start_epoch);
    auto date = (*ui)->get_edit_date();
    date.year = start.tm_year + 1900;
    date.month = start.tm_mon + 1;
    date.day = start.tm_mday;

    (*ui)->set_edit_title(slint::SharedString(base_.title));
    (*ui)->set_edit_date(date);
    (*ui)->set_edit_start(minutes_of(base_.start_epoch));
    (*ui)->set_edit_end(minutes_of(base_.end_epoch));
    (*ui)->set_edit_location(slint::SharedString(base_.description));
    (*ui)->set_edit_reminder(saved_reminder_index());

    const std::int64_t span = day_of(base_.end_epoch) - day_of(base_.start_epoch);
    std::string hint;
    if (span > 0) {
        hint = "Ends " + std::to_string(span) + (span == 1 ? " day" : " days") + " after it starts.";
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
    const int start_minutes = (*ui)->get_edit_start();
    const int end_minutes = (*ui)->get_edit_end();
    const std::int64_t old_day = day_of(base_.start_epoch);
    const std::int64_t day = day_offset_of(date.year, date.month, date.day);
    const std::int64_t end_day = day + (day_of(base_.end_epoch) - old_day);

    ScheduleEntry updated = base_;
    updated.title = std::string((*ui)->get_edit_title());
    updated.description = std::string((*ui)->get_edit_location());
    // An untouched time keeps its exact value, seconds included.
    const bool start_changed = day != old_day || start_minutes != minutes_of(base_.start_epoch);
    const bool end_changed = day != old_day || end_minutes != minutes_of(base_.end_epoch);
    if (start_changed) {
        updated.start_epoch = compute_local_epoch(day, start_minutes / 60, start_minutes % 60);
    }
    if (end_changed) {
        updated.end_epoch = compute_local_epoch(end_day, end_minutes / 60, end_minutes % 60);
    }
    if ((start_changed || end_changed) && updated.end_epoch <= updated.start_epoch) {
        (*ui)->set_edit_error("The end time must be after the start time.");
        return;
    }

    // Moving to a later day is a push back, and is held to the same limit.
    if (day > old_day && settings_.get(scheduler::features::kPushBackSetting)) {
        if (push_back_.read(base_).value_or(scheduler::features::PushBack{}).limit_reached()) {
            (*ui)->set_edit_error("This event can't be pushed back any more.");
            return;
        }
        if (!push_back_.record_push(updated, base_.start_epoch)) {
            (*ui)->set_edit_error("The push back couldn't be recorded, so the event was not saved.");
            return;
        }
    }

    // An untouched choice leaves misc_data exactly as it was.
    const int reminder = (*ui)->get_edit_reminder();
    if (settings_.get(scheduler::features::kRemindersSetting) && reminder != saved_reminder_index()
        && !reminder_.write(updated, {kReminderMinutes.at(reminder)})) {
        (*ui)->set_edit_error("The reminder couldn't be saved.");
        return;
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
