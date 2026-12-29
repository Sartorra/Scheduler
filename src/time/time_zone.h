#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace scheduler::timezones {

/// A date and time on the clock of some time zone.
struct WallTime {
    int year = 1970;
    int month = 1;
    int day = 1;
    int hour = 0;
    int minute = 0;
    int second = 0;
};

/// @return The IANA name of the system's zone, e.g. "America/Toronto", or "" if it is unknown.
std::string system_zone();

/// @return The names a user can pick from, sorted.
const std::vector<std::string>& zone_names();

/// @param zone An IANA name. An empty or unknown one means the system's zone.
/// @return Unix seconds of that wall-clock time. A time the clock skips moves
///         forward by the skip, and a repeated one counts as its first.
std::int64_t to_epoch(const std::string& zone, const WallTime& time);

/// @param zone As for to_epoch().
/// @return What the clock in the zone reads at that moment.
WallTime to_wall(const std::string& zone, std::int64_t epoch);

/// @return Days from 1970-01-01 to the date of `time`.
std::int64_t day_number(const WallTime& time);

/// @return The date `number` days after 1970-01-01, at midnight.
WallTime date_of(std::int64_t number);

}
