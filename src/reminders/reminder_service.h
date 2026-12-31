#pragma once

#include "auth/auth_service.h"
#include "reminders/notification.h"
#include "schedule_handler/schedule_service.h"
#include "settings/settings_service.h"

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace scheduler::reminders {

/// @param entries Entries as returned by ScheduleService, decrypted.
/// @param now Unix seconds.
/// @return The reminders that come due in the 30 days after `now`, soonest first,
///         at most 200. An entry that couldn't be decrypted is titled "Upcoming event".
///         Titles over 200 characters are cut short.
std::vector<Notification> plan_reminders(
    const std::vector<scheduler::schedule_handler::ScheduleEntry>& entries, std::int64_t now);

/// Keeps the system's pending notifications in step with the schedule, on a
/// thread of its own: when asked, and every 15 minutes. While the schedule is
/// locked or can't be fetched, what is pending stays as it is.
class ReminderService {
    public:
        /// Starts the thread, which waits for the first refresh().
        /// @param auth_service Says who is signed in; must outlive this object.
        /// @param schedule_service Fetches the entries; must outlive this object.
        /// @param settings With auto sync off, reminders are planned from the saved copy; must outlive this object.
        /// @param file_path See deliver().
        ReminderService(scheduler::auth::AuthService& auth_service,
            scheduler::schedule_handler::ScheduleService& schedule_service,
            const scheduler::settings::SettingsService& settings, std::string file_path);

        /// Finishes a refresh that was asked for, then stops the thread.
        ~ReminderService();

        ReminderService(const ReminderService&) = delete;
        ReminderService& operator=(const ReminderService&) = delete;

        /// Asks for the reminders to be brought up to date. Returns at once.
        void refresh();

        /// Like refresh(), but returns once it has been done.
        void refresh_and_wait();

        /// Cancels every reminder, for signing out. Call after the session has ended.
        /// Does not wait for a refresh in progress, whose result is discarded.
        void clear();

    private:
        scheduler::auth::AuthService& auth_service_;
        scheduler::schedule_handler::ScheduleService& schedule_service_;
        const scheduler::settings::SettingsService& settings_;
        std::string file_path_;

        /// Guards requested_, stopping_ and the counts.
        std::mutex mutex_;
        std::condition_variable wake_;
        /// Signalled after each update.
        std::condition_variable updated_;
        /// Counts updates started and finished.
        std::uint64_t started_ = 0;
        std::uint64_t finished_ = 0;
        bool requested_ = false;
        bool stopping_ = false;
        /// Guards generation_ and keeps deliveries apart.
        std::mutex delivery_mutex_;
        /// Counts clear() calls.
        std::uint64_t generation_ = 0;
        /// Last, so that it starts after everything it uses.
        std::thread worker_;

        void run();
        void update();
};

}
