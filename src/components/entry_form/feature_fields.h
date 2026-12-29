#pragma once

#include "app-window.h"
#include "features/entry_form_feature.h"
#include "settings/settings_service.h"

#include <map>
#include <memory>
#include <optional>
#include <string>

namespace scheduler::components {

/// The feature fields of one form, the add one or the edit one: keeps their
/// values and the model the form draws them from. Fields of features that are
/// off are left out of the model and ignored. UI thread only.
class FeatureFields {
    public:
        /// @param features The form's features; must outlive this object.
        /// @param settings Holds the features' settings; must outlive this object.
        /// @param editing Whether this is the form for existing entries.
        FeatureFields(const scheduler::features::EntryFormFeatures& features,
            const scheduler::settings::SettingsService& settings, bool editing);

        FeatureFields(const FeatureFields&) = delete;
        FeatureFields& operator=(const FeatureFields&) = delete;

        /// @return The model to give the form. It is updated in place by the calls below.
        std::shared_ptr<slint::VectorModel<FeatureField>> model() const { return model_; }

        /// Goes back to the values of a new entry.
        void reset();

        /// Shows an existing entry's values.
        void load(const scheduler::schedule_handler::ScheduleEntry& entry);

        /// Rebuilds the model, after a feature was turned on or off.
        void rebuild();

        /// Takes what the user entered in a field.
        void set_value(const std::string& key, const std::string& value);

        /// Puts the values into a new entry.
        /// @return Why one couldn't be, or nothing on success.
        std::optional<std::string> apply(scheduler::schedule_handler::ScheduleEntry& entry) const;

        /// Puts the values the user changed into an edited entry.
        /// @param original The entry the values were loaded from.
        /// @return Why one couldn't be, or nothing on success.
        std::optional<std::string> apply_changes(scheduler::schedule_handler::ScheduleEntry& entry,
            const scheduler::schedule_handler::ScheduleEntry& original) const;

        /// Tells the features that are on that an edit moved the entry to a later day.
        /// @return Why it may not be moved, or nothing to allow it.
        std::optional<std::string> moved(scheduler::schedule_handler::ScheduleEntry& entry,
            std::int64_t previous_start) const;

    private:
        const scheduler::features::EntryFormFeatures& features_;
        const scheduler::settings::SettingsService& settings_;
        const bool editing_;
        std::map<std::string, std::string> values_;
        std::shared_ptr<slint::VectorModel<FeatureField>> model_;

        bool enabled(const scheduler::features::EntryFormFeature& feature) const;
        bool shown(const scheduler::features::EntryFormFeature& feature) const;
};

}
