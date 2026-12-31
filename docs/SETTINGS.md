# Adding a setting

A setting is an on/off switch on the Settings screen, such as Auto Sync, or a choice between a few values, such as Background Sync Interval.
The feature that uses it adds it to `scheduler::settings::SettingsService` (`src/settings/`), which saves it, syncs it and lists it on the screen.
`SettingsService`, `SettingsController` and the `.slint` files need no changes.

This guide adds a setting that hides the time on reminder notifications.

## 1. Describe it

Put the key and a function that adds the setting in a header next to the code that owns it.
Create `src/reminders/hide_times.h`:

```cpp
#pragma once

#include "settings/settings_service.h"

namespace scheduler::reminders {

/// Key of the setting that leaves the time off notifications.
inline constexpr const char* kHideTimesSetting = "hide_reminder_times";

/// Adds the setting.
inline void add_hide_times_setting(scheduler::settings::SettingsService& settings) {
    settings.add({kHideTimesSetting, "Hide reminder times", "Notifications show only the title.", false});
}

}
```

The members of `SettingDefinition`, in order:

| Member | Meaning |
| --- | --- |
| `key` | Name it is saved and synced under |
| `label` | Text beside the switch |
| `detail` | Smaller text under it, saying what being on does |
| `default_value` | Value until the user picks one; `false` if left out |
| `shared` | Whether Sync Settings carries it to other devices; `true` if left out |
| `category` | Page of the Settings screen it is on; `General` if left out. `Account`'s are shown only when signed in |
| `choices`, `default_choice` | Make it a choice instead of a switch; see [Other kinds of setting](#other-kinds-of-setting) |
| `needs` | Keys of switches it has no effect without; it is hidden unless they are all on |

Use `shared = false` for something that only makes sense on one device.

A header like this needs no `CMakeLists.txt` change.

## 2. Add it

In `src/background/services.cpp`, include the header and call the function below the other settings:

```cpp
scheduler::reminders::add_hide_times_setting(settings);
```

Each `category` is a button on the Settings screen that opens a page with its switches. Account is always first.
Category buttons, and the switches on each page, are in the order of these calls.
To put a setting in another category, give every member up to `category`: `false, true, "Reminders"`.
Add every setting here, before the services and controllers that read it are made.

## 3. Read it

Give the code that needs it a reference to the `SettingsService`, and ask by key:

```cpp
if (settings_.get(kHideTimesSetting)) {
    // ...
}
```

`get` is safe from any thread.
Read the value when you need it instead of keeping a copy, and it is always current.

`ReminderService` already has `settings_`, so the example only needs to include the header in `reminder_service.cpp` and, in `ReminderService::update`, clear the text before the reminders are delivered:

```cpp
std::vector<Notification> planned = plan_reminders(result.entries, now);
if (settings_.get(kHideTimesSetting)) {
    for (Notification& notification : planned) {
        notification.text.clear();
    }
}
```

Then pass `planned` to `deliver`.

## 4. React to a change

If something has to happen as soon as the value changes, add a listener:

```cpp
settings.on_change(kHideTimesSetting, [&reminder_service](bool) { reminder_service.refresh(); });
```

For the example, that line goes in `main.cpp`, after `reminder_service` is made, with `settings_service` for `settings`.
A controller adds its listeners in its constructor, as `ScheduleController` does for Auto Sync.

Listeners run on the UI thread, so don't block in one.
They are called when the user flips the switch, when the server's value replaces this device's, and when signing out or changing account puts back the default.
They are not called at startup: read the value with `get` then.
A setting can have any number of listeners.

## Keys

- Pick a unique `snake_case` name and never change it. It is in the user's file and on the server.
- `username`, `sync_settings` and `pending` are taken. A key that is taken is refused and logged.
- To retire a setting, stop adding it. Don't reuse its key for something else.

## Saving and syncing

`settings.json` (`release-settings.json` for a release build) holds one value for each setting that has been changed, by key.
Signing out deletes it, and signing in to another account starts from the defaults.

With Sync Settings on, shared settings go through `/settings/get_settings` and `/settings/set_settings` (see [API.md](API.md)), as one JSON object with the same keys.
The server doesn't look inside it, so a new setting needs no server change.

- A sync takes the server's values, unless a setting was changed on this device since the last upload. Then this device's values replace the server's.
- A setting the server doesn't have yet is uploaded.
- Keys this version doesn't know, from a newer app, are left on the server.
- Settings are **not encrypted**. Don't put anything private in one.

## Other kinds of setting

A choice is a row of buttons. Give it `choices` (the number saved for each, and its label) and `default_choice`, after `category`:

```cpp
settings.add({kSnoozeSetting, "Snooze", "How long a snoozed reminder waits.", false, true, "Reminders",
    {{5, "5 min"}, {10, "10 min"}}, 10});
```

Read it with `get_choice`, and change it with `set_choice`. Its listeners are given `false`, so read the value in them.
Keep it to a few short labels, which have to fit side by side on a phone.

Any other kind, such as free text, needs its own value type in `SettingsService`, a field in `SettingItem` (`ui/types.slint`) and a widget in `ui/settings.slint`.

## Check it

Build, open Settings and flip the switch.
Restart the app and see that it stayed.
Sign out and in again, and see that it is back at its default.
