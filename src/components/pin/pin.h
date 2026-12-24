#pragma once

#include "app-window.h"
#include "auth/auth_service.h"
#include "schedule_handler/schedule_service.h"
#include "vault/key_store.h"

#include <string>

namespace scheduler::components {

/// Runs the PIN popup. The PIN and the password-derived seed make the
/// encryption key; no PIN is ever checked, so a wrong one leaves events
/// garbled. The popup is shown after signing in (`unlock-requested`), at
/// startup when the key was not remembered, and on `reenter-pin-requested`.
///
/// Signing in also offers to go on without a PIN, unless an event needs one.
/// Such an account gets "Set a PIN", which asks twice and then has the events
/// encrypted again, and `pin-needed` asks for a PIN set on another device.
class PinController {
    public:
        /// @param ui UI handle whose PIN callbacks are wired up.
        /// @param auth_service Holds the seed and key; must outlive this controller.
        /// @param store What this device remembers; must outlive this controller.
        /// @param schedule_service Says which keys open the events; must outlive this controller.
        PinController(slint::ComponentHandle<AppWindow> ui, scheduler::auth::AuthService& auth_service,
            scheduler::vault::KeyStore& store, scheduler::schedule_handler::ScheduleService& schedule_service);

        /// Picks up a session restored from disk: unlocks it with the remembered
        /// key, asks for the PIN, or signs out if nothing was kept. Call before
        /// anything syncs.
        void restore();

    private:
        slint::ComponentWeakHandle<AppWindow> ui_;
        scheduler::auth::AuthService& auth_service_;
        scheduler::vault::KeyStore& store_;
        scheduler::schedule_handler::ScheduleService& schedule_service_;
        /// Token of the session already asked for a PIN set elsewhere.
        std::string asked_token_;

        void show(bool remember, bool can_cancel, bool setting = false);
        void submit();
        void skip();
        /// Puts the key in use and saves what this device keeps.
        void unlock(const scheduler::auth::AuthSession& session, const std::string& key, bool remember,
            bool no_pin, bool converting);
        void fail(const std::string& message);
        void close();
};

}
