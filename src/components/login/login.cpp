#include "login.h"

#include <iostream>
#include <string>
#include <thread>
#include <utility>

namespace scheduler::components {

LoginController::LoginController(slint::ComponentHandle<AppWindow> ui, scheduler::auth::AuthService& auth_service)
    : ui_(ui), auth_service_(auth_service) {
    
    
    ui->on_login_requested([this](slint::SharedString username, slint::SharedString password, bool remember_me) {
        if(auto ui = ui_.lock()) {
            (*ui)->set_login_loading(true);
            (*ui)->set_login_error("");
        }
        std::cout << "Login was requested, now attempting to create thread to login." << std::endl;
        std::thread([this, username = std::string(username), password = std::string(password), remember_me]() {
            std::cout << "Attempting to login." << std::endl;
            auto result = auth_service_.login(username, password, remember_me);

            slint::invoke_from_event_loop([this, result = std::move(result), username]() {
                auto ui = ui_.lock();
                if(!ui) {
                    return;
                }
                std::cout << "Attempting to login" << std::endl;
                (*ui)->set_login_loading(false);

                if(result.success) {
                    (*ui)->set_is_authenticated(true);
                    (*ui)->set_current_username(slint::SharedString(username));
                    (*ui)->invoke_close_login();
                    (*ui)->invoke_unlock_requested();
                } else {
                    (*ui)->set_login_error(slint::SharedString(result.error.message));
                }
            });
        }).detach();
    });

    ui->on_register_requested([this](slint::SharedString username, slint::SharedString password, bool remember_me) {
        if(auto ui = ui_.lock()) {
            (*ui)->set_login_loading(true);
            (*ui)->set_login_error("");
        }
        std::thread([this, username = std::string(username), password = std::string(password), remember_me]() {
            auto register_result = auth_service_.register_account(username, password);

            if(!register_result.success) {
                slint::invoke_from_event_loop([this, register_result = std::move(register_result)]() {
                    auto ui = ui_.lock();
                    if(!ui) {
                        return;
                    }
                    (*ui)->set_login_loading(false);
                    (*ui)->set_login_error(slint::SharedString(register_result.error.message));
                });
                return;
            }

            // /account/register does not log the user in, so chain straight into login with the
            // same credentials to leave the user signed in without retyping anything.
            auto login_result = auth_service_.login(username, password, remember_me);

            slint::invoke_from_event_loop([this, login_result = std::move(login_result), username]() {
                auto ui = ui_.lock();
                if(!ui) {
                    return;
                }
                (*ui)->set_login_loading(false);

                if(login_result.success) {
                    (*ui)->set_is_authenticated(true);
                    (*ui)->set_current_username(slint::SharedString(username));
                    (*ui)->invoke_close_login();
                    (*ui)->invoke_unlock_requested();
                } else {
                    (*ui)->invoke_reset_login_form();
                    (*ui)->set_login_error(slint::SharedString("Account created! Please sign in with your password."));
                }
            });
        }).detach();
    });
}

}
