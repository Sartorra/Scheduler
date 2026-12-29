#include "entry_time.h"

namespace scheduler::features {
namespace {

using scheduler::schedule_handler::ScheduleEntry;
namespace timezones = scheduler::timezones;

std::int64_t epoch_at(const std::string& zone, std::int64_t day, int minutes, int second = 0) {
    timezones::WallTime time = timezones::date_of(day);
    time.hour = minutes / 60;
    time.minute = minutes % 60;
    time.second = second;
    return timezones::to_epoch(zone, time);
}

int minutes_of(const timezones::WallTime& time) {
    return time.hour * 60 + time.minute;
}

}

TimeInfo time_info(const ScheduleEntry& entry) {
    return TimeInfoFeature().read(entry).value_or(TimeInfo{});
}

EntryTimes read_times(const ScheduleEntry& entry) {
    EntryTimes times;
    times.info = time_info(entry);
    const auto start = timezones::to_wall(times.info.zone, entry.start_epoch);
    const auto end = timezones::to_wall(times.info.zone, entry.end_epoch);
    times.day = timezones::day_number(start);
    times.start_minutes = minutes_of(start);
    times.end_minutes = minutes_of(end);
    times.span_days = times.info.all_day ? 0 : timezones::day_number(end) - times.day;
    return times;
}

bool write_times(ScheduleEntry& entry, const EntryTimes& times) {
    const TimeInfoFeature feature;
    // A timed entry in the viewer's own zone needs no record.
    const bool needed = times.info.all_day || (!times.info.zone.empty() && times.info.zone != timezones::system_zone());
    if (needed) {
        if (!feature.write(entry, times.info)) {
            return false;
        }
    } else if (feature.read(entry) && !feature.remove(entry)) {
        return false;
    }
    const std::string& zone = times.info.zone;
    if (times.info.all_day) {
        entry.start_epoch = epoch_at(zone, times.day, 0);
        entry.end_epoch = epoch_at(zone, times.day + 1, 0) - 1;
    } else {
        entry.start_epoch = epoch_at(zone, times.day, times.start_minutes);
        entry.end_epoch = epoch_at(zone, times.day + times.span_days, times.end_minutes);
    }
    return true;
}

void move_to_day(ScheduleEntry& entry, std::int64_t day) {
    const TimeInfo info = time_info(entry);
    if (info.all_day) {
        entry.start_epoch = epoch_at(info.zone, day, 0);
        entry.end_epoch = epoch_at(info.zone, day + 1, 0) - 1;
        return;
    }
    const auto start = timezones::to_wall(info.zone, entry.start_epoch);
    const auto end = timezones::to_wall(info.zone, entry.end_epoch);
    const std::int64_t span = timezones::day_number(end) - timezones::day_number(start);
    const std::int64_t length = entry.end_epoch - entry.start_epoch;
    entry.start_epoch = epoch_at(info.zone, day, minutes_of(start), start.second);
    entry.end_epoch = epoch_at(info.zone, day + span, minutes_of(end), end.second);
    // A clock change on the new day could put the end before the start.
    if (entry.end_epoch < entry.start_epoch) {
        entry.end_epoch = entry.start_epoch + length;
    }
}

Span local_span(const ScheduleEntry& entry) {
    const TimeInfo info = time_info(entry);
    if (!info.all_day) {
        return {entry.start_epoch, entry.end_epoch};
    }
    const std::int64_t day = timezones::day_number(timezones::to_wall(info.zone, entry.start_epoch));
    return {epoch_at("", day, 0), epoch_at("", day + 1, 0) - 1};
}

}
