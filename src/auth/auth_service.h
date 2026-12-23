#pragma once

#include "net/https_client.h"

#include <cstddef>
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
};

class AuthService {
    public:
        AuthService(std::string base_url, std::string token_file_path);

        AuthService(const AuthService&) = delete;
        AuthService& operator=(const AuthService&) = delete;

        RegisterResult register_account(const std::string& username, const std::string& password) const;
        LoginResult login(const std::string& username, const std::string& password, bool remember_me);
        HealthResult check_session();
        void logout();

        bool is_authenticated() const;
        AuthSession current_session() const;

        bool load_persisted_session();

        static constexpr std::size_t kMaxPasswordBytes = 72;
        static bool password_exceeds_limit(const std::string& password);

    private:
        std::string base_url_;
        std::string token_file_path_;
        scheduler::net::HttpsClient http_;

        mutable std::mutex mutex_;
        AuthSession session_;

        std::string build_url(const std::string& path) const;
        bool save_session_to_disk(const AuthSession& session) const;
        void clear_session_file() const;
};

}
