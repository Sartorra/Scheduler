#pragma once

#include "app-window.h"
#include "components/confirm/confirm.h"
#include "components/schedule/schedule.h"
#include "features/push_back.h"
#include "features/reminder.h"
#include "schedule_handler/schedule_service.h"
#include "settings/settings_service.h"

#include <cstdint>
#include <string>

namespace scheduler::components {

/// Drives the popup that edits or deletes one schedule entry. Network calls run
/// off the UI thread. `misc_data` is sent back as it was read, except that
/// moving to a later day is counted as a push back (and refused at the entry's limit) while Push
/// Back is on. If the entry
/// changed on the server, the user is asked whether to reload it, and nothing is
/// overwritten until they press Save or Delete again.
class EntryController {
    public:
        /// @param ui UI handle whose `entry-*` callbacks are wired up.
        /// @param schedule_service Service used to change entries; must outlive this controller.
        /// @param schedule Agenda to read entries from and refresh; must outlive this controller.
        /// @param confirm Prompt used before deleting or reloading; must outlive this controller.
        /// @param settings Holds Reminders and Push Back, which must already be added; must outlive this controller.
        EntryController(slint::ComponentHandle<AppWindow> ui, scheduler::schedule_handler::ScheduleService& schedule_service,
            ScheduleController& schedule, ConfirmController& confirm,
            const scheduler::settings::SettingsService& settings);

    private:
        slint::ComponentWeakHandle<AppWindow> ui_;
        scheduler::schedule_handler::ScheduleService& schedule_service_;
        ScheduleController& schedule_;
        ConfirmController& confirm_;
        const scheduler::settings::SettingsService& settings_;
        scheduler::features::PushBackFeature push_back_;
        scheduler::features::ReminderFeature reminder_;
        /// The entry as last read from the server.
        scheduler::schedule_handler::ScheduleEntry base_;
        /// Counts openings of the popup, so late replies for an earlier one are recognised.
        std::uint64_t session_ = 0;

        /// @return The Reminder box item that shows the entry as last read.
        int saved_reminder_index() const;
        void open(const std::string& schedule_id);
        void fill_form();
        void save();
        void ask_delete();
        void remove();
        void handle_error(const scheduler::schedule_handler::ScheduleError& error);
        void reload();
        void close_as_gone();
        /// @return True if the popup opened as `session` is still the signed-in user's current one.
        bool is_current(std::uint64_t session, const std::string& username) const;
};

}
