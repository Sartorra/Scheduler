#include "pin.h"

#include "crypto/e2e.h"

#include <algorithm>
#include <iostream>
#include <string>
#include <thread>

namespace scheduler::components {
namespace {

constexpr std::size_t kMinPinDigits = 6;

bool is_valid_pin(const std::string& pin) {
    return pin.size() >= kMinPinDigits && std::all_of(pin.begin(), pin.end(), [](char c) {
        return c >= '0' && c <= '9';
    });
}

}

PinController::PinController(slint::ComponentHandle<AppWindow> ui, scheduler::auth::AuthService& auth_service,
    scheduler::vault::KeyStore& store)
    : ui_(ui), auth_service_(auth_service), store_(store) {

    ui->on_unlock_requested([this]() {
        show(true, false);
    });
    ui->on_reenter_pin_requested([this]() {
        const bool remembered = [this]() {
            const auto saved = store_.load(auth_service_.current_session().username);
            return saved && !saved->key.empty();
        }();
        show(remembered, true);
    });
    ui->on_pin_submitted([this]() {
        submit();
    });
    ui->on_pin_cancelled([this]() {
        close();
    });
}

void PinController::restore() {
    const auto session = auth_service_.current_session();
    const auto saved = store_.load(session.username);
    if (!saved) {
        // Without the seed there is no way to a key, short of signing in again.
        store_.forget();
        auth_service_.logout();
        return;
    }
    auth_service_.set_seed(session.token, saved->seed);
    if (!saved->key.empty()) {
        auth_service_.set_key(session.token, saved->key);
        return;
    }
    slint::invoke_from_event_loop([this]() {
        show(false, false);
    });
}

void PinController::show(bool remember, bool can_cancel) {
    auto ui = ui_.lock();
    if (!ui) {
        return;
    }
    (*ui)->set_pin("");
    (*ui)->set_pin_error("");
    (*ui)->set_pin_loading(false);
    (*ui)->set_pin_can_remember(auth_service_.current_session().persisted);
    (*ui)->set_pin_remember(remember);
    (*ui)->set_pin_can_cancel(can_cancel);
    (*ui)->invoke_show_pin();
}

void PinController::submit() {
    auto ui = ui_.lock();
    if (!ui || (*ui)->get_pin_loading()) {
        return;
    }
    const std::string pin((*ui)->get_pin());
    if (!is_valid_pin(pin)) {
        (*ui)->set_pin_error("The PIN needs at least 6 digits.");
        return;
    }
    (*ui)->set_pin_error("");
    (*ui)->set_pin_loading(true);
    const bool remember = (*ui)->get_pin_remember();

    std::thread([this, pin, remember, session = auth_service_.current_session()]() {
        std::string key = scheduler::crypto::derive_data_key(session.username, session.seed, pin);

        slint::invoke_from_event_loop([this, key = std::move(key), remember, token = session.token]() {
            auto ui = ui_.lock();
            const auto current = auth_service_.current_session();
            // Signed out, or signed in again, while the key was being made.
            if (!ui || current.token != token || !auth_service_.set_key(token, key)) {
                return;
            }
            // A session that isn't kept asks for the password next time, so nothing is saved.
            if (!current.persisted) {
                store_.forget();
            } else if (!store_.save(current.username, {current.seed, remember ? key : std::string()})) {
                std::cerr << "Could not save the key on this device." << std::endl;
            }
            close();
            (*ui)->invoke_refresh_schedule();
        });
    }).detach();
}

void PinController::close() {
    if (auto ui = ui_.lock()) {
        (*ui)->set_pin("");
        (*ui)->invoke_close_pin();
    }
}

}
