#pragma once

#include "net/https_client.h"

#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace scheduler::auth {

enum class AuthErrorKind {
    None,
    Validation,
    Network,
    Http,
    Parse,
};

struct AuthError {
    AuthErrorKind kind = AuthErrorKind::None;
    long http_status = 0;
    std::string server_error;
    std::string message;

    bool is_error() const {
        return kind != AuthErrorKind::None;
    }
};

struct RegisterResult {
    bool success = false;
    std::int64_t user_id = 0;
    std::string username;
    AuthError error;
};

struct LoginResult {
    bool success = false;
    std::string token;
    std::int64_t expires_at = 0;
    AuthError error;
};

struct HealthResult {
    bool success = false;
    bool authenticated = false;
    std::optional<std::int64_t> user_id;
    AuthError error;
};

/// One of the account's sessions, as the server lists it.
struct SessionInfo {
    std::int64_t id = 0;
    std::int64_t created_at = 0;
    std::int64_t expires_at = 0;
    /// True for the session the list was asked with.
    bool is_current = false;
    /// Chosen by the client that signed in; empty if it sent none.
    std::string user_agent;
};

/// Outcome of a request about the account's sessions.
struct SessionsResult {
    bool success = false;
    /// Token the request was made with, for same_session().
    std::string token;
    /// Newest first; only filled by get_sessions().
    std::vector<SessionInfo> sessions;
    AuthError error;
};

struct AuthSession {
    bool authenticated = false;
    std::string username;
    std::string token;
    std::int64_t expires_at = 0;
    /// Raw key that encrypts schedule text; see crypto/e2e.h. Empty while locked.
    std::string key;
    /// Derived from the password; with the PIN it makes the key.
    std::string seed;
    /// True if `key` was made without a PIN.
    bool no_pin = false;
    /// True while events saved without a PIN still have to be encrypted with `key`.
    bool converting = false;
    /// True if the session is saved to disk ("Keep me signed in").
    bool persisted = false;
};

class AuthService {
    public:
        AuthService(std::string base_url, std::string token_file_path);

        AuthService(const AuthService&) = delete;
        AuthService& operator=(const AuthService&) = delete;

        RegisterResult register_account(const std::string& username, const std::string& password) const;
        LoginResult login(const std::string& username, const std::string& password, bool remember_me);
        HealthResult check_session();
        /// Forgets the session on this device at once, and asks the server to end it
        /// in the background. If that request fails, the token lasts until it expires.
        void logout();

        /// Call with the status of any request made with the token. A 401 is
        /// checked with the server, and ends the session if the token no longer
        /// works and can't be replaced. Blocks; safe from any thread.
        void note_response(long status);

        /// Sets what to call when a session ends without logout() being called:
        /// it expired, or was ended elsewhere. It may be called on any thread.
        void on_expired(std::function<void()> listener);

        /// @return Whether that has happened since the last call, login() or
        ///         logout(), in this run or an earlier one. Clears it.
        bool take_expired();

        /// Lists the account's unexpired sessions. Blocks, like the two below.
        SessionsResult get_sessions();
        /// Ends one of the account's sessions. One that is already gone counts as success.
        /// @param session_id SessionInfo::id of the session.
        SessionsResult revoke_session(std::int64_t session_id);
        /// Ends every session of the account, this one included. The session on
        /// this device is left for logout() to forget, which then sends nothing.
        SessionsResult logout_all();

        /// @return Whether someone is signed in: with a token that hasn't expired,
        ///         or with a saved login that can get a new one.
        bool is_authenticated() const;
        AuthSession current_session() const;

        /// @return Whether `token` is of the current sign-in: its token now, or the
        ///         one renew() replaced.
        bool same_session(const std::string& token) const;

        /// Signs in again with the saved login if the token has expired or soon will.
        /// Does nothing for a sign-in that isn't kept. A token that the server ended
        /// before it expired ends the session instead, as does a rejected login.
        /// Blocks; safe from any thread.
        void renew();

        bool load_persisted_session();

        /// Restores the seed of a session loaded from disk.
        /// @return False if that is no longer the current session.
        bool set_seed(const std::string& token, const std::string& seed);

        /// Unlocks the session with its encryption key, which is only kept in memory.
        /// @param token Token of the session the key was made for.
        /// @param no_pin See AuthSession::no_pin.
        /// @param converting See AuthSession::converting.
        /// @return False if that is no longer the current session.
        bool set_key(const std::string& token, const std::string& key, bool no_pin = false, bool converting = false);

        /// Records that nothing is left to encrypt with the PIN.
        /// @param token Token of the session that did it.
        void finish_converting(const std::string& token);

    private:
        std::string base_url_;
        std::string token_file_path_;
        scheduler::net::HttpsClient http_;

        /// Keeps renewals apart.
        std::mutex renew_mutex_;
        /// Guards everything below.
        mutable std::mutex mutex_;
        AuthSession session_;
        /// What signs in again, kept with "Keep me signed in". Empty otherwise.
        std::string login_secret_;
        /// The token the last renewal replaced.
        std::string previous_token_;
        /// The token logout_all() has already ended on the server.
        std::string ended_token_;
        std::function<void()> expired_listener_;
        /// Also kept as a file, so that it is still told after a restart.
        bool expired_ = false;

        std::string build_url(const std::string& path) const;
        /// Posts to a route that needs the token. `body` gets the reply on success.
        SessionsResult post_as_user(const std::string& path, const std::string& request_body, std::string& body);
        bool save_session_to_disk(const AuthSession& session, const std::string& login_secret) const;
        bool matches_locked(const std::string& token) const;
        void clear_session_file() const;
        /// Forgets the session and wipes its key. The caller holds mutex_.
        void reset_session_locked();
        /// Ends a session that no longer works. The caller holds mutex_, and calls
        /// notify_expired() after releasing it.
        void expire_locked();
        void mark_expired_locked();
        void clear_expired_locked();
        void notify_expired();
};

}
