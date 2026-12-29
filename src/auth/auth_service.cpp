#include "auth_service.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <thread>
#include <utility>

#include "crypto/e2e.h"
#include "json/json.hpp"

namespace scheduler::auth {
namespace {

std::int64_t now_unix_seconds() {
    const auto now = std::chrono::system_clock::now();
    return static_cast<std::int64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count());
}

std::string strip_trailing_slash(std::string url) {
    while(!url.empty() && url.back() == '/') {
        url.pop_back();
    }
    return url;
}

AuthError make_validation_error(std::string message) {
    AuthError error;
    error.kind = AuthErrorKind::Validation;
    error.message = std::move(message);
    return error;
}

AuthError make_network_error(const std::string& detail) {
    AuthError error;
    error.kind = AuthErrorKind::Network;
    error.message = "network error: " + detail;
    return error;
}

AuthError make_parse_error() {
    AuthError error;
    error.kind = AuthErrorKind::Parse;
    error.message = "invalid response from server";
    return error;
}

AuthError make_http_error(long status, const nlohmann::json* body) {
    AuthError error;
    error.kind = AuthErrorKind::Http;
    error.http_status = status;

    if(body && body->contains("error") && (*body)["error"].is_string()) {
        error.server_error = (*body)["error"].get<std::string>();
    }

    error.message = error.server_error.empty()
        ? ("request failed with status " + std::to_string(status))
        : error.server_error;

    return error;
}

std::optional<AuthError> validate_credentials(const std::string& username, const std::string& password) {
    if(username.empty() || password.empty()) {
        return make_validation_error("username and password must not be empty");
    }

    return std::nullopt;
}

bool try_parse_json(const std::string& body, nlohmann::json& out) {
    try {
        out = nlohmann::json::parse(body);
        return true;
    } catch(const nlohmann::json::exception&) {
        return false;
    }
}

}

AuthService::AuthService(std::string base_url, std::string token_file_path)
    : base_url_(strip_trailing_slash(std::move(base_url))),
      token_file_path_(std::move(token_file_path)) {
}

std::string AuthService::build_url(const std::string& path) const {
    return base_url_ + path;
}

RegisterResult AuthService::register_account(const std::string& username, const std::string& password) const {
    RegisterResult result;

    if(auto validation_error = validate_credentials(username, password)) {
        result.error = *validation_error;
        return result;
    }

    // The server only ever gets the derived login secret.
    const nlohmann::json request_body = {
        {"username", username},
        {"password", scheduler::crypto::derive_login_secret(username, password)},
    };

    const net::HttpsResponse response = http_.post_json(build_url("/account/register"), request_body.dump(), {});

    if(!response.error.empty()) {
        result.error = make_network_error(response.error);
        return result;
    }

    nlohmann::json body;
    const bool parsed = try_parse_json(response.body, body);

    if(response.status_code == 201) {
        if(!parsed || !body.contains("id") || !body.contains("username") || !body["username"].is_string()) {
            result.error = make_parse_error();
            return result;
        }

        try {
            result.user_id = body["id"].get<std::int64_t>();
            result.username = body["username"].get<std::string>();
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

LoginResult AuthService::login(const std::string& username, const std::string& password, bool remember_me) {
    LoginResult result;
    if(auto validation_error = validate_credentials(username, password)) {
        result.error = *validation_error;
        return result;
    }

    const nlohmann::json request_body = {
        {"username", username},
        {"password", scheduler::crypto::derive_login_secret(username, password)},
    };

    const net::HttpsResponse response = http_.post_json(build_url("/account/login"), request_body.dump(), {});

    if(!response.error.empty()) {
        result.error = make_network_error(response.error);
        return result;
    }
    nlohmann::json body;
    const bool parsed = try_parse_json(response.body, body);
    if(response.status_code == 200) {
        if(!parsed || !body.contains("token") || !body["token"].is_string() || !body.contains("expires_at")) {
            result.error = make_parse_error();
            return result;
        }

        try {
            result.token = body["token"].get<std::string>();
            result.expires_at = body["expires_at"].get<std::int64_t>();
        } catch(const nlohmann::json::exception&) {
            result.error = make_parse_error();
            return result;
        }

        AuthSession session;
        session.authenticated = true;
        session.username = username;
        session.token = result.token;
        session.expires_at = result.expires_at;
        session.seed = scheduler::crypto::derive_seed(username, password);
        session.persisted = remember_me;

        {
            std::lock_guard<std::mutex> lock(mutex_);
            session_ = session;
        }

        if(remember_me) {
            save_session_to_disk(session);
        } else {
            clear_session_file();
        }

        result.success = true;
        return result;
    }

    if(response.status_code == 401) {
        AuthError error;
        error.kind = AuthErrorKind::Http;
        error.http_status = response.status_code;
        if(parsed && body.contains("error") && body["error"].is_string()) {
            error.server_error = body["error"].get<std::string>();
        }
        error.message = "Invalid username or password.";
        result.error = error;
        return result;
    }

    result.error = make_http_error(response.status_code, parsed ? &body : nullptr);
    return result;
}

HealthResult AuthService::check_session() {
    HealthResult result;

    std::string token;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        token = session_.token;
    }

    net::HttpsOptions options;
    options.bearer_token = token;

    const net::HttpsResponse response = http_.get(build_url("/health"), options);

    if(!response.error.empty()) {
        result.error = make_network_error(response.error);
        return result;
    }

    if(response.status_code != 200) {
        result.error = make_http_error(response.status_code, nullptr);
        return result;
    }

    nlohmann::json body;
    if(!try_parse_json(response.body, body) || !body.contains("authenticated") || !body["authenticated"].is_boolean()) {
        result.error = make_parse_error();
        return result;
    }

    result.success = true;
    result.authenticated = body["authenticated"].get<bool>();

    if(result.authenticated && body.contains("user_id")) {
        try {
            result.user_id = body["user_id"].get<std::int64_t>();
        } catch(const nlohmann::json::exception&) {
            // Leave user_id unset; the authenticated flag is still trustworthy.
        }
    }

    if(!result.authenticated) {
        bool had_session = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            had_session = session_.authenticated;
            reset_session_locked();
        }
        if(had_session) {
            clear_session_file();
        }
    }

    return result;
}

void AuthService::logout() {
    net::HttpsOptions options;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        options.bearer_token = session_.token;
        reset_session_locked();
    }
    clear_session_file();

    if(!options.bearer_token.empty()) {
        std::thread([url = build_url("/account/logout"), options] {
            net::HttpsClient().post_json(url, "{}", options);
        }).detach();
    }
}

void AuthService::reset_session_locked() {
    scheduler::crypto::wipe(session_.key);
    scheduler::crypto::wipe(session_.seed);
    session_ = AuthSession{};
}

bool AuthService::is_authenticated() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return session_.authenticated && session_.expires_at > now_unix_seconds();
}

AuthSession AuthService::current_session() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return session_;
}

bool AuthService::load_persisted_session() {
    std::ifstream in(token_file_path_);
    if(!in.is_open()) {
        return false;
    }

    nlohmann::json body;
    try {
        in >> body;
    } catch(const nlohmann::json::exception&) {
        clear_session_file();
        return false;
    }

    if(!body.contains("username") || !body["username"].is_string()
        || !body.contains("token") || !body["token"].is_string()
        || !body.contains("expires_at")) {
        clear_session_file();
        return false;
    }

    AuthSession session;
    try {
        session.username = body["username"].get<std::string>();
        session.token = body["token"].get<std::string>();
        session.expires_at = body["expires_at"].get<std::int64_t>();
    } catch(const nlohmann::json::exception&) {
        clear_session_file();
        return false;
    }

    if(session.expires_at <= now_unix_seconds()) {
        clear_session_file();
        return false;
    }

    session.authenticated = true;
    session.persisted = true;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        session_ = session;
    }

    // An earlier version kept the key in this file.
    if(body.contains("key")) {
        save_session_to_disk(session);
    }

    return true;
}

bool AuthService::set_seed(const std::string& token, const std::string& seed) {
    std::lock_guard<std::mutex> lock(mutex_);
    if(!session_.authenticated || session_.token != token) {
        return false;
    }
    session_.seed = seed;
    return true;
}

bool AuthService::set_key(const std::string& token, const std::string& key, bool no_pin, bool converting) {
    std::lock_guard<std::mutex> lock(mutex_);
    if(!session_.authenticated || session_.token != token) {
        return false;
    }
    session_.key = key;
    session_.no_pin = no_pin;
    session_.converting = converting;
    return true;
}

void AuthService::finish_converting(const std::string& token) {
    std::lock_guard<std::mutex> lock(mutex_);
    if(session_.token == token) {
        session_.converting = false;
    }
}

bool AuthService::save_session_to_disk(const AuthSession& session) const {
    try {
        const std::filesystem::path path(token_file_path_);
        const std::filesystem::path parent = path.parent_path();
        if(!parent.empty()) {
            std::filesystem::create_directories(parent);
        }

        const nlohmann::json body = {
            {"username", session.username},
            {"token", session.token},
            {"expires_at", session.expires_at},
        };

        std::ofstream out(token_file_path_, std::ios::trunc);
        if(!out.is_open()) {
            return false;
        }
        out << body.dump();
        return static_cast<bool>(out);
    } catch(const std::exception&) {
        return false;
    }
}

void AuthService::clear_session_file() const {
    std::error_code ec;
    std::filesystem::remove(token_file_path_, ec);
}

}
