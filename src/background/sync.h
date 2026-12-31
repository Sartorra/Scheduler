#pragma once

#include "reminders/reminder_service.h"
#include "settings/settings_service.h"

#include <mutex>
#include <string>

namespace scheduler::background {

/// Keeps the app and a background sync, which share a process on Android, from
/// working on the saved files at the same time. The app holds one while it
/// starts, then hands over its ReminderService; a background sync asks that to
/// refresh instead of reading the files itself.
class DataLock {
    public:
        /// Waits for a background sync to finish.
        DataLock();

        /// Records that the app is running, and releases the lock.
        /// @param reminders Refreshed by background syncs until app_closing().
        void app_running(scheduler::reminders::ReminderService& reminders);

        /// Takes the lock back, before the app's services are destroyed.
        void app_closing();

    private:
        std::unique_lock<std::mutex> lock_;
};

#ifdef __ANDROID__
/// Tells Java whether to run background syncs, through a file it watches.
/// @param settings Holds the Background Sync settings.
void write_background_sync(const scheduler::settings::SettingsService& settings);
#endif

}
