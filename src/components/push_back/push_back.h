#pragma once

#include "app-window.h"
#include "components/schedule/schedule.h"
#include "features/push_back.h"
#include "schedule_handler/schedule_service.h"

#include <cstdint>
#include <string>

namespace scheduler::components {

/// Drives the agenda's "Push back" buttons: moves an entry to a later day,
/// keeping its times of day, and counts the move against the entry's limit.
/// The save runs off the UI thread, one at a time.
class PushBackController {
    public:
        /// @param ui UI handle whose `push-*` callbacks are wired up.
        /// @param schedule_service Service used to change entries; must outlive this controller.
        /// @param schedule Agenda to read entries from and refresh; must outlive this controller.
        PushBackController(slint::ComponentHandle<AppWindow> ui, scheduler::schedule_handler::ScheduleService& schedule_service,
            ScheduleController& schedule);

    private:
        slint::ComponentWeakHandle<AppWindow> ui_;
        scheduler::schedule_handler::ScheduleService& schedule_service_;
        ScheduleController& schedule_;
        scheduler::features::PushBackFeature push_back_;
        /// Number given to the most recently started save.
        std::uint64_t last_save_ = 0;

        /// Opens the date picker for an entry, on the day after it starts.
        void pick_date(const std::string& schedule_id);
        /// @param day Day to move the entry to, in days from today.
        void push(const std::string& schedule_id, std::int64_t day);
};

}
