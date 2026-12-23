#pragma once

#include "app-window.h"
#include "auth/auth_service.h"

namespace scheduler::components {

/// Connects the login popup in `AppWindow` to an `AuthService`, running the
/// network calls off the UI thread and reflecting the result back onto the
/// `login-loading` / `login-error` / `is-authenticated` properties. Handles
/// both signing in and registering a new account (register is chained into
/// an automatic login, since the server does not log the user in itself).
/// A successful login fires `unlock-requested`, which asks for the PIN.
class LoginController {
    public:
        /// @param ui UI handle whose `login-requested` and `register-requested` callbacks are wired up.
        /// @param auth_service Service used to perform the login/registration; must outlive this controller.
        LoginController(slint::ComponentHandle<AppWindow> ui, scheduler::auth::AuthService& auth_service);

    private:
        slint::ComponentWeakHandle<AppWindow> ui_;
        scheduler::auth::AuthService& auth_service_;
};

}
