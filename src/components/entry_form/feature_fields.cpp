#include "feature_fields.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace scheduler::components {

using scheduler::features::EntryFormFeature;
using scheduler::features::FieldSpec;
using scheduler::schedule_handler::ScheduleEntry;

FeatureFields::FeatureFields(const scheduler::features::EntryFormFeatures& features,
    const scheduler::settings::SettingsService& settings, bool editing)
    : features_(features), settings_(settings), editing_(editing),
      model_(std::make_shared<slint::VectorModel<FeatureField>>()) {
    reset();
}

bool FeatureFields::enabled(const EntryFormFeature& feature) const {
    return feature.setting().empty() || settings_.get(feature.setting());
}

bool FeatureFields::shown(const EntryFormFeature& feature) const {
    return enabled(feature) && (!editing_ || feature.shown_when_editing());
}

void FeatureFields::reset() {
    for (const auto& feature : features_) {
        values_[feature->field().key] = feature->default_value();
    }
    rebuild();
}

void FeatureFields::load(const ScheduleEntry& entry) {
    for (const auto& feature : features_) {
        values_[feature->field().key] = feature->load(entry);
    }
    rebuild();
}

void FeatureFields::rebuild() {
    std::vector<FieldSpec> specs;
    for (const auto& feature : features_) {
        if (shown(*feature)) {
            specs.push_back(feature->field());
        }
    }
    // Each category's fields together, in the order the categories first appear.
    std::vector<std::string> categories;
    for (const auto& spec : specs) {
        if (std::find(categories.begin(), categories.end(), spec.category) == categories.end()) {
            categories.push_back(spec.category);
        }
    }

    std::vector<FeatureField> fields;
    for (const auto& category : categories) {
        bool first = true;
        for (const auto& spec : specs) {
            if (spec.category != category) {
                continue;
            }
            FeatureField field;
            field.key = slint::SharedString(spec.key);
            field.category = slint::SharedString(spec.category);
            field.first_in_category = std::exchange(first, false);
            field.label = slint::SharedString(spec.label);
            field.kind = static_cast<int>(spec.kind);
            std::vector<slint::SharedString> choices;
            for (const auto& choice : spec.choices) {
                choices.emplace_back(choice);
            }
            field.choices = std::make_shared<slint::VectorModel<slint::SharedString>>(std::move(choices));
            field.placeholder = slint::SharedString(spec.placeholder);
            field.value = slint::SharedString(values_.at(spec.key));
            fields.push_back(std::move(field));
        }
    }
    model_->set_vector(std::move(fields));
}

// The model isn't updated: the control already shows the value.
void FeatureFields::set_value(const std::string& key, const std::string& value) {
    values_[key] = value;
    for (std::size_t i = 0; i < model_->row_count(); ++i) {
        auto field = model_->row_data(i);
        if (field && std::string(field->key) == key) {
            field->value = slint::SharedString(value);
            model_->set_row_data(i, *field);
        }
    }
}

std::optional<std::string> FeatureFields::apply(ScheduleEntry& entry) const {
    for (const auto& feature : features_) {
        if (!shown(*feature)) {
            continue;
        }
        if (auto error = feature->save(entry, values_.at(feature->field().key))) {
            return error;
        }
    }
    return std::nullopt;
}

std::optional<std::string> FeatureFields::apply_changes(ScheduleEntry& entry, const ScheduleEntry& original) const {
    for (const auto& feature : features_) {
        const std::string key = feature->field().key;
        // An untouched field leaves misc_data exactly as it was.
        if (!shown(*feature) || values_.at(key) == feature->load(original)) {
            continue;
        }
        if (auto error = feature->save(entry, values_.at(key))) {
            return error;
        }
    }
    return std::nullopt;
}

std::optional<std::string> FeatureFields::moved(ScheduleEntry& entry, std::int64_t previous_start) const {
    for (const auto& feature : features_) {
        if (!enabled(*feature)) {
            continue;
        }
        if (auto error = feature->moved(entry, previous_start)) {
            return error;
        }
    }
    return std::nullopt;
}

}
