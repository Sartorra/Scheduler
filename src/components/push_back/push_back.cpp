#include "push_back.h"

#include "components/schedule/local_time.h"

#include <iostream>
#include <thread>
#include <utility>

namespace scheduler::components {
namespace {

using scheduler::schedule_handler::ScheduleEntry;

// The same wall-clock time, seconds included, on another day.
std::int64_t on_day(std::int64_t epoch, std::int64_t day) {
    const std::tm tm = to_local_tm(static_cast<std::time_t>(epoch));
    return compute_local_epoch(day, tm.tm_hour, tm.tm_min) + tm.tm_sec;
}

}

PushBackController::PushBackController(slint::ComponentHandle<AppWindow> ui,
    scheduler::schedule_handler::ScheduleService& schedule_service, ScheduleController& schedule)
    : ui_(ui), schedule_service_(schedule_service), schedule_(schedule) {

    ui->on_push_next_day_requested([this](slint::SharedString id) {
        if (const auto entry = schedule_.shown_entry(std::string(id))) {
            push(entry->schedule_id, day_of(entry->start_epoch) + 1);
        }
    });
    ui->on_push_date_requested([this](slint::SharedString id) {
        pick_date(std::string(id));
    });
    ui->on_push_date_selected([this](slint::SharedString id, const auto& date) {
        push(std::string(id), day_offset_of(date.year, date.month, date.day));
    });
}

void PushBackController::pick_date(const std::string& schedule_id) {
    auto ui = ui_.lock();
    const auto entry = schedule_.shown_entry(schedule_id);
    if (!ui || !entry) {
        return;
    }
    const std::tm next = to_local_tm(static_cast<std::time_t>(
        compute_local_epoch(day_of(entry->start_epoch) + 1, 12, 0)));
    auto date = (*ui)->get_push_date();
    date.year = next.tm_year + 1900;
    date.month = next.tm_mon + 1;
    date.day = next.tm_mday;
    (*ui)->set_push_date(date);
    (*ui)->set_push_id(slint::SharedString(schedule_id));
    (*ui)->invoke_show_push_picker();
}

void PushBackController::push(const std::string& schedule_id, std::int64_t day) {
    auto ui = ui_.lock();
    const auto entry = schedule_.shown_entry(schedule_id);
    if (!ui || !entry || (*ui)->get_is_pushing()) {
        return;
    }
    (*ui)->set_push_error("");

    const auto fail = [&](const char* message) {
        (*ui)->set_push_error(slint::SharedString(message));
    };
    if (entry->unreadable) {
        return fail("This event is garbled, so it can't be changed.");
    }
    if (push_back_.read(*entry).value_or(scheduler::features::PushBack{}).limit_reached()) {
        return fail("This event can't be pushed back any more.");
    }
    const std::int64_t old_day = day_of(entry->start_epoch);
    if (day <= old_day) {
        return fail("Pick a date after the one the event is on.");
    }

    ScheduleEntry updated = *entry;
    updated.start_epoch = on_day(entry->start_epoch, day);
    updated.end_epoch = on_day(entry->end_epoch, day + (day_of(entry->end_epoch) - old_day));
    // A clock change on the new day could put the end before the start.
    if (updated.end_epoch < updated.start_epoch) {
        updated.end_epoch = updated.start_epoch + (entry->end_epoch - entry->start_epoch);
    }
    if (!push_back_.record_push(updated, entry->start_epoch)) {
        return fail("The push back couldn't be recorded, so the event was not moved.");
    }

    (*ui)->set_is_pushing(true);
    const std::uint64_t save = ++last_save_;
    const std::string username((*ui)->get_current_username());

    std::thread([this, updated = std::move(updated), save, username]() {
        auto result = schedule_service_.update_entry(updated);

        slint::invoke_from_event_loop([this, result = std::move(result), save, username]() {
            auto ui = ui_.lock();
            // Sign-out resets is-pushing, so a reply from before it is ignored.
            if (!ui || save != last_save_ || !(*ui)->get_is_pushing()
                || std::string((*ui)->get_current_username()) != username) {
                return;
            }
            (*ui)->set_is_pushing(false);

            if (!result.success) {
                std::cerr << "Failed to push back schedule entry: " << result.error.message << std::endl;
                if (result.error.http_status == 409) {
                    (*ui)->set_push_error("That event changed elsewhere. Check it, then push it back again.");
                } else if (result.error.http_status != 404) {
                    (*ui)->set_push_error(slint::SharedString(result.error.message));
                    return;
                }
            }
            schedule_.refresh_current_day();
        });
    }).detach();
}

}
