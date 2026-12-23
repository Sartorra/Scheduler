#pragma once

#include "app-window.h"

namespace scheduler::components {

/// Gives the UI's `Theme` the system's own colors, when the platform passes them
/// in the `SCHEDULER_SYSTEM_COLORS` environment variable (Android 12 and later,
/// see `MainActivity`). Otherwise the theme keeps the widget style's colors.
/// @param ui UI handle whose `Theme` global is set.
void apply_system_colors(const slint::ComponentHandle<AppWindow>& ui);

}
