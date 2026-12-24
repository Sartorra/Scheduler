#pragma once

#include "features/feature.h"
#include "settings/settings_service.h"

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

}
