#pragma once

#include "features/entry_form_feature.h"
#include "features/feature.h"
#include "settings/settings_service.h"

#include <array>
#include <cstddef>
#include <cstdlib>
#include <string>

namespace scheduler::features {

/// Key of the Reminders setting: whether reminder notifications are sent.
inline constexpr const char* kRemindersSetting = "reminders";

/// Adds the Reminders setting.
inline void add_reminders_setting(scheduler::settings::SettingsService& settings) {
    settings.add({kRemindersSetting, "Reminders",
        "Notify you before events start.", true, true, "Reminders"});
}

/// When to remind the user of one entry.
struct Reminder {
    /// Minutes before the start; 0 at the start, negative for no reminder.
    /// Entries without this table get the default.
    int minutes = 10;
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Reminder, minutes)

/// Keeps a Reminder in an entry's `misc_data`.
class ReminderFeature : public Feature<Reminder> {
    protected:
        std::string key() const override { return "reminder"; }
};

/// Minutes before the start for each choice of the Reminder field, in its order.
inline constexpr std::array<int, 5> kReminderMinutes = {-1, 0, 10, 60, 24 * 60};

/// @return The choice closest to these minutes (negative for Off).
inline int reminder_index(int minutes) {
    if (minutes < 0) {
        return 0;
    }
    std::size_t best = 1;
    for (std::size_t i = 2; i < kReminderMinutes.size(); ++i) {
        if (std::abs(kReminderMinutes[i] - minutes) < std::abs(kReminderMinutes[best] - minutes)) {
            best = i;
        }
    }
    return static_cast<int>(best);
}

/// The Reminder field of the add and edit form.
class ReminderFormFeature : public EntryFormFeature {
    public:
        FieldSpec field() const override {
            return {"reminder", "Features", "Reminder", FieldKind::Choice,
                {"Off", "At start", "10 minutes before", "1 hour before", "1 day before"}, ""};
        }
        std::string setting() const override { return kRemindersSetting; }
        std::string default_value() const override { return std::to_string(reminder_index(Reminder{}.minutes)); }
        std::string load(const scheduler::schedule_handler::ScheduleEntry& entry) const override {
            return std::to_string(reminder_index(ReminderFeature().read(entry).value_or(Reminder{}).minutes));
        }
        std::optional<std::string> save(scheduler::schedule_handler::ScheduleEntry& entry,
            const std::string& value) const override {
            const ReminderFeature feature;
            const int minutes = kReminderMinutes.at(std::stoi(value));
            // The default needs no record on an entry that has none.
            if (minutes == Reminder{}.minutes && !feature.read(entry)) {
                return std::nullopt;
            }
            if (!feature.write(entry, {minutes})) {
                return "The reminder couldn't be saved.";
            }
            return std::nullopt;
        }
};

}
