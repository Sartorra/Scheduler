#include "schedule_service.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

#include "crypto/crypto.h"
#include "crypto/e2e.h"
#include "json/json.hpp"

namespace scheduler::schedule_handler {
namespace {

// A mismatched range this long or shorter is downloaded instead of halved.
constexpr std::int64_t kLeafSeconds = 7 * 24 * 60 * 60;

// The server takes 65536 bytes per request, headers included.
constexpr std::size_t kMaxBodyBytes = 65024;

// The most entries /schedule/get_schedule returns in one page.
constexpr int kPageLimit = 500;


std::int64_t to_epoch(std::chrono::year_month_day date) {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::sys_days(date).time_since_epoch()).count();
}

// First second of the UTC half-year containing epoch.
std::int64_t block_start(std::int64_t epoch) {
    using namespace std::chrono;
    const year_month_day date(floor<days>(sys_seconds(seconds(epoch))));
    const month first = date.month() <= June ? January : July;
    return to_epoch(date.year() / first / 1);
}

std::int64_t next_block_start(std::int64_t start) {
    using namespace std::chrono;
    const year_month_day date(floor<days>(sys_seconds(seconds(start))));
    return to_epoch(year_month_day(date.year() / date.month() / date.day()) + months(6));
}

bool overlaps(const ScheduleEntry& entry, std::int64_t start_epoch, std::int64_t end_epoch) {
    return entry.end_epoch >= start_epoch && entry.start_epoch <= end_epoch;
}

std::string strip_trailing_slash(std::string url) {
    while(!url.empty() && url.back() == '/') {
        url.pop_back();
    }
    return url;
}

ScheduleError make_validation_error(std::string message) {
    ScheduleError error;
    error.kind = ScheduleErrorKind::Validation;
    error.message = std::move(message);
    return error;
}

ScheduleError make_network_error(const std::string& detail) {
    ScheduleError error;
    error.kind = ScheduleErrorKind::Network;
    error.message = "network error: " + detail;
    return error;
}

ScheduleError make_parse_error() {
    ScheduleError error;
    error.kind = ScheduleErrorKind::Parse;
    error.message = "invalid response from server";
    return error;
}

ScheduleError make_http_error(long status, const nlohmann::json* body) {
    ScheduleError error;
    error.kind = ScheduleErrorKind::Http;
    error.http_status = status;

    if(body && body->contains("error") && (*body)["error"].is_string()) {
        error.server_error = (*body)["error"].get<std::string>();
    }

    error.message = error.server_error.empty()
        ? ("request failed with status " + std::to_string(status))
        : error.server_error;

    return error;
}

bool try_parse_json(const std::string& body, nlohmann::json& out) {
    try {
        out = nlohmann::json::parse(body);
        return true;
    } catch(const nlohmann::json::exception&) {
        return false;
    }
}

std::optional<ScheduleError> validate_create_request(
    const std::string& title,
    std::int64_t start_epoch,
    std::int64_t end_epoch)
{
    if(title.empty()) {
        return make_validation_error("title must not be empty");
    }
    if(end_epoch < start_epoch) {
        return make_validation_error("end_epoch must not be before start_epoch");
    }
    return std::nullopt;
}

std::optional<ScheduleError> validate_window(
    const std::optional<std::int64_t>& start_epoch,
    const std::optional<std::int64_t>& end_epoch)
{
    if(start_epoch.has_value() && end_epoch.has_value() && *end_epoch < *start_epoch) {
        return make_validation_error("end_epoch must not be before start_epoch");
    }
    return std::nullopt;
}

bool parse_schedule_entry(const nlohmann::json& item, ScheduleEntry& out) {
    if(!item.is_object()
        || !item.contains("schedule_id") || !item["schedule_id"].is_string()
        || !item.contains("title") || !item["title"].is_string()
        || !item.contains("description") || !item["description"].is_string()
        || !item.contains("start_epoch")
        || !item.contains("end_epoch")
        || !item.contains("misc_data") || !item["misc_data"].is_string()
        || !item.contains("version")) {
        return false;
    }

    try {
        out.schedule_id = item["schedule_id"].get<std::string>();
        out.title = item["title"].get<std::string>();
        out.description = item["description"].get<std::string>();
        out.start_epoch = item["start_epoch"].get<std::int64_t>();
        out.end_epoch = item["end_epoch"].get<std::int64_t>();
        out.misc_data = item["misc_data"].get<std::string>();
        out.version = item["version"].get<std::int64_t>();
    } catch(const nlohmann::json::exception&) {
        return false;
    }

    return true;
}

bool parse_schedule_entries(const nlohmann::json& array, std::vector<ScheduleEntry>& out) {
    if(!array.is_array()) {
        return false;
    }

    std::vector<ScheduleEntry> parsed;
    parsed.reserve(array.size());
    for(const auto& item : array) {
        ScheduleEntry entry;
        if(!parse_schedule_entry(item, entry)) {
            return false;
        }
        parsed.push_back(std::move(entry));
    }

    out = std::move(parsed);
    return true;
}

// Replaces the three text fields of a request or cache object with ciphertext.
std::optional<ScheduleError> encrypt_text_fields(nlohmann::json& object, const std::string& key) {
    for(const char* field : {"title", "description", "misc_data"}) {
        const auto sealed = crypto::encrypt_field(key, field, object[field].get<std::string>());
        if(!sealed) {
            return make_validation_error("could not encrypt; sign in again");
        }
        object[field] = *sealed;
    }
    return std::nullopt;
}

std::optional<ScheduleError> validate_body_size(const std::string& body) {
    if(body.size() > kMaxBodyBytes) {
        return make_validation_error("this event's text is too long to save");
    }
    return std::nullopt;
}

void decrypt_entries(std::vector<ScheduleEntry>& entries, const std::string& key) {
    for(ScheduleEntry& entry : entries) {
        const auto open = [&](std::string& value, const char* field) {
            if(auto text = crypto::decrypt_field(key, field, value)) {
                value = std::move(*text);
            } else {
                // Left as stored, so it shows up garbled.
                entry.unreadable = true;
            }
        };
        open(entry.title, "title");
        open(entry.description, "description");
        open(entry.misc_data, "misc_data");
    }
}

bool is_encrypted(const ScheduleEntry& entry) {
    return entry.title.starts_with("enc:") || entry.description.starts_with("enc:")
        || entry.misc_data.starts_with("enc:");
}

// The entry decrypted with `key`, marked unreadable if that key doesn't open it.
ScheduleEntry opened_with(const ScheduleEntry& entry, const std::string& key) {
    std::vector<ScheduleEntry> copy = {entry};
    decrypt_entries(copy, key);
    return copy.front();
}

nlohmann::json entry_to_json(const ScheduleEntry& entry) {
    return {
        {"schedule_id", entry.schedule_id},
        {"title", entry.title},
        {"description", entry.description},
        {"start_epoch", entry.start_epoch},
        {"end_epoch", entry.end_epoch},
        {"misc_data", entry.misc_data},
        {"version", entry.version},
    };
}

}

std::string compute_schedule_sha256(const std::vector<ScheduleEntry>& entries, std::int64_t user_id) {
    // The server sorts by id as a string, so "10" comes before "9".
    std::vector<const ScheduleEntry*> sorted;
    sorted.reserve(entries.size());
    for(const auto& entry : entries) {
        sorted.push_back(&entry);
    }
    std::sort(sorted.begin(), sorted.end(), [](const ScheduleEntry* a, const ScheduleEntry* b) {
        return a->schedule_id < b->schedule_id;
    });

    const std::string user = std::to_string(user_id);

    crypto::Sha256 hasher;
    hasher.add(static_cast<std::int64_t>(sorted.size()));
    for(const ScheduleEntry* entry : sorted) {
        hasher.add(entry->schedule_id);
        hasher.add(user);
        hasher.add(entry->title);
        hasher.add(entry->description);
        hasher.add(entry->start_epoch);
        hasher.add(entry->end_epoch);
        hasher.add(entry->misc_data);
        hasher.add(entry->version);
    }
    return hasher.finalize_hex();
}

ScheduleService::ScheduleService(std::string base_url, scheduler::auth::AuthService& auth_service, std::string cache_file_path)
    : base_url_(strip_trailing_slash(std::move(base_url))),
      auth_service_(auth_service),
      cache_file_path_(std::move(cache_file_path)) {
}

std::string ScheduleService::build_url(const std::string& path) const {
    return base_url_ + path;
}

std::optional<std::int64_t> ScheduleService::current_user_id(ScheduleError& error_out) {
    const std::string token = auth_service_.current_session().token;
    if(!token.empty() && token == user_id_token_) {
        return user_id_;
    }

    const scheduler::auth::HealthResult health = auth_service_.check_session();
    if(!health.success) {
        error_out.kind = health.error.kind == scheduler::auth::AuthErrorKind::Network ? ScheduleErrorKind::Network
            : health.error.kind == scheduler::auth::AuthErrorKind::Http ? ScheduleErrorKind::Http
            : ScheduleErrorKind::Parse;
        error_out.http_status = health.error.http_status;
        error_out.message = health.error.message;
        return std::nullopt;
    }
    if(!health.authenticated) {
        error_out.kind = ScheduleErrorKind::Http;
        error_out.http_status = 401;
        error_out.message = "Authentication required";
        return std::nullopt;
    }
    // The session may have changed while /health was in flight.
    if(!health.user_id || auth_service_.current_session().token != token) {
        error_out = make_parse_error();
        error_out.message = "could not determine the signed-in user";
        return std::nullopt;
    }

    user_id_token_ = token;
    user_id_ = *health.user_id;
    return user_id_;
}

CreateScheduleResult ScheduleService::create_entry(
    const std::string& title,
    std::int64_t start_epoch,
    std::int64_t end_epoch,
    const std::string& description,
    const std::string& misc_data) const
{
    CreateScheduleResult result;
    auth_service_.renew();

    if(auto validation_error = validate_create_request(title, start_epoch, end_epoch)) {
        result.error = *validation_error;
        return result;
    }

    const scheduler::auth::AuthSession session = auth_service_.current_session();

    nlohmann::json request_body = {
        {"title", title},
        {"start_epoch", start_epoch},
        {"end_epoch", end_epoch},
        {"description", description},
        {"misc_data", misc_data},
    };

    if(auto encryption_error = encrypt_text_fields(request_body, session.key)) {
        result.error = *encryption_error;
        return result;
    }
    const std::string payload = request_body.dump();
    if(auto size_error = validate_body_size(payload)) {
        result.error = *size_error;
        return result;
    }
    if(auto key_error = check_key(session)) {
        result.error = *key_error;
        return result;
    }

    net::HttpsOptions options;
    options.bearer_token = session.token;

    const net::HttpsResponse response = http_.post_json(build_url("/schedule/create_schedule"), payload, options);
    auth_service_.note_response(response.status_code);

    if(!response.error.empty()) {
        result.error = make_network_error(response.error);
        return result;
    }

    nlohmann::json body;
    const bool parsed = try_parse_json(response.body, body);

    if(response.status_code == 201) {
        if(!parsed || !body.contains("schedule_id") || !body["schedule_id"].is_string() || !body.contains("version")) {
            result.error = make_parse_error();
            return result;
        }

        try {
            result.schedule_id = body["schedule_id"].get<std::string>();
            result.version = body["version"].get<std::int64_t>();
        } catch(const nlohmann::json::exception&) {
            result.error = make_parse_error();
            return result;
        }

        result.success = true;
        return result;
    }

    result.error = make_http_error(response.status_code, parsed ? &body : nullptr);
    return result;
}

UpdateScheduleResult ScheduleService::update_entry(const ScheduleEntry& entry) const {
    UpdateScheduleResult result;
    auth_service_.renew();

    if(auto validation_error = validate_create_request(entry.title, entry.start_epoch, entry.end_epoch)) {
        result.error = *validation_error;
        return result;
    }

    if(entry.unreadable) {
        result.error = make_validation_error("This event is garbled, so it can't be changed.");
        return result;
    }

    const scheduler::auth::AuthSession session = auth_service_.current_session();
    nlohmann::json request_body = entry_to_json(entry);
    if(auto encryption_error = encrypt_text_fields(request_body, session.key)) {
        result.error = *encryption_error;
        return result;
    }
    const std::string payload = request_body.dump();
    if(auto size_error = validate_body_size(payload)) {
        result.error = *size_error;
        return result;
    }

    if(auto key_error = check_key(session)) {
        result.error = *key_error;
        return result;
    }

    net::HttpsOptions options;
    options.bearer_token = session.token;

    const net::HttpsResponse response = http_.post_json(build_url("/schedule/change_schedule"), payload, options);
    auth_service_.note_response(response.status_code);

    if(!response.error.empty()) {
        result.error = make_network_error(response.error);
        return result;
    }

    nlohmann::json body;
    const bool parsed = try_parse_json(response.body, body);

    if(response.status_code != 200) {
        result.error = make_http_error(response.status_code, parsed ? &body : nullptr);
        return result;
    }

    if(!parsed || !body.contains("version") || !body["version"].is_number_integer()) {
        result.error = make_parse_error();
        return result;
    }

    result.version = body["version"].get<std::int64_t>();
    result.success = true;
    return result;
}

DeleteScheduleResult ScheduleService::delete_entry(const std::string& schedule_id, std::int64_t version) const {
    DeleteScheduleResult result;
    auth_service_.renew();

    const nlohmann::json request_body = {
        {"schedule_id", schedule_id},
        {"version", version},
    };

    net::HttpsOptions options;
    options.bearer_token = auth_service_.current_session().token;

    const net::HttpsResponse response = http_.post_json(build_url("/schedule/delete_schedule"), request_body.dump(), options);
    auth_service_.note_response(response.status_code);

    if(!response.error.empty()) {
        result.error = make_network_error(response.error);
        return result;
    }

    if(response.status_code != 200) {
        nlohmann::json body;
        const bool parsed = try_parse_json(response.body, body);
        result.error = make_http_error(response.status_code, parsed ? &body : nullptr);
        return result;
    }

    result.success = true;
    return result;
}

GetScheduleResult ScheduleService::get_entries(
    std::optional<std::int64_t> start_epoch,
    std::optional<std::int64_t> end_epoch) const
{
    auth_service_.renew();
    const scheduler::auth::AuthSession session = auth_service_.current_session();
    GetScheduleResult result = fetch_entries(session, start_epoch, end_epoch);
    decrypt_entries(result.entries, session.key);
    return result;
}

GetScheduleResult ScheduleService::fetch_entries(
    const scheduler::auth::AuthSession& session,
    std::optional<std::int64_t> start_epoch,
    std::optional<std::int64_t> end_epoch) const
{
    GetScheduleResult result;

    if(auto validation_error = validate_window(start_epoch, end_epoch)) {
        result.error = *validation_error;
        return result;
    }

    nlohmann::json request_body = {{"limit", kPageLimit}};
    if(start_epoch) {
        request_body["start_epoch"] = *start_epoch;
    }
    if(end_epoch) {
        request_body["end_epoch"] = *end_epoch;
    }

    net::HttpsOptions options;
    options.bearer_token = session.token;

    // Nothing is returned until every page has arrived: callers take a
    // successful result to be the whole window.
    std::vector<ScheduleEntry> entries;
    while(true) {
        const net::HttpsResponse response = http_.post_json(build_url("/schedule/get_schedule"), request_body.dump(), options);
        auth_service_.note_response(response.status_code);

        if(!response.error.empty()) {
            result.error = make_network_error(response.error);
            return result;
        }

        nlohmann::json body;
        const bool parsed = try_parse_json(response.body, body);

        if(response.status_code != 200) {
            result.error = make_http_error(response.status_code, parsed ? &body : nullptr);
            return result;
        }

        std::vector<ScheduleEntry> page;
        if(!parsed || !body.contains("entries") || !parse_schedule_entries(body["entries"], page)) {
            result.error = make_parse_error();
            return result;
        }
        std::move(page.begin(), page.end(), std::back_inserter(entries));

        // A server without pagination sends everything and no cursor.
        if(!body.contains("next_after_id") || body["next_after_id"].is_null()) {
            break;
        }
        const nlohmann::json& next = body["next_after_id"];
        // A cursor that doesn't move would loop forever.
        if(!next.is_string() || (request_body.contains("after_id") && request_body["after_id"] == next)) {
            result.error = make_parse_error();
            return result;
        }
        request_body["after_id"] = next;
    }

    result.entries = std::move(entries);
    result.success = true;
    return result;
}

std::vector<ScheduleEntry> ScheduleService::cached_entries(std::int64_t start_epoch, std::int64_t end_epoch) const {
    std::vector<ScheduleEntry> matching;
    for(const auto& [id, entry] : entries_) {
        if(overlaps(entry, start_epoch, end_epoch)) {
            matching.push_back(entry);
        }
    }
    return matching;
}

std::optional<ScheduleError> ScheduleService::check_key(const scheduler::auth::AuthSession& session) const {
    GetScheduleResult fetch = fetch_entries(session, std::nullopt, std::nullopt);
    if(!fetch.success) {
        return fetch.error;
    }
    decrypt_entries(fetch.entries, session.key);
    const bool garbled = std::any_of(fetch.entries.begin(), fetch.entries.end(), [](const ScheduleEntry& entry) {
        return entry.unreadable;
    });
    if(garbled) {
        return make_validation_error(session.no_pin
            ? "Some events are garbled, so nothing can be saved. If you set a PIN on another device, sign in again and enter it, or delete them."
            : "Some events are garbled, so nothing can be saved. Re-enter your PIN in Settings, or delete them.");
    }
    return std::nullopt;
}

std::optional<KeySurvey> ScheduleService::survey_keys(const std::string& pin_key, const std::string& open_key) const {
    auth_service_.renew();
    const GetScheduleResult fetch = fetch_entries(auth_service_.current_session(), std::nullopt, std::nullopt);
    if(!fetch.success) {
        return std::nullopt;
    }
    KeySurvey survey;
    for(const ScheduleEntry& entry : fetch.entries) {
        if(!is_encrypted(entry)) {
            continue;
        }
        if(!opened_with(entry, pin_key).unreadable) {
            ++survey.with_pin;
        } else if(!opened_with(entry, open_key).unreadable) {
            ++survey.without_pin;
        } else {
            ++survey.neither;
        }
    }
    return survey;
}

void ScheduleService::on_converted(std::function<void(const std::string&)> listener) {
    converted_listener_ = std::move(listener);
}

void ScheduleService::convert_to_pin(const scheduler::auth::AuthSession& session) {
    const GetScheduleResult fetch = fetch_entries(session, std::nullopt, std::nullopt);
    if(!fetch.success) {
        return;
    }
    std::string open_key = crypto::derive_data_key(session.username, session.seed, "");

    net::HttpsOptions options;
    options.bearer_token = session.token;

    // Anything that fails is tried again at the next sync.
    bool finished = true;
    for(const ScheduleEntry& entry : fetch.entries) {
        if(!is_encrypted(entry) || !opened_with(entry, session.key).unreadable) {
            continue;
        }
        const ScheduleEntry plain = opened_with(entry, open_key);
        if(plain.unreadable) {
            continue;
        }
        nlohmann::json request_body = entry_to_json(plain);
        if(encrypt_text_fields(request_body, session.key)) {
            finished = false;
            continue;
        }
        const net::HttpsResponse response = http_.post_json(build_url("/schedule/change_schedule"), request_body.dump(), options);
        auth_service_.note_response(response.status_code);
        // A deleted event (404) needs nothing more.
        if(!response.error.empty() || (response.status_code != 200 && response.status_code != 404)) {
            finished = false;
        }
    }
    crypto::wipe(open_key);

    if(finished) {
        auth_service_.finish_converting(session.token);
        if(converted_listener_) {
            converted_listener_(session.username);
        }
    }
}

bool ScheduleService::fetch_range(std::int64_t start_epoch, std::int64_t end_epoch, ScheduleError& error_out) {
    GetScheduleResult fetch = fetch_entries(auth_service_.current_session(), start_epoch, end_epoch);
    if(!fetch.success) {
        error_out = fetch.error;
        return false;
    }

    // Anything cached here that the server no longer returns was deleted or moved.
    std::set<std::string> returned;
    for(const auto& entry : fetch.entries) {
        returned.insert(entry.schedule_id);
    }
    std::erase_if(entries_, [&](const auto& item) {
        return overlaps(item.second, start_epoch, end_epoch) && !returned.contains(item.first);
    });
    for(auto& entry : fetch.entries) {
        const std::string id = entry.schedule_id;
        const auto cached = entries_.find(id);
        if(cached == entries_.end() || cached->second.version < entry.version) {
            entries_.insert_or_assign(id, std::move(entry));
        }
    }
    return true;
}

bool ScheduleService::sync_range(std::int64_t start_epoch, std::int64_t end_epoch, std::int64_t user_id, bool& changed,
    ScheduleError& error_out)
{
    const nlohmann::json request_body = {
        {"sha256", compute_schedule_sha256(cached_entries(start_epoch, end_epoch), user_id)},
        {"start_epoch", start_epoch},
        {"end_epoch", end_epoch},
    };

    net::HttpsOptions options;
    options.bearer_token = auth_service_.current_session().token;

    const net::HttpsResponse response = http_.post_json(build_url("/schedule/check_schedule"), request_body.dump(), options);
    auth_service_.note_response(response.status_code);

    if(!response.error.empty()) {
        error_out = make_network_error(response.error);
        return false;
    }

    nlohmann::json body;
    const bool parsed = try_parse_json(response.body, body);

    if(response.status_code != 200) {
        error_out = make_http_error(response.status_code, parsed ? &body : nullptr);
        return false;
    }

    if(!parsed || !body.contains("up_to_date") || !body["up_to_date"].is_boolean()) {
        error_out = make_parse_error();
        return false;
    }

    if(body["up_to_date"].get<bool>()) {
        return true;
    }

    if(end_epoch - start_epoch < kLeafSeconds) {
        changed = true;
        return fetch_range(start_epoch, end_epoch, error_out);
    }

    const std::int64_t middle = start_epoch + (end_epoch - start_epoch) / 2;
    return sync_range(start_epoch, middle, user_id, changed, error_out)
        && sync_range(middle + 1, end_epoch, user_id, changed, error_out);
}

SyncScheduleResult ScheduleService::sync_schedule(std::int64_t start_epoch, std::int64_t end_epoch, SyncMode mode) {
    SyncScheduleResult result;

    if(auto validation_error = validate_window(start_epoch, end_epoch)) {
        result.error = *validation_error;
        return result;
    }

    if(auth_service_.current_session().key.empty()) {
        result.error = make_validation_error("the schedule is locked");
        return result;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    auth_service_.renew();

    const std::string username = auth_service_.current_session().username;
    // Reading the saved copy mustn't need the server.
    const std::optional<std::int64_t> user_id = mode == SyncMode::Saved && cache_user_id_ != 0 && username == cache_username_
        ? std::optional<std::int64_t>(cache_user_id_)
        : current_user_id(result.error);
    if(!user_id) {
        return result;
    }

    if(*user_id != cache_user_id_) {
        entries_.clear();
        synced_blocks_.clear();
        cache_user_id_ = *user_id;
    }
    bool changed = false;
    if(username != cache_username_) {
        cache_username_ = username;
        changed = true;
    }

    const scheduler::auth::AuthSession session = auth_service_.current_session();
    if(session.converting) {
        convert_to_pin(session);
    }

    if(mode == SyncMode::Everything) {
        for(const std::int64_t block : synced_blocks_) {
            // The window's own are checked below.
            const bool in_window = block <= end_epoch && next_block_start(block) > start_epoch;
            if(!in_window && !sync_range(block, next_block_start(block) - 1, *user_id, changed, result.error)) {
                return result;
            }
        }
    }

    bool downloaded = false;
    for(std::int64_t block = block_start(start_epoch); block <= end_epoch; block = next_block_start(block)) {
        const std::int64_t block_end = next_block_start(block) - 1;
        if(synced_blocks_.contains(block)) {
            if(mode != SyncMode::Saved && !sync_range(block, block_end, *user_id, changed, result.error)) {
                return result;
            }
        } else {
            if(!fetch_range(block, block_end, result.error)) {
                return result;
            }
            synced_blocks_.insert(block);
            downloaded = true;
        }
    }

    changed = changed || downloaded;
    if(changed) {
        save_cache_to_disk();
    }

    result.success = true;
    result.up_to_date = !changed;
    result.entries = cached_entries(start_epoch, end_epoch);
    decrypt_entries(result.entries, session.key);
    return result;
}

bool ScheduleService::load_persisted_cache() {
    std::ifstream in(cache_file_path_);
    if(!in.is_open()) {
        return false;
    }

    nlohmann::json body;
    try {
        in >> body;
    } catch(const nlohmann::json::exception&) {
        std::error_code ec;
        std::filesystem::remove(cache_file_path_, ec);
        return false;
    }

    // Anything else, including the older per-window format, is just fetched again.
    std::vector<ScheduleEntry> entries;
    if(!body.is_object()
        || !body.contains("user_id") || !body["user_id"].is_number_integer()
        || !body.contains("blocks") || !body["blocks"].is_array()
        || !body.contains("entries") || !parse_schedule_entries(body["entries"], entries)) {
        return false;
    }

    std::set<std::int64_t> blocks;
    for(const auto& block : body["blocks"]) {
        if(!block.is_number_integer()) {
            return false;
        }
        blocks.insert(block.get<std::int64_t>());
    }

    std::lock_guard<std::mutex> lock(mutex_);
    cache_user_id_ = body["user_id"].get<std::int64_t>();
    cache_username_ = body.contains("username") && body["username"].is_string() ? body["username"].get<std::string>() : "";
    synced_blocks_ = std::move(blocks);
    entries_.clear();
    for(auto& entry : entries) {
        const std::string id = entry.schedule_id;
        entries_.insert_or_assign(id, std::move(entry));
    }
    return true;
}

bool ScheduleService::save_cache_to_disk() const {
    try {
        const std::filesystem::path path(cache_file_path_);
        const std::filesystem::path parent = path.parent_path();
        if(!parent.empty()) {
            std::filesystem::create_directories(parent);
        }

        nlohmann::json entries = nlohmann::json::array();
        for(const auto& [id, entry] : entries_) {
            entries.push_back(entry_to_json(entry));
        }

        const nlohmann::json body = {
            {"user_id", cache_user_id_},
            {"username", cache_username_},
            {"blocks", synced_blocks_},
            {"entries", entries},
        };

        std::ofstream out(cache_file_path_, std::ios::trunc);
        if(!out.is_open()) {
            return false;
        }
        out << body.dump();
        return static_cast<bool>(out);
    } catch(const std::exception&) {
        return false;
    }
}

}
