#include "app-window.h"
#include "private/slint_item_tree.h"

#include "auth/auth_service.h"
#include "components/login/login.h"

#include <curl/curl.h>
#include <iostream>
#include <string>
#include <thread>

namespace {

size_t write_callback(void *contents, size_t size, size_t nmemb, void *userp) {
    const size_t total_size = size * nmemb;
    auto *buffer = static_cast<std::string *>(userp);
    buffer->append(static_cast<const char *>(contents), total_size);
    return total_size;
}

void run_curl_smoke_test(slint::ComponentWeakHandle<AppWindow> weak_ui, std::string url) {
    std::thread([weak_ui = std::move(weak_ui), url = std::move(url)]() {
        std::string body;
        std::string summary;
        long http_code = 0;

        CURL *curl = curl_easy_init();
        if (!curl) {
            summary = "libcurl test FAILED: curl_easy_init() returned null";
        } else {
            curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
            curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
            curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);

            const CURLcode res = curl_easy_perform(curl);
            if (res == CURLE_OK) {
                curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
                summary = "libcurl test OK (HTTP " + std::to_string(http_code) +
                          ", bytes=" + std::to_string(body.size()) + ")";
            } else {
                summary = std::string("libcurl test FAILED: ") + curl_easy_strerror(res);
            }

            curl_easy_cleanup(curl);
        }

        std::cout << summary << std::endl;

        slint::invoke_from_event_loop([weak_ui, summary = std::move(summary)]() {
            if (auto ui = weak_ui.lock()) {
                // Replace `set_curl_status` with a property or callback in `AppWindow`
                // if you want the result visible in your Slint UI.
                // (*ui)->set_curl_status(slint::SharedString(summary));
                (void)ui;
                (void)summary;
            }
        });
    }).detach();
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
    run_curl_smoke_test(slint::ComponentWeakHandle<AppWindow>(ui), "https://www.google.com");

    scheduler::auth::AuthService auth_service("http://127.0.0.1:8080", "session.json");
    scheduler::components::LoginController login_controller(ui, auth_service);
    if (auth_service.load_persisted_session()) {
        ui->set_is_authenticated(true);
    }

    ui->run();

    curl_global_cleanup();
#ifndef __ANDROID__
    return 0;
#endif
}