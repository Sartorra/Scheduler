#include "sessions.h"

#include "components/schedule/local_time.h"

#include <ctime>
#include <string>
#include <thread>
#include <utility>

namespace scheduler::components {
namespace {

slint::SharedString format_time(std::int64_t time) {
    const std::tm local = to_local_tm(static_cast<std::time_t>(time));
    char text[64] = {};
    std::strftime(text, sizeof(text), "%b %d, %Y at %H:%M", &local);
    return slint::SharedString(text);
}

}

SessionsController::SessionsController(slint::ComponentHandle<AppWindow> ui, scheduler::auth::AuthService& auth_service,
    ConfirmController& confirm)
    : ui_(ui), auth_service_(auth_service), confirm_(confirm),
      items_(std::make_shared<slint::VectorModel<SessionItem>>()) {

    ui->set_sessions(items_);

    ui->on_sessions_opened([this]() {
        // The last list may be another account's.
        items_->clear();
        load();
    });
    ui->on_sessions_refresh_requested([this]() {
        load();
    });
    ui->on_session_revoke_requested([this](int id, bool current) {
        if (current) {
            confirm_.ask("Log out this device?", [this]() {
                if (auto ui = ui_.lock()) {
                    (*ui)->invoke_logout_requested();
                }
            });
            return;
        }
        confirm_.ask("Log out that session?", [this, id]() {
            end_sessions([this, id]() { return auth_service_.revoke_session(id); }, false);
        });
    });
    ui->on_logout_all_requested([this]() {
        confirm_.ask("Log out all sessions, including this device?", [this]() {
            end_sessions([this]() { return auth_service_.logout_all(); }, true);
        });
    });
}

void SessionsController::load() {
    auto ui = ui_.lock();
    if (!ui) {
        return;
    }
    (*ui)->set_sessions_loading(true);
    (*ui)->set_sessions_error("");

    const std::uint64_t number = ++last_load_;
    std::thread([this, number]() {
        auto result = auth_service_.get_sessions();

        slint::invoke_from_event_loop([this, number, result = std::move(result)]() {
            auto ui = ui_.lock();
            if (!ui || number != last_load_) {
                return;
            }
            (*ui)->set_sessions_loading(false);
            // Signed out, or in again, meanwhile.
            if (!(*ui)->get_is_authenticated() || !auth_service_.same_session(result.token)) {
                return;
            }
            if (!result.success) {
                (*ui)->set_sessions_error(slint::SharedString(result.error.message));
                return;
            }
            items_->clear();
            for (const auto& session : result.sessions) {
                SessionItem item;
                item.id = static_cast<int>(session.id);
                item.device = slint::SharedString(session.user_agent.empty() ? "Unknown device" : session.user_agent);
                item.signed_in = format_time(session.created_at);
                item.expires = format_time(session.expires_at);
                item.current = session.is_current;
                items_->push_back(item);
            }
        });
    }).detach();
}

void SessionsController::end_sessions(std::function<scheduler::auth::SessionsResult()> request, bool ends_this_session) {
    auto ui = ui_.lock();
    if (!ui) {
        return;
    }
    (*ui)->set_sessions_busy(true);
    (*ui)->set_sessions_error("");

    std::thread([this, request = std::move(request), ends_this_session]() {
        auto result = request();

        slint::invoke_from_event_loop([this, ends_this_session, result = std::move(result)]() {
            auto ui = ui_.lock();
            if (!ui) {
                return;
            }
            (*ui)->set_sessions_busy(false);
            if (!(*ui)->get_is_authenticated() || !auth_service_.same_session(result.token)) {
                return;
            }
            if (result.success && ends_this_session) {
                (*ui)->invoke_logout_requested();
            } else if (result.success) {
                load();
            } else {
                (*ui)->set_sessions_error(slint::SharedString(result.error.message));
            }
        });
    }).detach();
}

}
