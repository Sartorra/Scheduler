#pragma once

#include "net/https_client.h"

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>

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

        bool is_authenticated() const;
        AuthSession current_session() const;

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

        mutable std::mutex mutex_;
        AuthSession session_;

        std::string build_url(const std::string& path) const;
        bool save_session_to_disk(const AuthSession& session) const;
        void clear_session_file() const;
        /// Forgets the session and wipes its key. The caller holds mutex_.
        void reset_session_locked();
};

}
