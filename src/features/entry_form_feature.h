#pragma once

#include "schedule_handler/schedule_service.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace scheduler::features {

/// The control a feature's field is drawn as. See `ui/feature-row.slint`.
enum class FieldKind {
    /// One of a list; the value is its index.
    Choice,
    /// Digits.
    Number,
    /// A switch; the value is "true" or "false".
    Toggle,
    Text,
};

/// How one field of the add and edit form looks.
struct FieldSpec {
    /// Unique among features.
    std::string key;
    /// Heading it is listed under. Fields with the same one are kept together.
    std::string category = "Features";
    std::string label;
    FieldKind kind = FieldKind::Text;
    /// The items of a Choice.
    std::vector<std::string> choices;
    /// Shown in an empty Number or Text.
    std::string placeholder;
};

/// A feature's part of the add and edit form: one field, kept in an entry's
/// `misc_data`. Make a subclass and add it to the list in `main.cpp`; the form
/// needs no changes. See docs/FEATURES.md. Values are passed as text.
class EntryFormFeature {
    public:
        virtual ~EntryFormFeature() = default;

        virtual FieldSpec field() const = 0;

        /// @return Key of the setting that turns the feature on, or "" if it is always on.
        virtual std::string setting() const = 0;

        /// @return Whether the form for an existing entry has the field.
        virtual bool shown_when_editing() const { return true; }

        /// @return The value the field starts with for a new entry.
        virtual std::string default_value() const = 0;

        /// @return The value that shows the entry as it is.
        virtual std::string load(const scheduler::schedule_handler::ScheduleEntry& entry) const = 0;

        /// Puts a value into the entry. Called for a new entry, and for an
        /// existing one only if the user changed the field.
        /// @return Why it couldn't be, to show to the user, or nothing on success.
        virtual std::optional<std::string> save(scheduler::schedule_handler::ScheduleEntry& entry,
            const std::string& value) const = 0;

        /// Called when an edit moves an entry to a later day.
        /// @param entry The entry as it is about to be saved.
        /// @param previous_start Where it started before.
        /// @return Why it may not be moved, or nothing to allow it.
        virtual std::optional<std::string> moved(scheduler::schedule_handler::ScheduleEntry& entry,
            std::int64_t previous_start) const {
            (void)entry;
            (void)previous_start;
            return std::nullopt;
        }
};

/// The features of the form, in the order their fields are listed.
using EntryFormFeatures = std::vector<std::unique_ptr<EntryFormFeature>>;

}
