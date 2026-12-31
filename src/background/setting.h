#pragma once

#include "components/schedule/auto_sync.h"
#include "features/reminder.h"
#include "settings/settings_service.h"

namespace scheduler::background {

/// Key of the Background Sync setting: whether Android syncs reminders while the app is closed.
inline constexpr const char* kBackgroundSyncSetting = "background_sync";

/// Key of how often a background sync runs, in minutes.
inline constexpr const char* kBackgroundIntervalSetting = "background_sync_minutes";

/// Adds the Background Sync settings. They are for this device only.
inline void add_background_sync_setting(scheduler::settings::SettingsService& settings) {
    settings.add({kBackgroundSyncSetting, "Background Sync",
        "Keep reminders up to date with other devices while the app is closed.", true, false, "Account", {}, 0,
        {scheduler::components::kAutoSyncSetting, scheduler::features::kRemindersSetting}});
    // 15 minutes is the shortest Android repeats a job.
    settings.add({kBackgroundIntervalSetting, "Background Sync Interval",
        "About how often Background Sync runs. More often uses more battery.", false, false, "Account",
        {{15, "15 min"}, {30, "30 min"}, {60, "1 hour"}}, 60, {kBackgroundSyncSetting}});
}

}
