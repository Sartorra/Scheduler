#include "reminder_service.h"

#include "components/schedule/auto_sync.h"
#include "components/schedule/local_time.h"
#include "features/entry_time.h"
#include "features/reminder.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <iostream>
#include <utility>

namespace scheduler::reminders {
namespace {

constexpr std::int64_t kDaySeconds = 24 * 60 * 60;
constexpr std::int64_t kHorizonSeconds = 30 * kDaySeconds;
// Android allows an app 500 alarms.
constexpr std::size_t kMaxReminders = 200;
constexpr auto kRefreshInterval = std::chrono::minutes(15);
// Windows refuses a notification over about 5 KB, and only a few lines are shown anyway.
constexpr std::size_t kMaxTitleCharacters = 200;

// Cuts between characters, never inside a UTF-8 sequence.
std::string shortened(const std::string& title) {
    std::size_t characters = 0;
    for (std::size_t i = 0; i < title.size(); ++i) {
        const bool starts_character = (static_cast<unsigned char>(title[i]) & 0xC0) != 0x80;
        if (starts_character && ++characters > kMaxTitleCharacters) {
            return title.substr(0, i) + "\u2026";
        }
    }
    return title;
}

std::string starts_text(std::int64_t start_epoch, bool all_day) {
    const std::tm tm = scheduler::components::to_local_tm(static_cast<std::time_t>(start_epoch));
    char buffer[64];
    std::strftime(buffer, sizeof(buffer), all_day ? "All day on %b %d" : "Starts %b %d at %I:%M %p", &tm);
    return buffer;
}

}

std::vector<Notification> plan_reminders(
    const std::vector<scheduler::schedule_handler::ScheduleEntry>& entries, std::int64_t now)
{
    std::vector<Notification> planned;
    for (const auto& entry : entries) {
        const auto reminder = scheduler::features::ReminderFeature().read(entry).value_or(scheduler::features::Reminder{});
        if (reminder.minutes < 0) {
            continue;
        }
        // An all-day event starts at this device's midnight.
        const std::int64_t start = scheduler::features::local_span(entry).start;
        const std::int64_t fire_at = start - std::int64_t{reminder.minutes} * 60;
        if (fire_at <= now || fire_at > now + kHorizonSeconds) {
            continue;
        }
        planned.push_back({entry.schedule_id, fire_at,
            entry.unreadable ? std::string("Upcoming event") : shortened(entry.title), starts_text(start, scheduler::features::time_info(entry).all_day)});
    }
    std::sort(planned.begin(), planned.end(), [](const Notification& a, const Notification& b) {
        return a.fire_at < b.fire_at;
    });
    if (planned.size() > kMaxReminders) {
        planned.resize(kMaxReminders);
    }
    return planned;
}

ReminderService::ReminderService(scheduler::auth::AuthService& auth_service,
    scheduler::schedule_handler::ScheduleService& schedule_service,
    const scheduler::settings::SettingsService& settings, std::string file_path)
    : auth_service_(auth_service), schedule_service_(schedule_service), settings_(settings), file_path_(std::move(file_path)),
      worker_([this]() { run(); }) {
}

ReminderService::~ReminderService() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_one();
    worker_.join();
}

void ReminderService::refresh() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        requested_ = true;
    }
    wake_.notify_one();
}

void ReminderService::refresh_and_wait() {
    std::unique_lock<std::mutex> lock(mutex_);
    requested_ = true;
    // The next to start is the first that sees everything from before this call.
    const std::uint64_t wanted = started_ + 1;
    wake_.notify_one();
    updated_.wait(lock, [this, wanted]() { return finished_ >= wanted; });
}

void ReminderService::clear() {
    // On a thread of its own, as deliver() asks, but done before this returns.
    std::thread([this]() {
        std::lock_guard<std::mutex> lock(delivery_mutex_);
        ++generation_;
        if (!deliver(file_path_, "", {}, true)) {
            std::cerr << "Could not cancel the reminders." << std::endl;
        }
    }).join();
}

void ReminderService::run() {
    std::unique_lock<std::mutex> lock(mutex_);
    while (true) {
        wake_.wait_for(lock, kRefreshInterval, [this]() { return requested_ || stopping_; });
        if (stopping_ && !requested_) {
            return;
        }
        requested_ = false;
        ++started_;
        lock.unlock();
        update();
        lock.lock();
        finished_ = started_;
        updated_.notify_all();
    }
}

void ReminderService::update() {
    std::uint64_t generation = 0;
    {
        std::lock_guard<std::mutex> lock(delivery_mutex_);
        generation = generation_;
    }
    const scheduler::auth::AuthSession session = auth_service_.current_session();
    // An expired session keeps its reminders; signing out goes through clear().
    if (!session.authenticated) {
        return;
    }

    // Another account's reminders go, even if this one is still locked.
    const std::string owner = delivered_owner(file_path_);
    if (!owner.empty() && owner != session.username) {
        std::lock_guard<std::mutex> lock(delivery_mutex_);
        if (generation == generation_) {
            deliver(file_path_, "", {}, true);
        }
    }
    // Off cancels what is pending, which needs neither the key nor the schedule.
    if (!settings_.get(scheduler::features::kRemindersSetting)) {
        std::lock_guard<std::mutex> lock(delivery_mutex_);
        if (generation == generation_ && !deliver(file_path_, session.username, {}, false)) {
            std::cerr << "Could not cancel the reminders." << std::endl;
        }
        return;
    }
    if (session.key.empty()) {
        return;
    }

    const std::int64_t now = static_cast<std::int64_t>(std::time(nullptr));
    // A day past the horizon, for reminders that come that long before the start.
    using scheduler::schedule_handler::SyncMode;
    const auto result = schedule_service_.sync_schedule(now, now + kHorizonSeconds + kDaySeconds,
        settings_.get(scheduler::components::kAutoSyncSetting) ? SyncMode::Check : SyncMode::Saved);
    if (!result.success) {
        std::cerr << "Reminder sync failed: " << result.error.message << std::endl;
        return;
    }

    // A PIN set on another device: keep the titles until it is entered here.
    if (session.no_pin && std::any_of(result.entries.begin(), result.entries.end(),
            [](const auto& entry) { return entry.unreadable; })) {
        return;
    }

    std::lock_guard<std::mutex> lock(delivery_mutex_);
    // Signed out, or signed in again, while syncing.
    if (generation != generation_ || !auth_service_.same_session(session.token)) {
        return;
    }
    if (!deliver(file_path_, session.username, plan_reminders(result.entries, now), false)) {
        std::cerr << "Could not schedule the reminders." << std::endl;
    }
}

}
