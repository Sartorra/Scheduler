#include "app-window.h"
#include "private/slint_item_tree.h"

#include "auth/auth_service.h"
#include "components/account/account.h"
#include "components/confirm/confirm.h"
#include "components/entry/entry.h"
#include "components/login/login.h"
#include "components/pin/pin.h"
#include "components/push_back/push_back.h"
#include "components/schedule/schedule.h"
#include "components/theme/theme.h"
#include "net/https_client.h"
#include "schedule_handler/schedule_service.h"
#include "vault/key_store.h"

#include <curl/curl.h>
#ifdef __ANDROID__
#include <android/log.h>
#endif
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

namespace {

// Logs whether the server this build talks to can be reached.
void check_server_health(std::string url) {
    std::thread([url = std::move(url)]() {
        const scheduler::net::HttpsResponse response = scheduler::net::HttpsClient().get(url);
        std::string summary = "Server check OK: " + url;
        if (!response.ok()) {
            const std::string reason = response.error.empty()
                ? "HTTP " + std::to_string(response.status_code)
                : response.error;
            summary = "Server check FAILED: " + url + " (" + reason + ")";
        }
#ifdef __ANDROID__
        // Android discards stdout; `adb logcat -s slint` shows this.
        __android_log_write(ANDROID_LOG_INFO, "slint", summary.c_str());
#else
        std::cout << summary << std::endl;
#endif
    }).detach();
}

// Where to keep a file the app writes. On Android, MainActivity names the app's private directory.
std::string data_path(const std::string& name) {
    const char *directory = std::getenv("SCHEDULER_DATA_DIR");
    const std::string file = SCHEDULER_DATA_PREFIX + name;
    return directory ? std::string(directory) + "/" + file : file;
}

} // namespace

#ifdef __ANDROID__
extern "C" void slint_main()
#else
int main(int argc, char **argv)
#endif
{
#ifndef __ANDROID__
    (void)argc;
    (void)argv;
#endif

    curl_global_init(CURL_GLOBAL_DEFAULT);

    slint::ComponentHandle<AppWindow> ui = AppWindow::create();
    scheduler::components::apply_system_colors(ui);
    check_server_health(std::string(SCHEDULER_SERVER_URL) + "/health");

    scheduler::auth::AuthService auth_service(SCHEDULER_SERVER_URL, data_path("session.json"));
    scheduler::components::LoginController login_controller(ui, auth_service);
    scheduler::components::ConfirmController confirm_controller(ui);
    scheduler::vault::KeyStore key_store(data_path("key.json"));
    scheduler::components::AccountController account_controller(ui, auth_service, confirm_controller, key_store);
    scheduler::components::PinController pin_controller(ui, auth_service, key_store);
    if (auth_service.load_persisted_session()) {
        pin_controller.restore();
    }
    if (auth_service.is_authenticated()) {
        ui->set_is_authenticated(true);
        ui->set_current_username(slint::SharedString(auth_service.current_session().username));
    }

    scheduler::schedule_handler::ScheduleService schedule_service(SCHEDULER_SERVER_URL, auth_service, data_path("schedule_cache.json"));
    schedule_service.load_persisted_cache();
    scheduler::components::ScheduleController schedule_controller(ui, schedule_service, confirm_controller);
    scheduler::components::EntryController entry_controller(ui, schedule_service, schedule_controller, confirm_controller);
    scheduler::components::PushBackController push_back_controller(ui, schedule_service, schedule_controller);

    ui->run();

    curl_global_cleanup();
#ifndef __ANDROID__
    return 0;
#endif
}