#include "e2e.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include <monocypher.h>

#ifdef __ANDROID__
#include "android/jni.h"
#endif

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <dpapi.h>
#endif

namespace scheduler::crypto {
namespace {

constexpr std::string_view kPrefix = "enc:v2:";
constexpr std::string_view kOldPrefix = "enc:v1:";
constexpr std::string_view kLoginSalt = "scheduler:e2e:v1:";
constexpr std::string_view kSeedSalt = "scheduler:seed:v1:";
constexpr std::string_view kPinSalt = "scheduler:pin:v1:";
#ifdef __ANDROID__
// Marks what the Keystore sealed. Earlier versions saved a plain copy.
constexpr std::string_view kSealedPrefix = "ks1:";
#endif
constexpr std::size_t kKeyBytes = 32;
constexpr std::size_t kNonceBytes = 24;
constexpr std::size_t kMacBytes = 16;

// Changing any of these changes every derived key.
constexpr std::uint32_t kArgonBlocks = 64 * 1024; // KiB
constexpr std::uint32_t kArgonPasses = 3;

constexpr std::string_view kBase64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

const std::uint8_t* bytes(std::string_view text) {
    return reinterpret_cast<const std::uint8_t*>(text.data());
}

std::uint8_t* bytes(std::string& text) {
    return reinterpret_cast<std::uint8_t*>(text.data());
}

std::string base64_encode(std::string_view in) {
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    std::uint32_t buffer = 0;
    int bits = 0;
    for(const char c : in) {
        buffer = (buffer << 8) | static_cast<std::uint8_t>(c);
        bits += 8;
        while(bits >= 6) {
            bits -= 6;
            out.push_back(kBase64[(buffer >> bits) & 0x3F]);
        }
    }
    if(bits > 0) {
        out.push_back(kBase64[(buffer << (6 - bits)) & 0x3F]);
    }
    while(out.size() % 4 != 0) {
        out.push_back('=');
    }
    return out;
}

std::optional<std::string> base64_decode(std::string_view in) {
    while(!in.empty() && in.back() == '=') {
        in.remove_suffix(1);
    }
    std::string out;
    out.reserve(in.size() * 3 / 4);
    std::uint32_t buffer = 0;
    int bits = 0;
    for(const char c : in) {
        const std::size_t value = kBase64.find(c);
        if(value == std::string_view::npos) {
            return std::nullopt;
        }
        buffer = (buffer << 6) | static_cast<std::uint32_t>(value);
        bits += 6;
        if(bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<char>((buffer >> bits) & 0xFF));
        }
    }
    return out;
}

bool fill_random(std::uint8_t* out, std::size_t size) {
#ifdef _WIN32
    return BCRYPT_SUCCESS(BCryptGenRandom(nullptr, out, static_cast<ULONG>(size), BCRYPT_USE_SYSTEM_PREFERRED_RNG));
#else
    arc4random_buf(out, size);
    return true;
#endif
}

std::array<std::uint8_t, kKeyBytes> argon2id(std::string_view secret, std::string_view salt) {
    const crypto_argon2_config config = {CRYPTO_ARGON2_ID, kArgonBlocks, kArgonPasses, 1};
    const crypto_argon2_inputs inputs = {
        bytes(secret),
        bytes(salt),
        static_cast<std::uint32_t>(secret.size()),
        static_cast<std::uint32_t>(salt.size()),
    };

    // Argon2 needs 1024 bytes per block; uint64_t gives the alignment it wants.
    std::vector<std::uint64_t> work_area(static_cast<std::size_t>(kArgonBlocks) * 128);
    std::array<std::uint8_t, kKeyBytes> hash{};
    crypto_argon2(hash.data(), hash.size(), work_area.data(), config, inputs, crypto_argon2_no_extras);
    return hash;
}

std::string account_salt(std::string_view prefix, std::string_view username) {
    std::string salt(prefix);
    for(const char c : username) {
        salt.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
    }
    return salt;
}

std::string to_hex(std::string_view in) {
    static constexpr char kHexChars[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(in.size() * 2);
    for(const char c : in) {
        const auto byte = static_cast<std::uint8_t>(c);
        hex.push_back(kHexChars[byte >> 4]);
        hex.push_back(kHexChars[byte & 0x0F]);
    }
    return hex;
}

// Encrypts for the current Windows user, or with the Android Keystore; a plain copy elsewhere.
std::optional<std::string> protect(std::string_view data) {
#ifdef _WIN32
    DATA_BLOB in = {static_cast<DWORD>(data.size()), const_cast<BYTE*>(bytes(data))};
    DATA_BLOB out = {};
    if(!CryptProtectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        return std::nullopt;
    }
    std::string sealed(reinterpret_cast<const char*>(out.pbData), out.cbData);
    LocalFree(out.pbData);
    return sealed;
#elif defined(__ANDROID__)
    std::string sealed;
    if(!scheduler::android::secret_box("seal", std::string(data), sealed)) {
        return std::nullopt;
    }
    return std::string(kSealedPrefix) + sealed;
#else
    return std::string(data);
#endif
}

std::optional<std::string> unprotect(std::string data) {
#ifdef _WIN32
    DATA_BLOB in = {static_cast<DWORD>(data.size()), bytes(data)};
    DATA_BLOB out = {};
    if(!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        return std::nullopt;
    }
    std::string opened(reinterpret_cast<const char*>(out.pbData), out.cbData);
    LocalFree(out.pbData);
    return opened;
#elif defined(__ANDROID__)
    if(!data.starts_with(kSealedPrefix)) {
        return data;
    }
    std::string opened;
    if(!scheduler::android::secret_box("open", data.substr(kSealedPrefix.size()), opened)) {
        return std::nullopt;
    }
    return opened;
#else
    return data;
#endif
}

std::string argon2id_string(std::string_view secret, std::string_view salt) {
    std::array<std::uint8_t, kKeyBytes> hash = argon2id(secret, salt);
    std::string out(reinterpret_cast<const char*>(hash.data()), hash.size());
    crypto_wipe(hash.data(), hash.size());
    return out;
}

}

std::string derive_login_secret(std::string_view username, std::string_view password) {
    std::array<std::uint8_t, kKeyBytes> master = argon2id(password, account_salt(kLoginSalt, username));
    constexpr std::string_view kPurpose = "login";
    std::string login(kKeyBytes, '\0');
    crypto_blake2b_keyed(bytes(login), login.size(), master.data(), master.size(), bytes(kPurpose), kPurpose.size());

    const std::string hex = to_hex(login);
    wipe(login);
    crypto_wipe(master.data(), master.size());
    return hex;
}

std::string derive_seed(std::string_view username, std::string_view password) {
    return argon2id_string(password, account_salt(kSeedSalt, username));
}

std::string derive_data_key(std::string_view username, std::string_view seed, std::string_view pin) {
    // The colon keeps "bob1" + "23" apart from "bob" + "123".
    std::string salt = account_salt(kPinSalt, username);
    salt.push_back(':');
    salt.append(pin);
    return argon2id_string(seed, salt);
}

std::optional<std::string> encrypt_field(std::string_view key, std::string_view field, std::string_view plaintext) {
    if(key.size() != kKeyBytes) {
        return std::nullopt;
    }

    // Layout: nonce, MAC, ciphertext.
    std::string sealed(kNonceBytes + kMacBytes + plaintext.size(), '\0');
    std::uint8_t* nonce = bytes(sealed);
    std::uint8_t* mac = nonce + kNonceBytes;
    if(!fill_random(nonce, kNonceBytes)) {
        return std::nullopt;
    }
    crypto_aead_lock(mac + kMacBytes, mac, bytes(key), nonce, bytes(field), field.size(),
        bytes(plaintext), plaintext.size());

    return std::string(kPrefix) + base64_encode(sealed);
}

std::optional<std::string> decrypt_field(std::string_view key, std::string_view field, std::string_view value) {
    if(value.starts_with(kOldPrefix)) {
        return std::nullopt;
    }
    if(!value.starts_with(kPrefix)) {
        return std::string(value);
    }

    const std::optional<std::string> sealed = base64_decode(value.substr(kPrefix.size()));
    if(key.size() != kKeyBytes || !sealed || sealed->size() < kNonceBytes + kMacBytes) {
        return std::nullopt;
    }

    const std::uint8_t* nonce = bytes(std::string_view(*sealed));
    const std::uint8_t* mac = nonce + kNonceBytes;
    std::string plaintext(sealed->size() - kNonceBytes - kMacBytes, '\0');
    if(crypto_aead_unlock(bytes(plaintext), mac, bytes(key), nonce, bytes(field), field.size(),
            mac + kMacBytes, plaintext.size()) != 0) {
        return std::nullopt;
    }
    return plaintext;
}

std::optional<std::string> protect_secret(std::string_view secret) {
    const std::optional<std::string> blob = protect(secret);
    if(!blob) {
        return std::nullopt;
    }
    return base64_encode(*blob);
}

std::optional<std::string> unprotect_secret(std::string_view stored) {
    std::optional<std::string> blob = base64_decode(stored);
    if(!blob) {
        return std::nullopt;
    }
    return unprotect(std::move(*blob));
}

void wipe(std::string& secret) noexcept {
    crypto_wipe(secret.data(), secret.size());
    secret.clear();
}

}
