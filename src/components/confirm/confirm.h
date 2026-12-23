#pragma once

#include "app-window.h"

#include <cstdint>
#include <functional>
#include <string>

namespace scheduler::components {

/// Drives the yes/no prompt in `AppWindow`. Only one question is pending at a
/// time: asking again replaces the previous one. All methods must be called on
/// the UI thread.
class ConfirmController {
    public:
        /// @param ui UI handle whose `confirm-accepted` and `confirm-rejected` callbacks are wired up.
        explicit ConfirmController(slint::ComponentHandle<AppWindow> ui);

        /// Shows the prompt.
        /// @param question Text of the yes/no question.
        /// @param on_yes Run on the UI thread if the user answers Yes.
        /// @param on_no Run on the UI thread if the user answers No.
        /// @return Number identifying this question, for dismiss_question().
        std::uint64_t ask(const std::string& question, std::function<void()> on_yes, std::function<void()> on_no = {});

        /// Closes the prompt only if it still shows the given question.
        /// @param question_id Value returned by ask().
        void dismiss_question(std::uint64_t question_id);

        /// Closes the prompt, if open, without running its action.
        void dismiss();

    private:
        slint::ComponentWeakHandle<AppWindow> ui_;
        std::function<void()> on_yes_;
        std::function<void()> on_no_;
        std::uint64_t last_question_ = 0;
};

}
