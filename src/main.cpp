#include "app-window.h"
#include "private/slint_item_tree.h"

#include "background/services.h"
#include "background/sync.h"
#ifdef __ANDROID__
#include "background/setting.h"
#endif
#include "components/confirm/confirm.h"
#include "components/entry/entry.h"
#include "components/login/login.h"
#include "components/pin/pin.h"
#include "components/push_back/push_back.h"
#include "components/schedule/schedule.h"
#include "components/sessions/sessions.h"
#include "components/settings/settings.h"
#include "components/theme/theme.h"
#include "features/entry_form_feature.h"
#include "features/reminder.h"
#include "net/https_client.h"
#include "reminders/reminder_service.h"
#include "time/time_zone.h"

#include <curl/curl.h>
#ifdef __ANDROID__
#include <android/log.h>
#endif
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <cctype>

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

// Gives the form its time zones: the system's, and those matching a search.
void offer_time_zones(const slint::ComponentHandle<AppWindow>& ui) {
    const TimeZones& global = ui->global<TimeZones>();
    global.set_system(slint::SharedString(scheduler::timezones::system_zone()));
    global.on_search([weak = slint::ComponentWeakHandle<AppWindow>(ui)](const slint::SharedString& text) {
        auto ui = weak.lock();
        if (!ui) {
            return;
        }
        // "new york" finds America/New_York.
        const auto simplified = [](std::string name) {
            for (char& c : name) {
                c = c == '_' ? ' ' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            return name;
        };
        const std::string wanted = simplified(std::string(text));
        std::vector<slint::SharedString> matches;
        for (const std::string& name : scheduler::timezones::zone_names()) {
            if (simplified(name).find(wanted) != std::string::npos) {
                matches.emplace_back(name);
            }
        }
        const TimeZones& global = (*ui)->global<TimeZones>();
        // The system's zone can change while the app runs.
        global.set_system(slint::SharedString(scheduler::timezones::system_zone()));
        global.set_matches(std::make_shared<slint::VectorModel<slint::SharedString>>(std::move(matches)));
    });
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

    // Held until the services are up; a background sync may be using the files.
    scheduler::background::DataLock data_lock;
    scheduler::background::Services services;
    auto& auth_service = services.auth;
    auto& key_store = services.keys;
    auto& schedule_service = services.schedule;
    auto& settings_service = services.settings;

    slint::ComponentHandle<AppWindow> ui = AppWindow::create();
    scheduler::components::apply_system_colors(ui);
    check_server_health(std::string(SCHEDULER_SERVER_URL) + "/health");

    scheduler::components::LoginController login_controller(ui, auth_service);
    scheduler::components::ConfirmController confirm_controller(ui);
    scheduler::components::SessionsController sessions_controller(ui, auth_service, confirm_controller);
    scheduler::components::PinController pin_controller(ui, auth_service, key_store, schedule_service);
    if (auth_service.load_persisted_session()) {
        pin_controller.restore();
    }
    if (auth_service.is_authenticated()) {
        ui->set_is_authenticated(true);
        ui->set_current_username(slint::SharedString(auth_service.current_session().username));
    }
#ifdef __ANDROID__
    const auto write_job = [&settings_service](bool) { scheduler::background::write_background_sync(settings_service); };
    write_job(false);
    settings_service.on_change(scheduler::background::kBackgroundSyncSetting, write_job);
    settings_service.on_change(scheduler::background::kBackgroundIntervalSetting, write_job);
#endif
    // The features of the add and edit form, in the order listed. See docs/FEATURES.md.
    scheduler::features::EntryFormFeatures form_features;
    form_features.push_back(std::make_unique<scheduler::features::ReminderFormFeature>());
    form_features.push_back(std::make_unique<scheduler::features::PushBackFormFeature>());
    offer_time_zones(ui);
    scheduler::reminders::ReminderService reminder_service(auth_service, schedule_service, settings_service,
        scheduler::background::reminders_path());
    settings_service.on_change(scheduler::features::kRemindersSetting, [&reminder_service](bool) { reminder_service.refresh(); });
    scheduler::components::ScheduleController schedule_controller(ui, schedule_service, confirm_controller, settings_service,
        form_features);
    schedule_controller.on_refresh([&reminder_service]() { reminder_service.refresh(); });
    reminder_service.refresh();
    scheduler::components::SettingsController settings_controller(ui, auth_service, confirm_controller, key_store,
        reminder_service, settings_service, schedule_controller);
    scheduler::components::EntryController entry_controller(ui, schedule_service, schedule_controller, confirm_controller,
        settings_service, form_features);
    scheduler::components::PushBackController push_back_controller(ui, schedule_service, schedule_controller);

    data_lock.app_running(reminder_service);
    ui->run();
    data_lock.app_closing();

#ifndef __ANDROID__
    // On Android a background sync can still follow.
    curl_global_cleanup();
    return 0;
#endif
}