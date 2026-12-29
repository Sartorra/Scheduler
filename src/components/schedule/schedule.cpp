#include "schedule.h"

#include "auto_sync.h"
#include "local_time.h"
#include "features/entry_time.h"
#include "features/push_back.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <ctime>
#include <iostream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace scheduler::components {
namespace {

std::string format_time_label(std::int64_t epoch_seconds) {
    const std::tm local_tm = to_local_tm(static_cast<std::time_t>(epoch_seconds));
    char buffer[16];
    std::strftime(buffer, sizeof(buffer), "%I:%M %p", &local_tm);
    return std::string(buffer);
}

slint::SharedString format_date_label(std::int64_t day_offset) {
    if (day_offset == 0) {
        return slint::SharedString("Today");
    }
    if (day_offset == 1) {
        return slint::SharedString("Tomorrow");
    }
    if (day_offset == -1) {
        return slint::SharedString("Yesterday");
    }

    const std::tm local_tm = to_local_tm(static_cast<std::time_t>(compute_day_start_epoch(day_offset)));
    char buffer[16];
    const bool this_year = local_tm.tm_year == to_local_tm(std::time(nullptr)).tm_year;
    std::strftime(buffer, sizeof(buffer), this_year ? "%b %d" : "%b %d, %Y", &local_tm);
    return slint::SharedString(buffer);
}

// The calendar stays within what mktime handles on every platform.
constexpr int kFirstCalendarMonth = 1971 * 12;
constexpr int kLastCalendarMonth = 2999 * 12 + 11;

// Days from today to the 1st of a month counted as year * 12 + (month - 1).
std::int64_t first_day_of(int months) {
    return day_offset_of(months / 12, months % 12 + 1, 1);
}

// Six weeks from Sunday, with the month's days that any entry overlaps marked.
std::shared_ptr<slint::VectorModel<CalendarDay>> build_month(
    int months, const std::vector<scheduler::schedule_handler::ScheduleEntry>& entries)
{
    const std::int64_t first = first_day_of(months);
    const int length = static_cast<int>(first_day_of(months + 1) - first);
    const int lead = to_local_tm(static_cast<std::time_t>(compute_local_epoch(first, 12, 0))).tm_wday;

    std::vector<CalendarDay> cells(42);
    for (int day = 1; day <= length; ++day) {
        const std::int64_t offset = first + day - 1;
        const std::int64_t start = compute_day_start_epoch(offset);
        const std::int64_t end = compute_day_start_epoch(offset + 1) - 1;

        CalendarDay& cell = cells[lead + day - 1];
        cell.day = day;
        cell.is_today = offset == 0;
        cell.has_events = std::any_of(entries.begin(), entries.end(), [&](const auto& entry) {
            const auto span = scheduler::features::local_span(entry);
            return span.end >= start && span.start <= end;
        });
    }
    return std::make_shared<slint::VectorModel<CalendarDay>>(std::move(cells));
}

// A fixed palette, cycled by position in the agenda: the server has no
// concept of a category color for an entry.
constexpr std::array<std::uint32_t, 5> kPalette = {
    0xff3b82f6, 0xff10b981, 0xfff59e0b, 0xffef4444, 0xff8b5cf6,
};

std::vector<ScheduleItem> map_entries_to_items(std::vector<scheduler::schedule_handler::ScheduleEntry> entries) {
    std::stable_sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
        return scheduler::features::local_span(a).start < scheduler::features::local_span(b).start;
    });

    std::vector<ScheduleItem> items;
    items.reserve(entries.size());
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto& entry = entries[i];
        ScheduleItem item;
        item.id = slint::SharedString(entry.schedule_id);
        item.title = slint::SharedString(entry.title);
        item.time_range = slint::SharedString(scheduler::features::time_info(entry).all_day ? std::string("All day")
            : format_time_label(entry.start_epoch) + " - " + format_time_label(entry.end_epoch));
        item.location = slint::SharedString(entry.description);
        item.category_color = slint::Color::from_argb_encoded(kPalette[i % kPalette.size()]);
        item.completed = false;
        const auto push = scheduler::features::PushBackFeature().read(entry).value_or(scheduler::features::PushBack{});
        std::string push_label;
        if (push.max >= 0) {
            push_label = "Pushed " + std::to_string(push.count) + " of " + std::to_string(push.max);
        } else if (push.count > 0) {
            push_label = "Pushed " + std::to_string(push.count) + (push.count == 1 ? " time" : " times");
        }
        item.push_label = slint::SharedString(push_label);
        item.can_push = !push.limit_reached();
        items.push_back(std::move(item));
    }
    return items;
}

// An all-day entry made in another zone can lie this far outside its own date.
constexpr std::int64_t kZoneMargin = 2 * 24 * 60 * 60;

// The entries that take up part of the window on this device's calendar.
std::vector<scheduler::schedule_handler::ScheduleEntry> within(
    std::vector<scheduler::schedule_handler::ScheduleEntry> entries, std::int64_t start, std::int64_t end)
{
    std::erase_if(entries, [&](const auto& entry) {
        const auto span = scheduler::features::local_span(entry);
        return span.end < start || span.start > end;
    });
    return entries;
}

bool same_entries(
    const std::vector<scheduler::schedule_handler::ScheduleEntry>& a,
    const std::vector<scheduler::schedule_handler::ScheduleEntry>& b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const auto& x, const auto& y) {
        return x.schedule_id == y.schedule_id && x.version == y.version
            && x.title == y.title && x.description == y.description
            && x.start_epoch == y.start_epoch && x.end_epoch == y.end_epoch
            && x.misc_data == y.misc_data;
    });
}

}

ScheduleController::ScheduleController(slint::ComponentHandle<AppWindow> ui, scheduler::schedule_handler::ScheduleService& schedule_service,
    ConfirmController& confirm, scheduler::settings::SettingsService& settings,
    const scheduler::features::EntryFormFeatures& features)
    : ui_(ui), schedule_service_(schedule_service), confirm_(confirm), settings_(settings),
      draft_fields_(features, settings, false) {

    ui->set_draft_fields(draft_fields_.model());
    ui->on_draft_field_edited([this](slint::SharedString key, slint::SharedString value) {
        draft_fields_.set_value(std::string(key), std::string(value));
    });
    for (const auto& feature : features) {
        if (!feature->setting().empty()) {
            settings_.on_change(feature->setting(), [this](bool) { draft_fields_.rebuild(); });
        }
    }

    ui->on_refresh_schedule([this]() {
        refresh_current_day(browse_mode());
    });

    ui->on_prev_day([this]() {
        day_offset_ -= 1;
        update_date_label();
        refresh_current_day(browse_mode());
    });

    ui->on_next_day([this]() {
        day_offset_ += 1;
        update_date_label();
        refresh_current_day(browse_mode());
    });

    ui->on_today_requested([this]() {
        show_day(0, browse_mode());
    });

    ui->on_date_selected([this](const auto& date) {
        show_day(day_offset_of(date.year, date.month, date.day), browse_mode());
    });

    ui->on_calendar_opened([this]() {
        const std::tm viewed = to_local_tm(static_cast<std::time_t>(compute_day_start_epoch(day_offset_)));
        show_month((viewed.tm_year + 1900) * 12 + viewed.tm_mon);
    });

    ui->on_calendar_month_step([this](int months) {
        show_month(std::clamp(calendar_months_ + months, kFirstCalendarMonth, kLastCalendarMonth));
    });

    ui->on_add_event_requested([this]() {
        add_entry();
    });

    settings_.on_change(kAutoSyncSetting, [this](bool on) {
        auto ui = ui_.lock();
        if (!ui || !(*ui)->get_is_authenticated()) {
            return;
        }
        if (on) {
            refresh_current_day();
        } else if (refresh_listener_) {
            // What follows the agenda, such as reminders, stops checking too.
            refresh_listener_();
        }
    });
    settings_.on_change(scheduler::features::kPushBackSetting, [this](bool on) {
        if (auto ui = ui_.lock()) {
            (*ui)->set_show_push_back(on);
            (*ui)->set_push_error("");
        }
    });
    ui->set_show_push_back(settings_.get(scheduler::features::kPushBackSetting));

    auto_sync_timer_.start(slint::TimerMode::Repeated, std::chrono::minutes(15), [this]() {
        if (settings_.get(kAutoSyncSetting)) {
            refresh_current_day();
        }
    });

    update_date_label();
    refresh_current_day(browse_mode());
}

scheduler::schedule_handler::SyncMode ScheduleController::browse_mode() const {
    using scheduler::schedule_handler::SyncMode;
    return settings_.get(kAutoSyncSetting) ? SyncMode::Check : SyncMode::Saved;
}

std::optional<scheduler::schedule_handler::ScheduleEntry> ScheduleController::shown_entry(const std::string& schedule_id) const {
    for (const auto& entry : shown_entries_) {
        if (entry.schedule_id == schedule_id) {
            return entry;
        }
    }
    return std::nullopt;
}

void ScheduleController::show_day(std::int64_t day_offset, scheduler::schedule_handler::SyncMode mode) {
    day_offset_ = day_offset;
    update_date_label();
    refresh_current_day(mode);
}

void ScheduleController::on_refresh(std::function<void()> listener) {
    refresh_listener_ = std::move(listener);
}

void ScheduleController::update_date_label() {
    auto ui = ui_.lock();
    if (!ui) {
        return;
    }
    (*ui)->set_current_date_label(format_date_label(day_offset_));
    (*ui)->set_viewed_is_today(day_offset_ == 0);
    (*ui)->set_push_error("");

    const std::tm viewed = to_local_tm(static_cast<std::time_t>(compute_day_start_epoch(day_offset_)));
    auto date = (*ui)->get_viewed_date();
    date.year = viewed.tm_year + 1900;
    date.month = viewed.tm_mon + 1;
    date.day = viewed.tm_mday;
    (*ui)->set_viewed_date(date);
}

void ScheduleController::show_month(int months) {
    auto ui = ui_.lock();
    if (!ui) {
        return;
    }
    calendar_months_ = months;

    std::tm first{};
    first.tm_year = months / 12 - 1900;
    first.tm_mon = months % 12;
    first.tm_mday = 1;
    char heading[32];
    std::strftime(heading, sizeof(heading), "%b %Y", &first);

    (*ui)->set_calendar_heading(slint::SharedString(heading));
    (*ui)->set_calendar_year(months / 12);
    (*ui)->set_calendar_month(months % 12 + 1);
    // Unmarked until the sync below returns.
    (*ui)->set_calendar_days(build_month(months, {}));

    const std::uint64_t request = ++last_month_request_;
    if (!(*ui)->get_is_authenticated()) {
        return;
    }
    const std::int64_t start_epoch = compute_day_start_epoch(first_day_of(months));
    const std::int64_t end_epoch = compute_day_start_epoch(first_day_of(months + 1)) - 1;
    const std::string username((*ui)->get_current_username());

    std::thread([this, start_epoch, end_epoch, months, request, username, mode = browse_mode()]() {
        auto result = schedule_service_.sync_schedule(start_epoch - kZoneMargin, end_epoch + kZoneMargin, mode);

        slint::invoke_from_event_loop([this, result = std::move(result), months, request, username]() {
            auto ui = ui_.lock();
            // Another month was asked for, or the account changed, since this sync started.
            if (!ui || request != last_month_request_ || !(*ui)->get_is_authenticated()
                || std::string((*ui)->get_current_username()) != username) {
                return;
            }
            if (!result.success) {
                std::cerr << "Calendar sync failed: " << result.error.message << std::endl;
                return;
            }
            (*ui)->set_calendar_days(build_month(months, result.entries));
        });
    }).detach();
}

void ScheduleController::refresh_current_day(scheduler::schedule_handler::SyncMode mode) {
    auto ui = ui_.lock();
    if (!ui) {
        return;
    }
    (*ui)->set_is_syncing(true);

    const std::int64_t start_epoch = compute_day_start_epoch(day_offset_);
    const std::int64_t end_epoch = compute_day_start_epoch(day_offset_ + 1) - 1;

    const std::uint64_t request = ++last_request_;
    const std::int64_t day_offset = day_offset_;
    const std::string username((*ui)->get_current_username());

    std::thread([this, start_epoch, end_epoch, request, day_offset, username, mode]() {
        auto result = schedule_service_.sync_schedule(start_epoch - kZoneMargin, end_epoch + kZoneMargin, mode);
        result.entries = within(std::move(result.entries), start_epoch, end_epoch);

        slint::invoke_from_event_loop([this, result = std::move(result), request, day_offset, username]() {
            auto ui = ui_.lock();
            if (!ui) {
                return;
            }
            (*ui)->set_is_syncing(false);
            // Only now, so that it sees what this sync fetched.
            if (refresh_listener_) {
                refresh_listener_();
            }

            // Signed out, or switched accounts, since this sync started.
            if (!(*ui)->get_is_authenticated() || std::string((*ui)->get_current_username()) != username) {
                return;
            }

            if (!result.success) {
                std::cerr << "Schedule sync failed: " << result.error.message << std::endl;
                return;
            }

            // Without a PIN here, an event that won't open means one was set elsewhere.
            if ((*ui)->get_no_pin() && std::any_of(result.entries.begin(), result.entries.end(),
                    [](const auto& entry) { return entry.unreadable; })) {
                (*ui)->invoke_pin_needed();
            }

            if (request > newest_applied_) {
                newest_applied_ = request;
                // An open "older sync" question is about results that are now outdated.
                confirm_.dismiss_question(older_sync_question_);
                show_entries(result.entries);
                return;
            }

            if (same_entries(result.entries, shown_entries_)) {
                return;
            }

            std::string question = "An older sync";
            if (day_offset != day_offset_) {
                question += " for " + std::string(format_date_label(day_offset));
            }
            question += " just finished. Overwrite the newer results?";

            older_sync_question_ = confirm_.ask(question, [this, entries = result.entries]() {
                show_entries(entries);
            });
        });
    }).detach();
}

void ScheduleController::reset_draft() {
    draft_fields_.reset();
    if (auto ui = ui_.lock()) {
        (*ui)->set_draft_title("");
        (*ui)->set_draft_date({});
        (*ui)->set_draft_all_day(false);
        (*ui)->set_draft_start(-1);
        (*ui)->set_draft_end(-1);
        (*ui)->set_draft_end_chosen(false);
        (*ui)->set_draft_location("");
        (*ui)->set_draft_zone("");
        (*ui)->set_add_error("");
    }
}

void ScheduleController::add_entry() {
    auto ui = ui_.lock();
    if (!ui || (*ui)->get_is_saving()) {
        return;
    }
    (*ui)->set_add_error("");

    if (!(*ui)->get_is_authenticated()) {
        (*ui)->invoke_close_quick_add();
        (*ui)->invoke_show_login();
        return;
    }

    const auto date = (*ui)->get_draft_date();
    scheduler::features::EntryTimes times;
    times.info.all_day = (*ui)->get_draft_all_day();
    times.info.zone = std::string((*ui)->get_draft_zone());
    // With no date picked, it goes on the day being viewed.
    const auto viewed = (*ui)->get_viewed_date();
    const auto& picked = date.year == 0 ? viewed : date;
    times.day = scheduler::timezones::day_number({picked.year, picked.month, picked.day});
    times.start_minutes = (*ui)->get_draft_start();
    times.end_minutes = (*ui)->get_draft_end();

    scheduler::schedule_handler::ScheduleEntry draft;
    if (!scheduler::features::write_times(draft, times)) {
        (*ui)->set_add_error("The time couldn't be saved.");
        return;
    }
    if (draft.end_epoch <= draft.start_epoch) {
        (*ui)->set_add_error("The end time must be after the start time.");
        return;
    }
    if (const auto error = draft_fields_.apply(draft)) {
        (*ui)->set_add_error(slint::SharedString(*error));
        return;
    }
    const std::string title((*ui)->get_draft_title());
    const std::string location((*ui)->get_draft_location());
    const std::int64_t start_epoch = draft.start_epoch;
    const std::int64_t end_epoch = draft.end_epoch;
    // The day of this device's calendar it lands on.
    const std::int64_t day = day_of(scheduler::features::local_span(draft).start);

    (*ui)->set_is_saving(true);
    const std::uint64_t save = ++last_save_;
    const std::string username((*ui)->get_current_username());

    std::thread([this, title, location, misc_data = draft.misc_data, start_epoch, end_epoch, day, save, username]() {
        auto result = schedule_service_.create_entry(title, start_epoch, end_epoch, location, misc_data);

        slint::invoke_from_event_loop([this, result = std::move(result), day, save, username]() {
            auto ui = ui_.lock();
            if (!ui) {
                return;
            }

            // Sign-out resets is-saving, so a reply from before it is ignored.
            if (save != last_save_ || !(*ui)->get_is_saving() || std::string((*ui)->get_current_username()) != username) {
                return;
            }
            (*ui)->set_is_saving(false);

            if (!result.success) {
                std::cerr << "Failed to create schedule entry: " << result.error.message << std::endl;
                (*ui)->set_add_error(slint::SharedString(result.error.message));
                return;
            }

            reset_draft();
            (*ui)->invoke_close_quick_add();
            // Show the day the event landed on.
            show_day(day);
        });
    }).detach();
}

void ScheduleController::show_entries(const std::vector<scheduler::schedule_handler::ScheduleEntry>& entries) {
    auto ui = ui_.lock();
    if (!ui) {
        return;
    }
    shown_entries_ = entries;
    (*ui)->set_schedule_items(std::make_shared<slint::VectorModel<ScheduleItem>>(map_entries_to_items(entries)));
}

}
