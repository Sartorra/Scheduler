#pragma once

#include <cstdint>
#include <ctime>

namespace scheduler::components {

/// @param time Unix seconds.
/// @return The same instant as local calendar time.
std::tm to_local_tm(std::time_t time);

/// @param day_offset Days from today.
/// @return Unix seconds of the given local wall-clock time on that day.
std::int64_t compute_local_epoch(std::int64_t day_offset, int hour, int minute);

/// @param day_offset Days from today.
/// @return Unix seconds of that day's local midnight.
std::int64_t compute_day_start_epoch(std::int64_t day_offset);

/// @param time Unix seconds.
/// @return Days from today to the local date of that instant.
std::int64_t day_of(std::int64_t time);

/// @param month 1 to 12.
/// @return Days from today to the given calendar date.
std::int64_t day_offset_of(int year, int month, int day);

}
