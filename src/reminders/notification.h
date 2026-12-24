#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace scheduler::reminders {

/// One notification waiting to be shown.
struct Notification {
    /// Id of the schedule entry it is about.
    std::string schedule_id;
    /// When to show it, in Unix seconds.
    std::int64_t fire_at = 0;
    std::string title;
    std::string text;
};

/// Hands the operating system the whole set of pending notifications, replacing
/// what it was given before. On Android they are written to `file_path`, where
/// MainActivity picks them up; on Windows they become scheduled toasts.
/// Takes tens of milliseconds and may be called from any thread but the UI's.
/// @param file_path File that records whose notifications these are.
/// @param username Account they belong to; empty when signed out.
/// @param notifications What should be pending from now on.
/// @param forget_shown Also removes notifications already on screen (Windows).
/// @return False if the system didn't take them.
bool deliver(const std::string& file_path, const std::string& username,
    const std::vector<Notification>& notifications, bool forget_shown);

/// @return The account recorded in `file_path`, or an empty string.
std::string delivered_owner(const std::string& file_path);

}
