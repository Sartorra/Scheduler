#pragma once

#include "json/json.hpp"
#include "schedule_handler/schedule_service.h"

#include <optional>
#include <string>
#include <utility>

namespace scheduler::features {

/// Base class for a feature that keeps its data in a schedule entry's `misc_data`.
/// `misc_data` holds one JSON object with a table per feature, named by key(),
/// and each operation leaves the other features' tables alone. An empty
/// `misc_data` counts as an empty object.
///
/// These only change the entry in memory; save it with ScheduleService.
///
/// @tparam T The feature's data: a default-constructible struct with nlohmann
///         JSON conversion, e.g. from NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT.
template <typename T>
class Feature {
    public:
        virtual ~Feature() = default;

        /// @return This feature's table in the entry, or nothing if there is none or it doesn't convert to T.
        std::optional<T> read(const scheduler::schedule_handler::ScheduleEntry& entry) const {
            const auto root = parse(entry);
            if(!root) {
                return std::nullopt;
            }
            const auto table = root->find(key());
            if(table == root->end() || !table->is_object()) {
                return std::nullopt;
            }
            try {
                return table->template get<T>();
            } catch(const nlohmann::json::exception&) {
                return std::nullopt;
            }
        }

        /// Adds a default T as this feature's table, unless it already has one, which is left as it is.
        /// @return False if `misc_data` couldn't be changed (see write()).
        bool create(scheduler::schedule_handler::ScheduleEntry& entry) const {
            const auto root = parse(entry);
            if(!root) {
                return false;
            }
            return root->contains(key()) || write(entry, T{});
        }

        /// Replaces this feature's table.
        /// @return False, leaving the entry unchanged, if `misc_data` is neither empty nor a
        ///         JSON object, or if `value` holds text that isn't valid UTF-8.
        bool write(scheduler::schedule_handler::ScheduleEntry& entry, const T& value) const {
            auto root = parse(entry);
            if(!root) {
                return false;
            }
            (*root)[key()] = value;
            return store(entry, *root);
        }

        /// Deletes this feature's table. `misc_data` becomes empty if it was the only one.
        /// @return False if `misc_data` couldn't be changed (see write()).
        bool remove(scheduler::schedule_handler::ScheduleEntry& entry) const {
            auto root = parse(entry);
            if(!root) {
                return false;
            }
            return root->erase(key()) == 0 || store(entry, *root);
        }

    protected:
        /// @return The name of this feature's table. It is saved with the entry, so
        ///         it must be unique among features and should never change.
        virtual std::string key() const = 0;

    private:
        static std::optional<nlohmann::json> parse(const scheduler::schedule_handler::ScheduleEntry& entry) {
            if(entry.misc_data.empty()) {
                return nlohmann::json::object();
            }
            auto root = nlohmann::json::parse(entry.misc_data, nullptr, false);
            if(!root.is_object()) {
                return std::nullopt;
            }
            return root;
        }

        static bool store(scheduler::schedule_handler::ScheduleEntry& entry, const nlohmann::json& root) {
            try {
                std::string text = root.empty() ? std::string() : root.dump();
                entry.misc_data = std::move(text);
                return true;
            } catch(const nlohmann::json::exception&) {
                return false;
            }
        }
};

}
