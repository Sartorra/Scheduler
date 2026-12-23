#include "confirm.h"

#include <utility>

namespace scheduler::components {

ConfirmController::ConfirmController(slint::ComponentHandle<AppWindow> ui)
    : ui_(ui) {

    ui->on_confirm_accepted([this]() {
        // Moved out first so the action can safely ask another question.
        auto action = std::exchange(on_yes_, nullptr);
        on_no_ = nullptr;
        if (action) {
            action();
        }
    });

    ui->on_confirm_rejected([this]() {
        on_yes_ = nullptr;
        auto action = std::exchange(on_no_, nullptr);
        if (action) {
            action();
        }
    });
}

std::uint64_t ConfirmController::ask(const std::string& question, std::function<void()> on_yes, std::function<void()> on_no) {
    auto ui = ui_.lock();
    if (!ui) {
        return 0;
    }
    dismiss();
    on_yes_ = std::move(on_yes);
    on_no_ = std::move(on_no);
    (*ui)->set_confirm_question(slint::SharedString(question));
    (*ui)->invoke_show_confirm();
    return ++last_question_;
}

void ConfirmController::dismiss_question(std::uint64_t question_id) {
    if (question_id == last_question_) {
        dismiss();
    }
}

void ConfirmController::dismiss() {
    on_yes_ = nullptr;
    on_no_ = nullptr;
    if (auto ui = ui_.lock()) {
        (*ui)->invoke_close_confirm();
    }
}

}
