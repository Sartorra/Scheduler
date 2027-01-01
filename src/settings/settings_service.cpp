#include "settings_service.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <system_error>

namespace scheduler::settings {
namespace {

// Saved alongside the settings, so not usable as their keys.
bool is_reserved(const std::string& key) {
    return key == "username" || key == "sync_settings" || key == "pending";
}

bool offers(const SettingDefinition& definition, const nlohmann::json& value) {
    if (definition.choices.empty()) {
        return value.is_boolean();
    }
    for (const auto& choice : definition.choices) {
        if (value.is_number_integer() && value == choice.value) {
            return true;
        }
    }
    return false;
}

SettingsSyncResult failure(std::string message) {
    SettingsSyncResult result;
    result.success = false;
    result.error = std::move(message);
    return result;
}

SettingsSyncResult failure(const scheduler::net::HttpsResponse& response) {
    if (!response.error.empty()) {
        return failure("Couldn't reach the server to sync settings.");
    }
    if (response.status_code == 404) {
        return failure("This server can't sync settings yet.");
    }
    return failure("Couldn't sync settings (status " + std::to_string(response.status_code) + ").");
}

}

SettingsService::SettingsService(std::string base_url, scheduler::auth::AuthService& auth_service, std::string file_path)
    : base_url_(std::move(base_url)), auth_service_(auth_service), file_path_(std::move(file_path)) {
    std::ifstream in(file_path_);
    nlohmann::json body = nlohmann::json::parse(in, nullptr, false);
    if (!body.is_object()) {
        return;
    }
    const auto take = [&body](const char* key, auto fallback) {
        const auto found = body.find(key);
        if (found == body.end()) {
            return fallback;
        }
        auto value = fallback;
        try {
            value = found->template get<decltype(fallback)>();
        } catch (const nlohmann::json::exception&) {
        }
        body.erase(found);
        return value;
    };
    username_ = take("username", std::string());
    sync_enabled_ = take("sync_settings", false);
    pending_ = take("pending", false);
    values_ = std::move(body);
}

void SettingsService::add(SettingDefinition definition) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (is_reserved(definition.key) || find_locked(definition.key)) {
        std::cerr << "Setting key already taken: " << definition.key << std::endl;
        return;
    }
    definitions_.push_back(std::move(definition));
}

bool SettingsService::get(const std::string& key) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const SettingDefinition* definition = find_locked(key);
    if (!definition) {
        std::cerr << "No such setting: " << key << std::endl;
        return false;
    }
    return value_locked(*definition);
}

int SettingsService::get_choice(const std::string& key) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const SettingDefinition* definition = find_locked(key);
    if (!definition || definition->choices.empty()) {
        std::cerr << "No such choice: " << key << std::endl;
        return 0;
    }
    return choice_locked(*definition);
}

bool SettingsService::set_choice(const std::string& key, int value) {
    std::lock_guard<std::mutex> lock(mutex_);
    const SettingDefinition* definition = find_locked(key);
    if (!definition || definition->choices.empty() || !offers(*definition, value)
        || choice_locked(*definition) == value) {
        return false;
    }
    values_[key] = value;
    if (definition->shared) {
        pending_ = sync_enabled_;
        ++revision_;
    }
    save_locked();
    return true;
}

bool SettingsService::set(const std::string& key, bool value) {
    std::lock_guard<std::mutex> lock(mutex_);
    const SettingDefinition* definition = find_locked(key);
    if (!definition || !definition->choices.empty() || value_locked(*definition) == value) {
        return false;
    }
    values_[key] = value;
    if (definition->shared) {
        pending_ = sync_enabled_;
        ++revision_;
    }
    save_locked();
    return true;
}

std::vector<Setting> SettingsService::list() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Setting> settings;
    for (const auto& definition : definitions_) {
        // After the last of its category, or at the end if it is the first.
        auto position = settings.end();
        for (auto it = settings.begin(); it != settings.end(); ++it) {
            if (it->definition.category == definition.category) {
                position = it + 1;
            }
        }
        settings.insert(position,
            {definition, value_locked(definition), choice_locked(definition), shown_locked(definition)});
    }
    return settings;
}

void SettingsService::on_change(const std::string& key, std::function<void(bool)> listener) {
    listeners_.emplace_back(key, std::move(listener));
}

void SettingsService::notify(const std::string& key) const {
    const bool value = get(key);
    for (const auto& [name, listener] : listeners_) {
        if (name == key) {
            listener(value);
        }
    }
}

bool SettingsService::sync_enabled() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return sync_enabled_;
}

void SettingsService::set_sync_enabled(bool on) {
    std::lock_guard<std::mutex> lock(mutex_);
    sync_enabled_ = on;
    pending_ = false;
    ++revision_;
    save_locked();
}

std::vector<std::string> SettingsService::use_account(const std::string& username) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> changed;
    if (username == username_) {
        return changed;
    }
    // A file from before anyone was recorded belongs to whoever is here.
    if (!username_.empty()) {
        changed = clear_values_locked();
    }
    username_ = username;
    save_locked();
    return changed;
}

std::vector<std::string> SettingsService::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> changed = clear_values_locked();
    username_.clear();
    std::error_code ec;
    std::filesystem::remove(file_path_, ec);
    return changed;
}

SettingsSyncResult SettingsService::sync() {
    std::lock_guard<std::mutex> syncing(sync_mutex_);
    auth_service_.renew();
    const scheduler::auth::AuthSession session = auth_service_.current_session();

    std::uint64_t revision = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!session.authenticated || !sync_enabled_) {
            return {};
        }
        revision = revision_;
    }

    scheduler::net::HttpsOptions options;
    options.bearer_token = session.token;
    const auto response = http_.post_json(base_url_ + "/settings/get_settings", "{}", options);
    auth_service_.note_response(response.status_code);
    if (!response.ok()) {
        return failure(response);
    }
    const nlohmann::json body = nlohmann::json::parse(response.body, nullptr, false);
    if (!body.is_object() || !body.contains("settings")) {
        return failure("Couldn't sync settings: invalid response from server.");
    }

    // Starts as what the server has, so that keys unknown here survive an upload.
    nlohmann::json merged = body["settings"].is_object() ? body["settings"] : nlohmann::json::object();
    SettingsSyncResult result;
    bool upload = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // Changed here, or signed out, while the request was out.
        if (revision != revision_ || !auth_service_.same_session(session.token)) {
            return {};
        }
        upload = pending_ || !body["settings"].is_object();
        for (const auto& definition : definitions_) {
            if (!definition.shared) {
                continue;
            }
            const auto theirs = merged.find(definition.key);
            const bool has_theirs = theirs != merged.end() && offers(definition, *theirs);
            if (pending_ || !has_theirs) {
                merged[definition.key] = saved_locked(definition);
                upload = true;
            } else if (*theirs != saved_locked(definition)) {
                values_[definition.key] = *theirs;
                result.changed.push_back(definition.key);
            }
        }
        if (!result.changed.empty()) {
            save_locked();
        }
    }
    if (!upload) {
        return result;
    }

    const nlohmann::json request = {{"settings", merged}};
    const auto sent = http_.post_json(base_url_ + "/settings/set_settings", request.dump(), options);
    auth_service_.note_response(sent.status_code);
    if (!sent.ok()) {
        SettingsSyncResult failed = failure(sent);
        failed.changed = std::move(result.changed);
        return failed;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    // A change made meanwhile is still to be sent.
    if (revision == revision_ && pending_) {
        pending_ = false;
        save_locked();
    }
    return result;
}

const SettingDefinition* SettingsService::find_locked(const std::string& key) const {
    for (const auto& definition : definitions_) {
        if (definition.key == key) {
            return &definition;
        }
    }
    return nullptr;
}

bool SettingsService::value_locked(const SettingDefinition& definition) const {
    const auto found = values_.find(definition.key);
    return found != values_.end() && found->is_boolean() ? found->get<bool>() : definition.default_value;
}

int SettingsService::choice_locked(const SettingDefinition& definition) const {
    const auto found = values_.find(definition.key);
    return found != values_.end() && !definition.choices.empty() && offers(definition, *found)
        ? found->get<int>() : definition.default_choice;
}

bool SettingsService::shown_locked(const SettingDefinition& definition) const {
    for (const auto& key : definition.needs) {
        const SettingDefinition* needed = find_locked(key);
        if (needed && (!value_locked(*needed) || !shown_locked(*needed))) {
            return false;
        }
    }
    return true;
}

nlohmann::json SettingsService::saved_locked(const SettingDefinition& definition) const {
    if (definition.choices.empty()) {
        return value_locked(definition);
    }
    return choice_locked(definition);
}

std::vector<std::string> SettingsService::clear_values_locked() {
    std::vector<std::string> changed;
    for (const auto& definition : definitions_) {
        const nlohmann::json initial = definition.choices.empty()
            ? nlohmann::json(definition.default_value) : nlohmann::json(definition.default_choice);
        if (saved_locked(definition) != initial) {
            changed.push_back(definition.key);
        }
    }
    values_ = nlohmann::json::object();
    sync_enabled_ = false;
    pending_ = false;
    ++revision_;
    return changed;
}

void SettingsService::save_locked() const {
    nlohmann::json body = values_;
    body["username"] = username_;
    body["sync_settings"] = sync_enabled_;
    body["pending"] = pending_;
    std::ofstream out(file_path_, std::ios::trunc);
    out << body.dump();
}

}
