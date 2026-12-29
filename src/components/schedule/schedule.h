#pragma once

#include "app-window.h"
#include "components/confirm/confirm.h"
#include "components/entry_form/feature_fields.h"
#include "schedule_handler/schedule_service.h"
#include "settings/settings_service.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace scheduler::components {

/// Connects the agenda view, calendar and quick-add panel in `AppWindow` to a
/// `ScheduleService`: syncing the currently selected day's entries on
/// construction and on `refresh-schedule`/`prev-day`/`next-day`/`today-requested`/
/// `date-selected`, marking the days with entries in the month the calendar
/// shows, and creating new entries from the quick-add form. The form's draft is cleared
/// only once the server accepts it; problems are shown in the form. Network calls run off
/// the UI thread and marshal results back via `slint::invoke_from_event_loop`.
/// A result is dropped if the user who requested it is no longer signed in. A
/// result older than the one on screen is applied only if the user agrees.
/// With auto sync on, the agenda is also synced every 15 minutes. With it off,
/// browsing shows the saved copy; changes made here are still synced. It also shows or
/// shows or hides each feature's field as its setting says.
class ScheduleController {
    public:
        /// @param ui UI handle whose schedule-related callbacks are wired up.
        /// @param schedule_service Service used to create/fetch/sync entries; must outlive this controller.
        /// @param confirm Prompt used before an older result overwrites a newer one; must outlive this controller.
        /// @param settings Holds Auto Sync and the features' settings, which must already be added;
        ///        must outlive this controller.
        /// @param features The add form's features; must outlive this controller.
        ScheduleController(slint::ComponentHandle<AppWindow> ui, scheduler::schedule_handler::ScheduleService& schedule_service,
            ConfirmController& confirm, scheduler::settings::SettingsService& settings,
            const scheduler::features::EntryFormFeatures& features);

        /// Empties the add form.
        void reset_draft();

        /// Looks up an entry of the day on screen.
        /// @param schedule_id Id of the entry.
        /// @return A copy of the entry, or nothing if it is not on screen.
        std::optional<scheduler::schedule_handler::ScheduleEntry> shown_entry(const std::string& schedule_id) const;

        /// @param listener Called each time a sync of the agenda finishes, which includes
        ///        after every change to an entry.
        void on_refresh(std::function<void()> listener);

        /// Syncs the day on screen again.
        /// @param mode How far to go to the server.
        void refresh_current_day(scheduler::schedule_handler::SyncMode mode = scheduler::schedule_handler::SyncMode::Check);

        /// Switches the agenda to another day and syncs it.
        /// @param day_offset Days from today.
        /// @param mode How far to go to the server.
        void show_day(std::int64_t day_offset,
            scheduler::schedule_handler::SyncMode mode = scheduler::schedule_handler::SyncMode::Check);

    private:
        slint::ComponentWeakHandle<AppWindow> ui_;
        scheduler::schedule_handler::ScheduleService& schedule_service_;
        ConfirmController& confirm_;
        scheduler::settings::SettingsService& settings_;
        slint::Timer auto_sync_timer_;
        /// The add form's feature fields.
        FeatureFields draft_fields_;
        std::function<void()> refresh_listener_;
        std::int64_t day_offset_ = 0;
        /// Number given to the most recently started sync.
        std::uint64_t last_request_ = 0;
        /// Highest sync number whose result has been applied.
        std::uint64_t newest_applied_ = 0;
        /// Entries currently on screen, used to tell whether an older result differs.
        std::vector<scheduler::schedule_handler::ScheduleEntry> shown_entries_;
        /// Number given to the most recently started save.
        std::uint64_t last_save_ = 0;
        /// The "older sync" prompt, so that only that one is closed by a newer result.
        std::uint64_t older_sync_question_ = 0;
        /// Month the calendar shows, as year * 12 + (month - 1).
        int calendar_months_ = 0;
        /// Number given to the most recently started calendar sync.
        std::uint64_t last_month_request_ = 0;

        /// How far to go to the server when the user didn't ask for a sync.
        scheduler::schedule_handler::SyncMode browse_mode() const;
        void update_date_label();
        void show_month(int months);
        /// Saves what is in the add form.
        void add_entry();
        void show_entries(const std::vector<scheduler::schedule_handler::ScheduleEntry>& entries);
};

}
