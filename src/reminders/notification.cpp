#include "notification.h"

#include "json/json.hpp"

#include <filesystem>
#include <fstream>
#include <system_error>

#ifdef _WIN32
#include <windows.h>

#include <winrt/Windows.Data.Xml.Dom.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Notifications.h>

#include <chrono>
#include <iostream>
#endif

namespace scheduler::reminders {
namespace {

// Written beside the file and renamed over it, so a reader never sees half of it.
bool write_file(const std::string& file_path, const nlohmann::json& body) {
    const std::string temporary = file_path + ".tmp";
    {
        std::ofstream out(temporary, std::ios::trunc);
        if (!out.is_open()) {
            return false;
        }
        out << body.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        if (!out) {
            return false;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, file_path, error);
    return !error;
}

#ifdef _WIN32
// A development build has its own, so that it leaves a release build's reminders alone.
#ifdef NDEBUG
constexpr wchar_t kAppId[] = L"ca.sartorra.scheduler";
constexpr wchar_t kAppName[] = L"Scheduler";
#else
constexpr wchar_t kAppId[] = L"ca.sartorra.scheduler.dev";
constexpr wchar_t kAppName[] = L"Scheduler (dev)";
#endif

// Windows only takes notifications from a registered app.
bool register_app() {
    const std::wstring key = std::wstring(L"Software\\Classes\\AppUserModelId\\") + kAppId;
    return RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), L"DisplayName", REG_SZ, kAppName, sizeof(kAppName))
        == ERROR_SUCCESS;
}

bool schedule_toasts(const std::vector<Notification>& notifications, bool forget_shown) {
    using namespace winrt::Windows::UI::Notifications;
    if (!register_app()) {
        return false;
    }
    try {
        const auto notifier = ToastNotificationManager::CreateToastNotifier(kAppId);
        for (const auto& pending : notifier.GetScheduledToastNotifications()) {
            notifier.RemoveFromSchedule(pending);
        }
        if (forget_shown) {
            ToastNotificationManager::History().Clear(kAppId);
        }
        for (const Notification& notification : notifications) {
            const auto xml = ToastNotificationManager::GetTemplateContent(ToastTemplateType::ToastText02);
            const auto lines = xml.GetElementsByTagName(L"text");
            lines.Item(0).AppendChild(xml.CreateTextNode(winrt::to_hstring(notification.title)));
            lines.Item(1).AppendChild(xml.CreateTextNode(winrt::to_hstring(notification.text)));
            const auto when = winrt::clock::from_sys(
                std::chrono::system_clock::time_point(std::chrono::seconds(notification.fire_at)));
            // One that has come due meanwhile is refused; the others still go in.
            try {
                notifier.AddToSchedule(ScheduledToastNotification(xml, when));
            } catch (const winrt::hresult_error& error) {
                std::cerr << "Could not schedule a reminder: " << winrt::to_string(error.message()) << std::endl;
            }
        }
        return true;
    } catch (const winrt::hresult_error& error) {
        std::cerr << "Could not schedule reminders: " << winrt::to_string(error.message()) << std::endl;
        return false;
    }
}
#endif

}

bool deliver(const std::string& file_path, const std::string& username,
    const std::vector<Notification>& notifications, [[maybe_unused]] bool forget_shown)
{
    nlohmann::json body = {{"user", username}};
#ifdef __ANDROID__
    nlohmann::json list = nlohmann::json::array();
    for (const Notification& notification : notifications) {
        list.push_back({
            {"id", notification.schedule_id},
            {"fire_at", notification.fire_at},
            {"title", notification.title},
            {"text", notification.text},
        });
    }
    body["reminders"] = std::move(list);
#endif
    bool delivered = write_file(file_path, body);
#ifdef _WIN32
    // This is only called from threads the app starts for it, so it owns the apartment.
    winrt::init_apartment();
    delivered = schedule_toasts(notifications, forget_shown) && delivered;
    winrt::uninit_apartment();
#else
    static_cast<void>(notifications);
#endif
    return delivered;
}

std::string delivered_owner(const std::string& file_path) {
    std::ifstream in(file_path);
    const nlohmann::json body = nlohmann::json::parse(in, nullptr, false);
    if (!body.is_object() || !body.contains("user") || !body["user"].is_string()) {
        return {};
    }
    return body["user"].get<std::string>();
}

}
