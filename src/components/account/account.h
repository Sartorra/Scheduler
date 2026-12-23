#pragma once

#include "app-window.h"
#include "auth/auth_service.h"
#include "components/confirm/confirm.h"
#include "vault/key_store.h"

namespace scheduler::components {

/// Connects the account popup in `AppWindow` to an `AuthService`, clearing
/// the stored session and resetting `is-authenticated` / `current-username`
/// when the user logs out. Also deletes what was saved for unlocking, empties the agenda and dismisses any pending
/// yes/no prompt. Logout is local-only (no server round trip), so
/// it runs directly on the UI thread.
class AccountController {
    public:
        /// @param ui UI handle whose `logout-requested` callback is wired up.
        /// @param auth_service Service used to clear the session; must outlive this controller.
        /// @param confirm Prompt to dismiss on logout; must outlive this controller.
        /// @param store What this device remembers, deleted on logout; must outlive this controller.
        AccountController(slint::ComponentHandle<AppWindow> ui, scheduler::auth::AuthService& auth_service, ConfirmController& confirm,
            scheduler::vault::KeyStore& store);

    private:
        slint::ComponentWeakHandle<AppWindow> ui_;
        scheduler::auth::AuthService& auth_service_;
        ConfirmController& confirm_;
        scheduler::vault::KeyStore& store_;
};

}
