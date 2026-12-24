# Adding a feature

A feature is extra data on a schedule entry, such as a checklist.
It is stored in the entry's `misc_data`, so the server needs no changes, and it is encrypted along with the title and description.

`misc_data` holds one JSON object with a table per feature:

```json
{"checklist": {"items": ["milk", "eggs"]}, "reminder": {"minutes": 10}}
```

`scheduler::features::Feature<T>` (`src/features/feature.h`) reads and writes one of those tables as a C++ struct, `T`, and leaves the others alone.

This guide builds a checklist.
Steps 1 and 2 define the feature.
Steps 3 and 4 add it to the edit popup.

## 1. Define the data and the feature

Create `src/features/checklist.h`:

```cpp
#pragma once

#include "features/feature.h"

#include <string>
#include <vector>

namespace scheduler::features {

/// The checklist of one entry.
struct Checklist {
    std::vector<std::string> items;
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Checklist, items)

/// Keeps a Checklist in an entry's `misc_data`.
class ChecklistFeature : public Feature<Checklist> {
    protected:
        std::string key() const override { return "checklist"; }
};

}
```

- List every member you want saved in the `NLOHMANN_...` line. A member left out is silently not stored.
- Give members defaults (`int minutes = 10;`). Entries saved before a member existed get the default.
- A struct used as a member needs its own `NLOHMANN_...` line, above the one that uses it.
- `key()` is stored with the user's data. Pick a unique name and never change it.

A header like this needs no `CMakeLists.txt` change.
If you add a `.cpp` file, add it to `scheduler_sources`.

## 2. Use it

The feature object holds no data, so one can be kept as a controller member.

| Call | What it does | Returns |
| --- | --- | --- |
| `read(entry)` | Gets the checklist | `std::optional<Checklist>`, empty if there is none or it doesn't fit the struct |
| `create(entry)` | Adds an empty checklist, unless there is one | `false` on failure |
| `write(entry, value)` | Replaces the checklist | `false` on failure |
| `remove(entry)` | Deletes the checklist | `false` on failure |

Changing calls fail, and leave the entry as it was, when `misc_data` holds something other than a JSON object.
`write` also fails on text that isn't valid UTF-8.

```cpp
features::ChecklistFeature checklist;

Checklist list = checklist.read(entry).value_or(Checklist{});
list.items.push_back("milk");
if (!checklist.write(entry, list)) {
    // Tell the user; the entry is unchanged.
}
```

These only change the `ScheduleEntry` in memory. To save it:

- **Existing entry:** pass it to `ScheduleService::update_entry`.
- **New entry:** write to a blank `ScheduleEntry`, then pass its `misc_data` as the last argument of `create_entry`.

```cpp
scheduler::schedule_handler::ScheduleEntry draft;
checklist.write(draft, list);
schedule_service_.create_entry(title, start_epoch, end_epoch, description, draft.misc_data);
```

Both calls block on the network, so make them off the UI thread, as `EntryController::save` does.

## 3. Add a field to the edit popup

This example edits the items as one comma-separated line.

`QuickAddPanel` is used by both the add and edit popups, so the field is hidden unless asked for.
In `ui/quick-add.slint`, add the properties to `QuickAddPanel`:

```slint
in property <bool> show-checklist: false;
in-out property <string> event-checklist;
```

and the field, after the location `LineEdit`:

```slint
if root.show-checklist: LineEdit {
    text <=> root.event-checklist;
    enabled: !root.is-saving;
    placeholder-text: "Checklist, separated by commas";
    min-height: 40px;
}
```

Pass the value up to the window. In `ui/entry-popup.slint`, add to `EntryPopup`:

```slint
in-out property <string> event-checklist;
```

and inside its `QuickAddPanel`:

```slint
show-checklist: true;
event-checklist <=> root.event-checklist;
```

In `ui/app-window.slint`, add to `AppWindow`:

```slint
in-out property <string> edit-checklist: "";
```

and inside `entry-popup := EntryPopup`:

```slint
event-checklist <=> root.edit-checklist;
```

## 4. Connect it in C++

The edit popup belongs to `EntryController` (`src/components/entry/`).

In `entry.h`, include the feature and add a member:

```cpp
#include "features/checklist.h"
```

```cpp
scheduler::features::ChecklistFeature checklist_;
```

In `entry.cpp`, add these to the unnamed namespace, to convert between the list and the text:

```cpp
std::string join_items(const std::vector<std::string>& items) {
    std::string text;
    for (const std::string& item : items) {
        text += (text.empty() ? "" : ", ") + item;
    }
    return text;
}

std::vector<std::string> split_items(const std::string& text) {
    std::vector<std::string> items;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t comma = std::min(text.find(',', start), text.size());
        const std::size_t first = text.find_first_not_of(' ', start);
        if (first < comma) {
            const std::size_t last = text.find_last_not_of(' ', comma - 1);
            items.push_back(text.substr(first, last - first + 1));
        }
        start = comma + 1;
    }
    return items;
}
```

At the end of `EntryController::fill_form`, show the saved value.
Set it even when there is none, or the previous entry's text stays in the field.

```cpp
const auto list = checklist_.read(base_);
(*ui)->set_edit_checklist(slint::SharedString(list ? join_items(list->items) : ""));
```

In `EntryController::save`, write it into `updated`, before the thread starts:

```cpp
const std::string text((*ui)->get_edit_checklist());
// An untouched field leaves misc_data exactly as it was.
const auto saved = checklist_.read(base_);
if (text != (saved ? join_items(saved->items) : "")) {
    const bool ok = text.empty()
        ? checklist_.remove(updated)
        : checklist_.write(updated, {split_items(text)});
    if (!ok) {
        (*ui)->set_edit_error("The checklist couldn't be saved.");
        return;
    }
}
```

To set it when an event is first added, repeat steps 3 and 4 for the add panel and pass `misc_data` to `create_entry` in `ScheduleController::add_entry`.
To show it on the agenda, add a field to `ScheduleItem` (`ui/types.slint`), fill it in `map_entries_to_items` (`schedule.cpp`), and display it in `ui/schedule-card.slint`.

## Things to watch

- **Size:** a save is limited to 7680 bytes for the whole request, after encryption. All features share it with the title and description.
- **Older app versions:** `write` replaces the feature's whole table, so an app that doesn't know a member drops it when it saves that feature.
- **Changing a member's type:** `read` then returns nothing for old entries. Add a new member instead.
- **Garbled entries:** if an entry couldn't be decrypted, `read` returns nothing and `update_entry` refuses to save it.

## Check it

Debug builds use the test server, so it is safe to save entries while testing.
Save a checklist, restart the app, and open the entry again.
Also open an entry without one, to see that the field is empty.
