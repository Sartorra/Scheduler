#pragma once

#include "app-window.h"
#include "auth/auth_service.h"
#include "components/confirm/confirm.h"
#include "components/schedule/schedule.h"
#include "reminders/reminder_service.h"
#include "settings/settings_service.h"
#include "vault/key_store.h"

#include <memory>
#include <string>
#include <vector>

namespace scheduler::components {

/// Connects the Settings screen in `AppWindow` to a `SettingsService`: one
/// switch for each setting added to it, and Sync Settings, which is synced every
/// 15 minutes. Listeners are called for every change, wherever it came from.
///
/// Also handles `logout-requested`: clears the stored session and settings,
/// deletes what was saved for unlocking, empties the agenda, dismisses any
/// pending yes/no prompt and cancels the reminders. Logout is local-only (no
/// server round trip), so it runs directly on the UI thread.
class SettingsController {
    public:
        /// @param ui UI handle whose settings callbacks are wired up.
        /// @param auth_service Service used to clear the session; must outlive this controller.
        /// @param confirm Prompt to dismiss on logout; must outlive this controller.
        /// @param store What this device remembers, deleted on logout; must outlive this controller.
        /// @param reminders Cancelled on logout; must outlive this controller.
        /// @param settings Shown and changed by the screen; must outlive this controller.
        /// @param schedule Synced again when asked; must outlive this controller.
        SettingsController(slint::ComponentHandle<AppWindow> ui, scheduler::auth::AuthService& auth_service,
            ConfirmController& confirm, scheduler::vault::KeyStore& store, scheduler::reminders::ReminderService& reminders,
            scheduler::settings::SettingsService& settings, ScheduleController& schedule);

    private:
        slint::ComponentWeakHandle<AppWindow> ui_;
        scheduler::auth::AuthService& auth_service_;
        ConfirmController& confirm_;
        scheduler::vault::KeyStore& store_;
        scheduler::reminders::ReminderService& reminders_;
        scheduler::settings::SettingsService& settings_;
        ScheduleController& schedule_;
        slint::Timer timer_;
        /// The switches on screen.
        std::shared_ptr<slint::VectorModel<SettingItem>> items_;

        void show_settings();
        void sign_in();
        void sync_settings();
        void notify(const std::vector<std::string>& keys);
        void log_out();
};

}
