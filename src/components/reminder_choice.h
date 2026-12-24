#pragma once

#include <array>
#include <cstddef>
#include <cstdlib>

namespace scheduler::components {

/// Minutes before the start for each item of the Reminder box in `ui/quick-add.slint`, in its order.
inline constexpr std::array<int, 5> kReminderMinutes = {-1, 0, 10, 60, 24 * 60};

/// @return The item of the Reminder box closest to these minutes (negative for Off).
inline int reminder_index(int minutes) {
    if (minutes < 0) {
        return 0;
    }
    std::size_t best = 1;
    for (std::size_t i = 2; i < kReminderMinutes.size(); ++i) {
        if (std::abs(kReminderMinutes[i] - minutes) < std::abs(kReminderMinutes[best] - minutes)) {
            best = i;
        }
    }
    return static_cast<int>(best);
}

}
