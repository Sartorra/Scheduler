#include "local_time.h"

#include <cmath>

namespace scheduler::components {

std::tm to_local_tm(std::time_t time) {
    std::tm local_tm{};
#if defined(_WIN32)
    localtime_s(&local_tm, &time);
#else
    localtime_r(&time, &local_tm);
#endif
    return local_tm;
}

// mktime resolves the DST offset for the requested wall-clock time itself.
std::int64_t compute_local_epoch(std::int64_t day_offset, int hour, int minute) {
    std::tm local_tm = to_local_tm(std::time(nullptr));
    local_tm.tm_hour = hour;
    local_tm.tm_min = minute;
    local_tm.tm_sec = 0;
    local_tm.tm_mday += static_cast<int>(day_offset);
    local_tm.tm_isdst = -1;
    return static_cast<std::int64_t>(std::mktime(&local_tm));
}

std::int64_t compute_day_start_epoch(std::int64_t day_offset) {
    return compute_local_epoch(day_offset, 0, 0);
}

// Days from today to the given calendar date. Compares noons so that a DST
// change in between cannot shift the result by a day.
std::int64_t day_offset_of(int year, int month, int day) {
    std::tm target{};
    target.tm_year = year - 1900;
    target.tm_mon = month - 1;
    target.tm_mday = day;
    target.tm_hour = 12;
    target.tm_isdst = -1;
    const double seconds = std::difftime(std::mktime(&target), static_cast<std::time_t>(compute_local_epoch(0, 12, 0)));
    return std::llround(seconds / 86400.0);
}

std::int64_t day_of(std::int64_t time) {
    const std::tm tm = to_local_tm(static_cast<std::time_t>(time));
    return day_offset_of(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
}

}
