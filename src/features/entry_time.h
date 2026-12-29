#pragma once

#include "features/feature.h"
#include "time/time_zone.h"

#include <cstdint>
#include <string>

/// How an entry's times are meant: in which zone, and whether it is all day.
/// Not a switchable feature, but kept in `misc_data` like one.
namespace scheduler::features {

struct TimeInfo {
    /// The entry covers one date, not a span of hours.
    bool all_day = false;
    /// IANA zone the times were entered in; "" for the viewer's own.
    std::string zone;
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(TimeInfo, all_day, zone)

/// Keeps a TimeInfo in an entry's `misc_data`.
class TimeInfoFeature : public Feature<TimeInfo> {
    protected:
        std::string key() const override { return "time"; }
};

/// @return The entry's TimeInfo, or the default if it has none.
TimeInfo time_info(const scheduler::schedule_handler::ScheduleEntry& entry);

/// An entry's times as the form shows them.
struct EntryTimes {
    TimeInfo info;
    /// The day it starts, as timezones::day_number().
    std::int64_t day = 0;
    /// Minutes since midnight. Unused when all day.
    int start_minutes = 0;
    int end_minutes = 0;
    /// Days from the start date to the end date.
    std::int64_t span_days = 0;
};

/// @return The entry's times, on the clock of its zone.
EntryTimes read_times(const scheduler::schedule_handler::ScheduleEntry& entry);

/// Sets the entry's start, end and TimeInfo. An all-day entry runs from
/// midnight to the second before the next one.
/// @return False if `misc_data` couldn't be changed; the times are then unchanged.
bool write_times(scheduler::schedule_handler::ScheduleEntry& entry, const EntryTimes& times);

/// Moves the entry to start on another day, at the same time on its zone's clock.
void move_to_day(scheduler::schedule_handler::ScheduleEntry& entry, std::int64_t day);

/// The part of the viewer's calendar an entry takes up, in Unix seconds.
struct Span {
    std::int64_t start = 0;
    std::int64_t end = 0;
};

/// @return The entry's own times, or for an all-day entry, that date in the
///         system's zone, wherever it was made.
Span local_span(const scheduler::schedule_handler::ScheduleEntry& entry);

}
