#pragma once

#include "auth/auth_service.h"
#include "json/json.hpp"
#include "net/https_client.h"

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace scheduler::settings {

/// One option of a setting that has several.
struct SettingChoice {
    /// What is saved and synced for it.
    int value = 0;
    /// Text on its button.
    std::string label;
};

/// One setting, on/off or a choice, as the feature that owns it describes it. See docs/SETTINGS.md.
struct SettingDefinition {
    /// Name it is saved and synced under. Unique, and never changed once released.
    /// `username`, `sync_settings` and `pending` are taken.
    std::string key;
    /// Text beside the switch.
    std::string label;
    /// Smaller text under it, saying what being on does.
    std::string detail;
    /// Value until the user picks one.
    bool default_value = false;
    /// Whether Sync Settings carries it to the user's other devices.
    bool shared = true;
    /// Page of the Settings screen it is on. Not saved or synced.
    std::string category = "General";
    /// Makes this a choice between these instead of a switch. `default_value` is
    /// then not used.
    std::vector<SettingChoice> choices;
    /// Value of the choice picked until the user picks one.
    int default_choice = 0;
    /// Keys of the switches this has no effect without. The screen leaves it out
    /// unless they are all on and shown.
    std::vector<std::string> needs;
};

/// A definition and its value now.
struct Setting {
    SettingDefinition definition;
    bool value = false;
    /// The picked value of a choice.
    int choice = 0;
    /// False while a switch it needs is off.
    bool shown = true;
};

struct SettingsSyncResult {
    bool success = true;
    /// Keys whose values the server's replaced; pass each to SettingsService::notify().
    std::vector<std::string> changed;
    /// Why it failed, to show to the user.
    std::string error;
};

/// Keeps one account's settings in a file, and in step with /settings/get_settings and
/// /settings/set_settings (see docs/API.md). It knows only the settings added to it,
/// and leaves any other key it finds as it is. Safe to use from any thread,
/// except as noted.
class SettingsService {
    public:
        /// @param base_url Scheme + host (and optional port) of the schedule API.
        /// @param auth_service Says who is signed in; must outlive this object.
        /// @param file_path Path of the settings file, read now if it exists.
        SettingsService(std::string base_url, scheduler::auth::AuthService& auth_service, std::string file_path);

        SettingsService(const SettingsService&) = delete;
        SettingsService& operator=(const SettingsService&) = delete;

        /// Adds a setting. The order of these calls sets the order they are listed
        /// in (see list()). Add them all before anything reads one. A key that is taken is refused and logged.
        void add(SettingDefinition definition);

        /// @return The value of an added setting. False, and logged, for any other key.
        bool get(const std::string& key) const;

        /// Changes an added setting and saves it. Does not call the listeners.
        /// @return True if the value changed.
        bool set(const std::string& key, bool value);

        /// @return The picked value of an added choice. 0, and logged, for any other key.
        int get_choice(const std::string& key) const;

        /// Picks one of an added choice's values and saves it. Does not call the listeners.
        /// @return True if the value changed. A value it doesn't offer is refused.
        bool set_choice(const std::string& key, int value);

        /// @return Every added setting, grouped by category. Categories, and the
        ///         settings in each, are in the order first added.
        std::vector<Setting> list() const;

        /// @param listener Given the new value when the setting changes, by the
        ///        user or from the server. For a choice it is given false; read
        ///        get_choice(). UI thread only, as is notify().
        void on_change(const std::string& key, std::function<void(bool)> listener);

        /// Calls the listeners of a setting with its value.
        void notify(const std::string& key) const;

        /// @return Whether this device shares its settings through the server.
        bool sync_enabled() const;

        /// Turning this on makes the next sync() take the server's settings, if it has any.
        void set_sync_enabled(bool on);

        /// Goes back to the defaults if the saved settings are another account's.
        /// @return Keys whose values changed; pass each to notify().
        std::vector<std::string> use_account(const std::string& username);

        /// Goes back to the defaults and deletes the file, for signing out.
        /// @return Keys whose values changed; pass each to notify().
        std::vector<std::string> reset();

        /// Fetches the server's settings and takes them, or, after a change made
        /// here or if the server is missing some, uploads this device's over them.
        /// Does nothing while sync_enabled() is false. Blocks; concurrent calls
        /// run one at a time.
        SettingsSyncResult sync();

    private:
        std::string base_url_;
        scheduler::auth::AuthService& auth_service_;
        std::string file_path_;
        scheduler::net::HttpsClient http_;

        /// Keeps syncs apart.
        std::mutex sync_mutex_;
        /// Guards everything below but listeners_, which only the UI thread uses.
        mutable std::mutex mutex_;
        std::vector<SettingDefinition> definitions_;
        /// Values the user or server has set, by key, including unknown ones.
        nlohmann::json values_ = nlohmann::json::object();
        std::string username_;
        bool sync_enabled_ = false;
        /// Set while a change made here hasn't reached the server.
        bool pending_ = false;
        /// Counts changes made here, to spot one made during a request.
        std::uint64_t revision_ = 0;
        std::vector<std::pair<std::string, std::function<void(bool)>>> listeners_;

        const SettingDefinition* find_locked(const std::string& key) const;
        bool value_locked(const SettingDefinition& definition) const;
        int choice_locked(const SettingDefinition& definition) const;
        bool shown_locked(const SettingDefinition& definition) const;
        /// The value as it is saved: a boolean, or a choice's number.
        nlohmann::json saved_locked(const SettingDefinition& definition) const;
        /// Forgets every value. Returns the keys of the added settings that changed.
        std::vector<std::string> clear_values_locked();
        void save_locked() const;
};

}
