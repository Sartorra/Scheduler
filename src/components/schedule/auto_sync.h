#pragma once

#include "settings/settings_service.h"

namespace scheduler::components {

/// Key of the Auto Sync setting: whether the schedule is checked with the server
/// without being asked.
inline constexpr const char* kAutoSyncSetting = "auto_sync";

/// Adds the Auto Sync setting.
inline void add_auto_sync_setting(scheduler::settings::SettingsService& settings) {
    settings.add({kAutoSyncSetting, "Auto Sync",
        "Sync the schedule when the app opens and while it is running.", true, true, "Account"});
}

}
