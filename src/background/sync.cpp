#include "sync.h"

#ifdef __ANDROID__
#include "background/services.h"
#include "background/setting.h"
#include "components/schedule/auto_sync.h"
#include "features/reminder.h"
#include "json/json.hpp"

#include <jni.h>

#include <cstdio>
#include <exception>
#include <fstream>
#endif

namespace scheduler::background {
namespace {

std::mutex data_mutex;
// The running app's, guarded by data_mutex.
scheduler::reminders::ReminderService* app_reminders = nullptr;

#ifdef __ANDROID__
// Brings the reminders up to date without the app. Never signs out, or writes
// anything, for want of a saved key.
void sync_without_app() {
    Services services;
    if (!services.settings.get(kBackgroundSyncSetting) || !services.auth.load_persisted_session()) {
        return;
    }
    const auto saved = services.keys.load(services.auth.current_session().username);
    // Locked: the PIN was not remembered.
    if (!saved || saved->key.empty()) {
        return;
    }
    const std::string token = services.auth.current_session().token;
    services.auth.set_seed(token, saved->seed);
    services.auth.set_key(token, saved->key, saved->no_pin, saved->converting);

    // Another account's settings wait for the app.
    services.settings.sync();
    if (!services.settings.get(scheduler::components::kAutoSyncSetting)
        || !services.settings.get(scheduler::features::kRemindersSetting)) {
        return;
    }
    // Notices a token ended early while it can still be told from an expired one.
    services.auth.check_session();
    if (!services.auth.current_session().authenticated) {
        return;
    }
    scheduler::reminders::ReminderService reminders(services.auth, services.schedule, services.settings,
        reminders_path());
    reminders.refresh_and_wait();
}
#endif

}

DataLock::DataLock() : lock_(data_mutex) {
}

void DataLock::app_running(scheduler::reminders::ReminderService& reminders) {
    app_reminders = &reminders;
    lock_.unlock();
}

void DataLock::app_closing() {
    lock_.lock();
    app_reminders = nullptr;
}

#ifdef __ANDROID__
void write_background_sync(const scheduler::settings::SettingsService& settings) {
    const std::string path = std::string(std::getenv("SCHEDULER_DATA_DIR")) + "/background_sync.json";
    const std::string temporary = path + ".tmp";
    {
        std::ofstream out(temporary, std::ios::trunc);
        out << nlohmann::json{{"enabled", settings.get(kBackgroundSyncSetting)},
            {"minutes", settings.get_choice(kBackgroundIntervalSetting)}}.dump();
    }
    std::rename(temporary.c_str(), path.c_str());
}
#endif

}

#ifdef __ANDROID__
// Called by SyncJobService on a thread of its own. Returns when the sync is done.
extern "C" JNIEXPORT void JNICALL Java_ca_sartorra_scheduler_SyncJobService_sync(JNIEnv*, jclass) {
    using namespace scheduler::background;
    std::lock_guard<std::mutex> lock(data_mutex);
    try {
        if (app_reminders) {
            app_reminders->refresh_and_wait();
        } else {
            sync_without_app();
        }
    } catch (const std::exception&) {
        // Tried again at the next run.
    }
}
#endif
