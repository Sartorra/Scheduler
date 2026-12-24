#include "account.h"

#include <memory>

namespace scheduler::components {

AccountController::AccountController(slint::ComponentHandle<AppWindow> ui, scheduler::auth::AuthService& auth_service, ConfirmController& confirm,
    scheduler::vault::KeyStore& store)
    : ui_(ui), auth_service_(auth_service), confirm_(confirm), store_(store) {

    ui->on_logout_requested([this]() {
        auth_service_.logout();
        store_.forget();
        confirm_.dismiss();

        if (auto ui = ui_.lock()) {
            (*ui)->set_is_authenticated(false);
            (*ui)->set_current_username("");
            (*ui)->set_schedule_items(std::make_shared<slint::VectorModel<ScheduleItem>>());
            (*ui)->set_draft_title("");
            (*ui)->set_draft_date({});
            (*ui)->set_draft_start(-1);
            (*ui)->set_draft_end(-1);
            (*ui)->set_draft_end_chosen(false);
            (*ui)->set_draft_location("");
            (*ui)->set_draft_max_pushbacks("");
            (*ui)->set_is_pushing(false);
            (*ui)->set_push_error("");
            (*ui)->set_add_error("");
            (*ui)->set_is_saving(false);
            (*ui)->invoke_close_entry();
            (*ui)->invoke_close_pin();
            (*ui)->set_pin("");
            (*ui)->set_edit_title("");
            (*ui)->set_edit_date({});
            (*ui)->set_edit_start(-1);
            (*ui)->set_edit_end(-1);
            (*ui)->set_edit_location("");
            (*ui)->set_edit_hint("");
            (*ui)->set_edit_error("");
            (*ui)->set_is_entry_busy(false);
        }
    });
}

}
