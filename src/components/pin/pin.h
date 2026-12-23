#pragma once

#include "app-window.h"
#include "auth/auth_service.h"
#include "vault/key_store.h"

namespace scheduler::components {

/// Runs the PIN popup. The PIN and the password-derived seed make the
/// encryption key; no PIN is ever checked, so a wrong one leaves events
/// garbled. The popup is shown after signing in (`unlock-requested`), at
/// startup when the key was not remembered, and on `reenter-pin-requested`.
class PinController {
    public:
        /// @param ui UI handle whose PIN callbacks are wired up.
        /// @param auth_service Holds the seed and key; must outlive this controller.
        /// @param store What this device remembers; must outlive this controller.
        PinController(slint::ComponentHandle<AppWindow> ui, scheduler::auth::AuthService& auth_service,
            scheduler::vault::KeyStore& store);

        /// Picks up a session restored from disk: unlocks it with the remembered
        /// key, asks for the PIN, or signs out if nothing was kept. Call before
        /// anything syncs.
        void restore();

    private:
        slint::ComponentWeakHandle<AppWindow> ui_;
        scheduler::auth::AuthService& auth_service_;
        scheduler::vault::KeyStore& store_;

        void show(bool remember, bool can_cancel);
        void submit();
        void close();
};

}
