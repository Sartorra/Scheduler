#pragma once

#include "features/feature.h"
#include "settings/settings_service.h"

#include <cstdint>
#include <string>

namespace scheduler::features {

/// Key of the Push Back setting: whether events can be pushed back, with their limits and counts.
inline constexpr const char* kPushBackSetting = "push_back";

/// Adds the Push Back setting.
inline void add_push_back_setting(scheduler::settings::SettingsService& settings) {
    settings.add({kPushBackSetting, "Push Back",
        "Move events to a later day from the agenda, and enforce their limits.", true, true, "Push Back"});
}

/// How often one entry has been pushed back to a later day.
struct PushBack {
    /// Start of the entry before it was first pushed back; 0 if it never was.
    std::int64_t original_start = 0;
    /// Times it has been pushed back.
    int count = 0;
    /// Most times it may be pushed back; negative for no limit.
    int max = -1;

    /// @return True if the entry may not be pushed back again.
    bool limit_reached() const { return max >= 0 && count >= max; }
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(PushBack, original_start, count, max)

/// Keeps a PushBack in an entry's `misc_data`.
class PushBackFeature : public Feature<PushBack> {
    public:
        /// Counts one push back. The caller checks limit_reached() first.
        /// @param entry The entry being moved.
        /// @param previous_start Where it started before this move.
        /// @return False if `misc_data` couldn't be changed (see write()).
        bool record_push(scheduler::schedule_handler::ScheduleEntry& entry, std::int64_t previous_start) const {
            PushBack record = read(entry).value_or(PushBack{});
            if(record.count == 0) {
                record.original_start = previous_start;
            }
            ++record.count;
            return write(entry, record);
        }

    protected:
        std::string key() const override { return "push_back"; }
};

}
