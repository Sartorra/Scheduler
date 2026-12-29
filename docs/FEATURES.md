# Adding a feature

A feature is extra data on a schedule entry, such as a priority.
It is stored in the entry's `misc_data`, so the server needs no changes, and it is encrypted along with the title and description.

`misc_data` holds one JSON object with a table per feature:

```json
{"priority": {"level": 2}, "reminder": {"minutes": 10}}
```

`scheduler::features::Feature<T>` (`src/features/feature.h`) reads and writes one of those tables as a C++ struct, `T`, and leaves the others alone.
`scheduler::features::EntryFormFeature` (`src/features/entry_form_feature.h`) puts a field for it on the add and edit form.

This guide builds a priority. Each feature lives in one header, and the form needs no changes.

## 1. Define the data

Create `src/features/priority.h`:

```cpp
#pragma once

#include "features/entry_form_feature.h"
#include "features/feature.h"

#include <string>

namespace scheduler::features {

/// The priority of one entry.
struct Priority {
    int level = 0;
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Priority, level)

/// Keeps a Priority in an entry's `misc_data`.
class PriorityFeature : public Feature<Priority> {
    protected:
        std::string key() const override { return "priority"; }
};

}
```

- List every member you want saved in the `NLOHMANN_...` line. A member left out is silently not stored.
- Give members defaults. Entries saved before a member existed get the default.
- A struct used as a member needs its own `NLOHMANN_...` line, above the one that uses it.
- `key()` is stored with the user's data. Pick a unique name and never change it.

| Call | What it does | Returns |
| --- | --- | --- |
| `read(entry)` | Gets the data | `std::optional<T>`, empty if there is none or it doesn't fit the struct |
| `create(entry)` | Adds a default one, unless there is one | `false` on failure |
| `write(entry, value)` | Replaces it | `false` on failure |
| `remove(entry)` | Deletes it | `false` on failure |

Changing calls fail, and leave the entry as it was, when `misc_data` holds something other than a JSON object.
`write` also fails on text that isn't valid UTF-8.

## 2. Describe its field

In the same header, inside the namespace:

```cpp
/// The Priority field of the add and edit form.
class PriorityFormFeature : public EntryFormFeature {
    public:
        FieldSpec field() const override {
            return {"priority", "Features", "Priority", FieldKind::Choice, {"Normal", "High"}, ""};
        }
        std::string setting() const override { return ""; }
        std::string default_value() const override { return "0"; }
        std::string load(const scheduler::schedule_handler::ScheduleEntry& entry) const override {
            return std::to_string(PriorityFeature().read(entry).value_or(Priority{}).level);
        }
        std::optional<std::string> save(scheduler::schedule_handler::ScheduleEntry& entry,
            const std::string& value) const override {
            if (!PriorityFeature().write(entry, {std::stoi(value)})) {
                return "The priority couldn't be saved.";
            }
            return std::nullopt;
        }
};
```

- `field()` is the key, the category heading, the label, the kind of control, a choice's items and a placeholder.
  Fields with the same category are listed together, so a new name starts a new section.
- Values are text: a choice's index, `"true"` or `"false"` for a switch, otherwise what was typed.
- `setting()` names the setting that turns the feature on, or is `""` if it is always on. See `docs/SETTINGS.md`.
- `save` returns a message to refuse the value. When editing, it is only called if the user changed the field.
- Override `shown_when_editing()` to leave the field off existing entries, and `moved()` to act on, or refuse, a move to a later day.
  `features/push_back.h` does both.

## 3. Register it

In `src/main.cpp`, include the header and add the class to `form_features`:

```cpp
form_features.push_back(std::make_unique<scheduler::features::PriorityFormFeature>());
```

A header like this needs no `CMakeLists.txt` change.
If you add a `.cpp` file, add it to `scheduler_sources`.

## A new kind of control

The kinds are `Choice`, `Number`, `Toggle` and `Text`.
For another, add it to `FieldKind` and draw it in `ui/feature-row.slint`, which sees the kind as its number in that list.

## Showing it on the agenda

Add a field to `ScheduleItem` (`ui/types.slint`), fill it in `map_entries_to_items` (`schedule.cpp`), and display it in `ui/schedule-card.slint`.

## Things to watch

- **Size:** a save is limited to 7680 bytes for the whole request, after encryption. All features share it with the title and description.
- **Older app versions:** `write` replaces the feature's whole table, so an app that doesn't know a member drops it when it saves that feature.
- **Changing a member's type:** `read` then returns nothing for old entries. Add a new member instead.
- **Garbled entries:** if an entry couldn't be decrypted, `read` returns nothing and `update_entry` refuses to save it.
- **The `time` table:** `features/entry_time.h` keeps all-day and the time zone there. Don't use that key.

## Check it

Debug builds use the test server, so it is safe to save entries while testing.
Save a value, restart the app, and open the entry again.
Also open an entry without one, to see that the field shows the default.
