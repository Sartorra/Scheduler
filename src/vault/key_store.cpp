#include "key_store.h"

#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

#include "crypto/e2e.h"
#include "json/json.hpp"

namespace scheduler::vault {
namespace {

std::string lower_ascii(std::string text) {
    for(char& c : text) {
        if(c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

}

KeyStore::KeyStore(std::string file_path) : file_path_(std::move(file_path)) {
}

bool KeyStore::save(const std::string& username, const SavedKeys& keys) const {
    const std::optional<std::string> seed = scheduler::crypto::protect_secret(keys.seed);
    if(!seed) {
        return false;
    }
    nlohmann::json body = {
        {"username", lower_ascii(username)},
        {"seed", *seed},
        {"no_pin", keys.no_pin},
        {"converting", keys.converting},
    };
    if(!keys.key.empty()) {
        const std::optional<std::string> key = scheduler::crypto::protect_secret(keys.key);
        if(!key) {
            return false;
        }
        body["key"] = *key;
    }

    std::ofstream out(file_path_, std::ios::trunc);
    if(!out.is_open()) {
        return false;
    }
    out << body.dump();
    out.close();
    return !out.fail();
}

std::optional<SavedKeys> KeyStore::load(const std::string& username) const {
    std::ifstream in(file_path_);
    if(!in.is_open()) {
        return std::nullopt;
    }
    try {
        const nlohmann::json body = nlohmann::json::parse(in);
        if(body.at("username").get<std::string>() != lower_ascii(username)) {
            return std::nullopt;
        }
        std::optional<std::string> seed = scheduler::crypto::unprotect_secret(body.at("seed").get<std::string>());
        if(!seed) {
            return std::nullopt;
        }
        SavedKeys keys;
        keys.seed = std::move(*seed);
        keys.no_pin = body.value("no_pin", false);
        keys.converting = body.value("converting", false);
        if(body.contains("key")) {
            std::optional<std::string> key = scheduler::crypto::unprotect_secret(body["key"].get<std::string>());
            if(!key) {
                return std::nullopt;
            }
            keys.key = std::move(*key);
        }
        return keys;
    } catch(const nlohmann::json::exception&) {
        return std::nullopt;
    }
}

void KeyStore::finish_converting(const std::string& username) const {
    auto keys = load(username);
    if(keys && keys->converting) {
        keys->converting = false;
        save(username, *keys);
    }
}

void KeyStore::forget() const {
    std::error_code ec;
    std::filesystem::remove(file_path_, ec);
}

}
