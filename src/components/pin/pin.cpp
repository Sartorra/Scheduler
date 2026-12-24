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
    scheduler::vault::KeyStore& store, scheduler::schedule_handler::ScheduleService& schedule_service)
    : ui_(ui), auth_service_(auth_service), store_(store), schedule_service_(schedule_service) {

    ui->on_unlock_requested([this]() {
        show(true, false);
    });
    ui->on_reenter_pin_requested([this]() {
        const bool remembered = [this]() {
            const auto saved = store_.load(auth_service_.current_session().username);
            return saved && !saved->key.empty();
        }();
        const bool no_pin = auth_service_.current_session().no_pin;
        show(no_pin || remembered, true, no_pin);
    });
    ui->on_pin_skipped([this]() {
        skip();
    });
    ui->on_pin_needed([this]() {
        // Once for each session, so that Cancel is respected.
        const std::string token = auth_service_.current_session().token;
        if (token != asked_token_) {
            asked_token_ = token;
            show(true, true);
        }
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
        auth_service_.set_key(session.token, saved->key, saved->no_pin, saved->converting);
        if (auto ui = ui_.lock()) {
            (*ui)->set_no_pin(saved->no_pin);
        }
        return;
    }
    slint::invoke_from_event_loop([this]() {
        show(false, false);
    });
}

void PinController::show(bool remember, bool can_cancel, bool setting) {
    auto ui = ui_.lock();
    if (!ui) {
        return;
    }
    (*ui)->set_pin("");
    (*ui)->set_pin_confirmation("");
    (*ui)->set_pin_setting(setting);
    (*ui)->set_pin_warning(false);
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
    const bool setting = (*ui)->get_pin_setting();
    if (setting && pin != std::string((*ui)->get_pin_confirmation())) {
        (*ui)->set_pin_error("The two PINs don't match.");
        return;
    }
    (*ui)->set_pin_error("");
    (*ui)->set_pin_loading(true);
    const bool remember = (*ui)->get_pin_remember();

    std::thread([this, pin, remember, setting, session = auth_service_.current_session()]() {
        std::string key = scheduler::crypto::derive_data_key(session.username, session.seed, pin);
        const std::string open_key = scheduler::crypto::derive_data_key(session.username, session.seed, "");
        const auto survey = schedule_service_.survey_keys(key, open_key);

        slint::invoke_from_event_loop([this, key = std::move(key), survey, remember, setting, session]() {
            auto ui = ui_.lock();
            // Signed out, or signed in again, while the key was being made.
            if (!ui || auth_service_.current_session().token != session.token) {
                return;
            }
            if (setting) {
                // Never encrypt again without knowing what is there.
                if (!survey) {
                    return fail("Your events couldn't be checked. Try again when the server can be reached.");
                }
                if (survey->neither > 0) {
                    return fail("Some events don't open with this PIN. If you set one on another device, enter that one.");
                }
                unlock(session, key, remember, false, survey->without_pin > 0);
                return;
            }
            // Unchecked when the server can't be reached, as a PIN is never verified.
            if (survey && survey->with_pin == 0 && survey->without_pin > 0) {
                return fail("This account has no PIN. Continue without one, then set it in Settings.");
            }
            // Events left over from setting the PIN are finished off, once one shows that this is it.
            const bool converting = survey && survey->with_pin > 0 && survey->without_pin > 0 && survey->neither == 0;
            unlock(session, key, remember, false, converting);
        });
    }).detach();
}

void PinController::skip() {
    auto ui = ui_.lock();
    if (!ui || (*ui)->get_pin_loading()) {
        return;
    }
    (*ui)->set_pin_warning(false);
    (*ui)->set_pin_error("");
    (*ui)->set_pin_loading(true);

    std::thread([this, session = auth_service_.current_session()]() {
        std::string key = scheduler::crypto::derive_data_key(session.username, session.seed, "");
        const auto survey = schedule_service_.survey_keys(key, key);

        slint::invoke_from_event_loop([this, key = std::move(key), survey, session]() {
            auto ui = ui_.lock();
            if (!ui || auth_service_.current_session().token != session.token) {
                return;
            }
            if (!survey) {
                return fail("Your events couldn't be checked. Try again when the server can be reached.");
            }
            if (survey->neither > 0) {
                return fail("This account has events protected by a PIN, so it is needed.");
            }
            // The key is all that signing in again would give, so it is always kept.
            unlock(session, key, true, true, false);
        });
    }).detach();
}

void PinController::unlock(const scheduler::auth::AuthSession& session, const std::string& key, bool remember,
    bool no_pin, bool converting)
{
    auto ui = ui_.lock();
    if (!ui || !auth_service_.set_key(session.token, key, no_pin, converting)) {
        return;
    }
    // A session that isn't kept asks for the password next time, so nothing is saved.
    if (!session.persisted) {
        store_.forget();
    } else if (!store_.save(session.username, {session.seed, remember ? key : std::string(), no_pin, converting})) {
        std::cerr << "Could not save the key on this device." << std::endl;
    }
    (*ui)->set_no_pin(no_pin);
    close();
    (*ui)->invoke_refresh_schedule();
}

void PinController::fail(const std::string& message) {
    if (auto ui = ui_.lock()) {
        (*ui)->set_pin_loading(false);
        (*ui)->set_pin_error(slint::SharedString(message));
    }
}

void PinController::close() {
    if (auto ui = ui_.lock()) {
        (*ui)->set_pin("");
        (*ui)->set_pin_confirmation("");
        (*ui)->invoke_close_pin();
    }
}

}
