#pragma once

#include "auth/auth_service.h"
#include "net/https_client.h"

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace scheduler::schedule_handler {

enum class ScheduleErrorKind {
    None,
    Validation,
    Network,
    Http,
    Parse,
};

struct ScheduleError {
    ScheduleErrorKind kind = ScheduleErrorKind::None;
    long http_status = 0;
    std::string server_error;
    std::string message;

    bool is_error() const {
        return kind != ScheduleErrorKind::None;
    }
};

struct ScheduleEntry {
    std::string schedule_id;
    std::string title;
    std::string description;
    std::int64_t start_epoch = 0;
    std::int64_t end_epoch = 0;
    std::string misc_data;
    std::int64_t version = 0;
    /// Set on a returned entry when some of its text could not be decrypted.
    bool unreadable = false;
};

struct CreateScheduleResult {
    bool success = false;
    std::string schedule_id;
    std::int64_t version = 0;
    ScheduleError error;
};

struct UpdateScheduleResult {
    bool success = false;
    std::int64_t version = 0;
    ScheduleError error;
};

struct DeleteScheduleResult {
    bool success = false;
    ScheduleError error;
};

struct GetScheduleResult {
    bool success = false;
    std::vector<ScheduleEntry> entries;
    ScheduleError error;
};

/// How far a sync goes to the server.
enum class SyncMode {
    /// Returns the local copy, downloading only what was never fetched.
    Saved,
    /// Also checks that the copy of the window is current.
    Check,
    /// Also checks everything else in the local copy.
    Everything,
};

struct SyncScheduleResult {
    bool success = false;
    bool up_to_date = false;
    std::vector<ScheduleEntry> entries;
    ScheduleError error;
};

/// How the account's encrypted events open with a PIN's key and with the key
/// made without one. Events that were never encrypted are not counted.
struct KeySurvey {
    int with_pin = 0;
    int without_pin = 0;
    /// Events neither key opens.
    int neither = 0;
};

/// Computes the checksum /schedule/check_schedule expects for a set of entries (see
/// "Computing the hash yourself" in docs/API.md).
/// @param entries The entries of one window, in any order.
/// @param user_id Id of the user who owns them.
/// @return 64 lowercase hex characters.
std::string compute_schedule_sha256(const std::vector<ScheduleEntry>& entries, std::int64_t user_id);

/// Talks to the server's /schedule/create_schedule, /schedule/change_schedule, /schedule/delete_schedule,
/// /schedule/get_schedule and /schedule/check_schedule routes (see docs/API.md). Pulls the bearer token from an AuthService
/// on every call rather than owning any auth state itself, and keeps an
/// on-disk copy of the entries it has seen, which it keeps current with the
/// check-then-fetch sync protocol documented for /schedule/check_schedule.
///
/// Title, description and misc_data are encrypted before they are sent and
/// decrypted on the way out, with the session's key. The cache, in memory and
/// on disk, keeps them as the server has them.
class ScheduleService {
    public:
        /// @param base_url Scheme + host (and optional port) of the schedule API, e.g. "http://127.0.0.1:8080".
        /// @param auth_service Service to read the current bearer token from; must outlive this object.
        /// @param cache_file_path Path to the JSON file used to persist the per-window sync cache.
        ScheduleService(std::string base_url, scheduler::auth::AuthService& auth_service, std::string cache_file_path);

        ScheduleService(const ScheduleService&) = delete;
        ScheduleService& operator=(const ScheduleService&) = delete;

        /// Creates one schedule entry. The server has no idempotency for this
        /// route, so calling it twice with the same arguments creates two entries.
        /// @param title Non-empty entry title.
        /// @param start_epoch Unix seconds the entry starts at.
        /// @param end_epoch Unix seconds the entry ends at; must not be before start_epoch.
        /// @param description Optional free-form description, defaults to "".
        /// @param misc_data Optional free-form data, defaults to "".
        /// @return The created entry's id and version, or an error.
        CreateScheduleResult create_entry(
            const std::string& title,
            std::int64_t start_epoch,
            std::int64_t end_epoch,
            const std::string& description = "",
            const std::string& misc_data = ""
        ) const;

        /// Replaces one entry. Every field is sent, so pass the entry as last read with the edits applied.
        /// @param entry The new contents; `version` is the version they are based on.
        /// @return The entry's new version, or an error (HTTP 409 if it changed since, 404 if it is gone).
        UpdateScheduleResult update_entry(const ScheduleEntry& entry) const;

        /// Permanently deletes one entry.
        /// @param schedule_id Id of the entry.
        /// @param version Version the caller last read.
        /// @return Success, or an error (HTTP 409 if it changed since, 404 if it is gone).
        DeleteScheduleResult delete_entry(const std::string& schedule_id, std::int64_t version) const;

        /// Fetches the logged-in user's entries, optionally limited to a time window.
        /// Requests every page, and fails if any of them does.
        /// @param start_epoch Unix seconds; start of the window, unbounded if absent.
        /// @param end_epoch Unix seconds; end of the window, unbounded if absent. Must not be before start_epoch.
        /// @return The matching entries (unordered guarantee beyond server's creation order), or an error.
        GetScheduleResult get_entries(
            std::optional<std::int64_t> start_epoch = std::nullopt,
            std::optional<std::int64_t> end_epoch = std::nullopt
        ) const;

        /// Brings the local copy up to date around a time window. Works on
        /// calendar half-years (UTC): one never fetched before is downloaded
        /// whole. Otherwise the hash of the local entries goes to
        /// /schedule/check_schedule, and a range that doesn't match is halved and checked
        /// again until it is at most a week long, which is then downloaded.
        /// Concurrent calls run one at a time. While the session is `converting`,
        /// events saved without a PIN are first encrypted with its key.
        /// @param start_epoch Unix seconds; start of the window.
        /// @param end_epoch Unix seconds; end of the window. Must not be before start_epoch.
        /// A local entry is only replaced by a higher version of it.
        /// @param mode With SyncMode::Saved, nothing fetched before is checked.
        /// @return The entries overlapping the window, or an error.
        SyncScheduleResult sync_schedule(std::int64_t start_epoch, std::int64_t end_epoch, SyncMode mode = SyncMode::Check);

        /// Downloads every event and tries both keys on it.
        /// @param pin_key Key made with a PIN.
        /// @param open_key Key made without one.
        /// @return Nothing if the events could not be fetched.
        std::optional<KeySurvey> survey_keys(const std::string& pin_key, const std::string& open_key) const;

        /// @param listener Given the username, on a background thread, once
        ///        nothing is left to encrypt with a new PIN.
        void on_converted(std::function<void(const std::string&)> listener);

        /// Loads the on-disk sync cache into memory, replacing whatever is
        /// currently cached.
        /// @return True if the file existed and its top level parsed as a valid cache.
        bool load_persisted_cache();

    private:
        std::string base_url_;
        scheduler::auth::AuthService& auth_service_;
        std::string cache_file_path_;
        scheduler::net::HttpsClient http_;

        /// Guards everything below and keeps syncs from interleaving.
        std::mutex mutex_;
        /// Local copy of the schedule, by schedule_id.
        std::map<std::string, ScheduleEntry> entries_;
        /// Start of each half-year that has been downloaded.
        std::set<std::int64_t> synced_blocks_;
        /// User that entries_ belongs to.
        std::int64_t cache_user_id_ = 0;
        /// Name of that user, so that the local copy can be read offline.
        std::string cache_username_;
        /// Token that user_id_ was looked up with.
        std::string user_id_token_;
        std::int64_t user_id_ = 0;
        std::function<void(const std::string&)> converted_listener_;

        /// Encrypts with the session's key the events that only open without a PIN.
        /// Does not go through check_key(), which they would fail.
        void convert_to_pin(const scheduler::auth::AuthSession& session);
        std::string build_url(const std::string& path) const;
        bool save_cache_to_disk() const;
        /// Cached entries overlapping the window, by the server's rule.
        std::vector<ScheduleEntry> cached_entries(std::int64_t start_epoch, std::int64_t end_epoch) const;
        /// get_entries() without the decryption.
        GetScheduleResult fetch_entries(
            const scheduler::auth::AuthSession& session,
            std::optional<std::int64_t> start_epoch,
            std::optional<std::int64_t> end_epoch) const;
        /// Refuses a save while any of the account's events can't be decrypted,
        /// so that events never end up under two different PINs.
        std::optional<ScheduleError> check_key(const scheduler::auth::AuthSession& session) const;
        /// Downloads a window and makes the local copy of it match.
        bool fetch_range(std::int64_t start_epoch, std::int64_t end_epoch, ScheduleError& error_out);
        /// Checks a window and narrows down on the parts that differ.
        /// @param changed Set to true if anything had to be downloaded.
        bool sync_range(std::int64_t start_epoch, std::int64_t end_epoch, std::int64_t user_id, bool& changed,
            ScheduleError& error_out);
        /// The signed-in user's id, asked from /health once per token.
        /// @param error_out Set when there is no id to return.
        std::optional<std::int64_t> current_user_id(ScheduleError& error_out);
};

}
