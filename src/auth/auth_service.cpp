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

// A token is replaced when it has this long left.
constexpr std::int64_t kRenewSeconds = 24 * 60 * 60;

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

    const std::string login_secret = scheduler::crypto::derive_login_secret(username, password);
    const nlohmann::json request_body = {
        {"username", username},
        {"password", login_secret},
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
            clear_expired_locked();
            session_ = session;
            login_secret_ = remember_me ? login_secret : std::string();
            previous_token_.clear();
        }

        if(remember_me) {
            save_session_to_disk(session, login_secret);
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
            // An expired token with a saved login is renew()'s to replace.
            const bool renewable = !login_secret_.empty() && session_.expires_at <= now_unix_seconds();
            // One that logout_all() ended didn't expire; logout() is on its way.
            had_session = session_.authenticated && session_.token == token && token != ended_token_ && !renewable;
            if(had_session) {
                expire_locked();
            }
        }
        if(had_session) {
            notify_expired();
        }
    }

    return result;
}

void AuthService::logout() {
    net::HttpsOptions options;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if(session_.token != ended_token_) {
            options.bearer_token = session_.token;
        }
        reset_session_locked();
        clear_expired_locked();
    }
    clear_session_file();

    if(!options.bearer_token.empty()) {
        std::thread([url = build_url("/account/logout"), options] {
            net::HttpsClient().post_json(url, "{}", options);
        }).detach();
    }
}

SessionsResult AuthService::post_as_user(const std::string& path, const std::string& request_body, std::string& body) {
    SessionsResult result;
    net::HttpsOptions options;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        options.bearer_token = session_.token;
    }
    result.token = options.bearer_token;

    const net::HttpsResponse response = http_.post_json(build_url(path), request_body, options);
    if(!response.error.empty()) {
        result.error = make_network_error(response.error);
        return result;
    }
    if(response.status_code == 200) {
        result.success = true;
        body = response.body;
        return result;
    }

    nlohmann::json error_body;
    const bool parsed = try_parse_json(response.body, error_body);
    result.error = make_http_error(response.status_code, parsed ? &error_body : nullptr);
    note_response(response.status_code);
    return result;
}

SessionsResult AuthService::get_sessions() {
    std::string text;
    renew();
    SessionsResult result = post_as_user("/account/get_sessions", "{}", text);
    if(!result.success) {
        return result;
    }

    try {
        const nlohmann::json body = nlohmann::json::parse(text);
        for(const auto& item : body.at("sessions")) {
            SessionInfo session;
            session.id = item.at("session_id").get<std::int64_t>();
            session.created_at = item.at("created_at").get<std::int64_t>();
            session.expires_at = item.at("expires_at").get<std::int64_t>();
            session.is_current = item.at("is_current").get<bool>();
            session.user_agent = item.value("user_agent", "");
            result.sessions.push_back(std::move(session));
        }
    } catch(const nlohmann::json::exception&) {
        result.success = false;
        result.sessions.clear();
        result.error = make_parse_error();
    }
    return result;
}

SessionsResult AuthService::revoke_session(std::int64_t session_id) {
    const nlohmann::json request_body = {{"session_id", session_id}};
    std::string text;
    renew();
    SessionsResult result = post_as_user("/account/revoke_session", request_body.dump(), text);
    // Told apart from a server without the route by its message.
    if(result.error.http_status == 404 && result.error.server_error == "Session not found") {
        result.success = true;
        result.error = {};
    }
    return result;
}

SessionsResult AuthService::logout_all() {
    // Only an expired token is replaced first: one about to expire still works,
    // and a new one would just be ended with the rest.
    if(current_session().expires_at <= now_unix_seconds()) {
        renew();
    }

    std::string text;
    SessionsResult result = post_as_user("/account/logout_all", "{}", text);
    if(result.success) {
        std::lock_guard<std::mutex> lock(mutex_);
        ended_token_ = result.token;
    }
    return result;
}

void AuthService::reset_session_locked() {
    scheduler::crypto::wipe(session_.key);
    scheduler::crypto::wipe(session_.seed);
    scheduler::crypto::wipe(login_secret_);
    previous_token_.clear();
    session_ = AuthSession{};
}

void AuthService::note_response(long status) {
    // check_session() leaves a token that the saved login can still replace.
    if(status == 401) {
        check_session();
    }
}

void AuthService::on_expired(std::function<void()> listener) {
    std::lock_guard<std::mutex> lock(mutex_);
    expired_listener_ = std::move(listener);
}

bool AuthService::take_expired() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::error_code ec;
    const bool expired = expired_ || std::filesystem::exists(token_file_path_ + ".expired", ec);
    clear_expired_locked();
    return expired;
}

void AuthService::expire_locked() {
    reset_session_locked();
    clear_session_file();
    mark_expired_locked();
}

void AuthService::mark_expired_locked() {
    expired_ = true;
    std::ofstream(token_file_path_ + ".expired");
}

void AuthService::clear_expired_locked() {
    expired_ = false;
    std::error_code ec;
    std::filesystem::remove(token_file_path_ + ".expired", ec);
}

void AuthService::notify_expired() {
    std::function<void()> listener;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        listener = expired_listener_;
    }
    if(listener) {
        listener();
    }
}

bool AuthService::is_authenticated() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return session_.authenticated && (session_.expires_at > now_unix_seconds() || !login_secret_.empty());
}

AuthSession AuthService::current_session() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return session_;
}

bool AuthService::matches_locked(const std::string& token) const {
    return session_.authenticated && !token.empty() && (token == session_.token || token == previous_token_);
}

bool AuthService::same_session(const std::string& token) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return matches_locked(token);
}

void AuthService::renew() {
    std::lock_guard<std::mutex> renewing(renew_mutex_);

    AuthSession session;
    std::string login_secret;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        session = session_;
        login_secret = login_secret_;
    }
    const std::int64_t now = now_unix_seconds();
    if(!session.authenticated || login_secret.empty() || session.expires_at - now > kRenewSeconds) {
        return;
    }

    // Before it expires, a token the server no longer takes was ended on purpose.
    bool revoked = false;
    if(session.expires_at > now) {
        net::HttpsOptions options;
        options.bearer_token = session.token;
        const net::HttpsResponse health = http_.get(build_url("/health"), options);
        nlohmann::json body;
        if(!health.error.empty() || health.status_code != 200 || !try_parse_json(health.body, body)
            || !body.contains("authenticated") || !body["authenticated"].is_boolean()) {
            return;
        }
        revoked = !body["authenticated"].get<bool>();
    }

    std::string token;
    std::int64_t expires_at = 0;
    bool rejected = revoked;
    if(!revoked) {
        const nlohmann::json request_body = {{"username", session.username}, {"password", login_secret}};
        const net::HttpsResponse response = http_.post_json(build_url("/account/login"), request_body.dump(), {});
        nlohmann::json body;
        rejected = response.error.empty() && response.status_code == 401;
        if(!rejected) {
            if(!response.error.empty() || response.status_code != 200 || !try_parse_json(response.body, body)
                || !body.contains("token") || !body["token"].is_string()
                || !body.contains("expires_at") || !body["expires_at"].is_number_integer()) {
                // Tried again next time.
                return;
            }
            token = body["token"].get<std::string>();
            expires_at = body["expires_at"].get<std::int64_t>();
        }
    }

    std::unique_lock<std::mutex> lock(mutex_);
    // Signed out, or signed in again, meanwhile.
    if(session_.token != session.token) {
        return;
    }
    if(rejected) {
        expire_locked();
        lock.unlock();
        notify_expired();
        return;
    }
    previous_token_ = session_.token;
    session_.token = token;
    session_.expires_at = expires_at;
    save_session_to_disk(session_, login_secret_);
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

    std::string login_secret;
    if(body.contains("login_secret") && body["login_secret"].is_string()) {
        login_secret = scheduler::crypto::unprotect_secret(body["login_secret"].get<std::string>()).value_or("");
    }

    if(session.expires_at <= now_unix_seconds() && login_secret.empty()) {
        clear_session_file();
        std::lock_guard<std::mutex> lock(mutex_);
        mark_expired_locked();
        return false;
    }

    session.authenticated = true;
    session.persisted = true;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        session_ = session;
        login_secret_ = login_secret;
    }

    // An earlier version kept the key in this file.
    if(body.contains("key")) {
        save_session_to_disk(session, login_secret);
    }

    return true;
}

bool AuthService::set_seed(const std::string& token, const std::string& seed) {
    std::lock_guard<std::mutex> lock(mutex_);
    if(!matches_locked(token)) {
        return false;
    }
    session_.seed = seed;
    return true;
}

bool AuthService::set_key(const std::string& token, const std::string& key, bool no_pin, bool converting) {
    std::lock_guard<std::mutex> lock(mutex_);
    if(!matches_locked(token)) {
        return false;
    }
    session_.key = key;
    session_.no_pin = no_pin;
    session_.converting = converting;
    return true;
}

void AuthService::finish_converting(const std::string& token) {
    std::lock_guard<std::mutex> lock(mutex_);
    if(matches_locked(token)) {
        session_.converting = false;
    }
}

bool AuthService::save_session_to_disk(const AuthSession& session, const std::string& login_secret) const {
    try {
        const std::filesystem::path path(token_file_path_);
        const std::filesystem::path parent = path.parent_path();
        if(!parent.empty()) {
            std::filesystem::create_directories(parent);
        }

        nlohmann::json body = {
            {"username", session.username},
            {"token", session.token},
            {"expires_at", session.expires_at},
        };
        if(!login_secret.empty()) {
            // Left out if it can't be encrypted: it works like the password.
            if(const auto sealed = scheduler::crypto::protect_secret(login_secret)) {
                body["login_secret"] = *sealed;
            }
        }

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
