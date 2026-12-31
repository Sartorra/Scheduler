#include "services.h"

#include "components/schedule/auto_sync.h"
#include "features/push_back.h"
#include "features/reminder.h"

#ifdef __ANDROID__
#include "background/setting.h"
#endif

#include <curl/curl.h>

#include <cstdlib>
#include <mutex>

namespace scheduler::background {
namespace {

// Before anything makes a request.
const char* server_url() {
    static std::once_flag once;
    std::call_once(once, []() { curl_global_init(CURL_GLOBAL_DEFAULT); });
    return SCHEDULER_SERVER_URL;
}

}

std::string data_path(const std::string& name) {
    const char *directory = std::getenv("SCHEDULER_DATA_DIR");
    const std::string file = SCHEDULER_DATA_PREFIX + name;
    return directory ? std::string(directory) + "/" + file : file;
}

std::string reminders_path() {
#ifdef __ANDROID__
    // Java reads this name; only one build is installed at a time.
    return std::string(std::getenv("SCHEDULER_DATA_DIR")) + "/reminders.json";
#else
    return data_path("reminders.json");
#endif
}

Services::Services()
    : auth(server_url(), data_path("session.json")),
      keys(data_path("key.json")),
      schedule(SCHEDULER_SERVER_URL, auth, data_path("schedule_cache.json")),
      settings(SCHEDULER_SERVER_URL, auth, data_path("settings.json")) {
    schedule.load_persisted_cache();
    schedule.on_converted([this](const std::string& username) { keys.finish_converting(username); });
    // Each feature adds its settings here, before anything reads them. See docs/SETTINGS.md.
    scheduler::components::add_auto_sync_setting(settings);
    scheduler::features::add_reminders_setting(settings);
    scheduler::features::add_push_back_setting(settings);
#ifdef __ANDROID__
    add_background_sync_setting(settings);
#endif
}

}
