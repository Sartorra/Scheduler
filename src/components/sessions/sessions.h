#pragma once

#include "app-window.h"
#include "auth/auth_service.h"
#include "components/confirm/confirm.h"

#include <cstdint>
#include <functional>
#include <memory>

namespace scheduler::components {

/// Connects the Active Sessions screen in `AppWindow` to an `AuthService`: lists
/// the account's sessions, and ends one or all of them after asking. Ending this
/// device's session signs out, through `logout-requested`.
class SessionsController {
    public:
        /// @param ui UI handle whose session callbacks are wired up.
        /// @param auth_service Makes the requests; must outlive this controller.
        /// @param confirm Asks before logging out; must outlive this controller.
        SessionsController(slint::ComponentHandle<AppWindow> ui, scheduler::auth::AuthService& auth_service,
            ConfirmController& confirm);

    private:
        slint::ComponentWeakHandle<AppWindow> ui_;
        scheduler::auth::AuthService& auth_service_;
        ConfirmController& confirm_;
        std::shared_ptr<slint::VectorModel<SessionItem>> items_;
        /// Number of the latest list asked for; replies to earlier ones are dropped.
        std::uint64_t last_load_ = 0;

        void load();
        /// Sends a log out in the background.
        /// @param request The request to make.
        /// @param ends_this_session True if success means this device is signed out.
        void end_sessions(std::function<scheduler::auth::SessionsResult()> request, bool ends_this_session);
};

}
