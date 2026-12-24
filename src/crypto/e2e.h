#pragma once

#include <optional>
#include <string>
#include <string_view>

/// End-to-end encryption of schedule text: the server only ever sees a login
/// secret and ciphertext, never the password or the key.
namespace scheduler::crypto {

/// Derives what is sent to the server in place of the password, with Argon2id.
/// Deliberately slow, so keep it off the UI thread.
/// @param username Account name; ASCII letter case is ignored, as the server does.
/// @param password The password as typed.
/// @return 64 hex characters.
std::string derive_login_secret(std::string_view username, std::string_view password);

/// Derives what a device may keep in place of the password. It is not enough to
/// decrypt anything without the PIN. As slow as derive_login_secret().
/// @return 32 raw bytes. Never send them anywhere.
std::string derive_seed(std::string_view username, std::string_view password);

/// Derives the encryption key, with the username and PIN as the salt. As slow
/// as derive_login_secret(). An empty PIN gives the key of an account without
/// one, which only the password protects.
/// @param seed From derive_seed().
/// @return The raw 32-byte key. Never send it anywhere.
std::string derive_data_key(std::string_view username, std::string_view seed, std::string_view pin);

/// Encrypts one text field.
/// @param key 32-byte key from derive_data_key().
/// @param field Name of the field; the value only decrypts under the same name.
/// @param plaintext The text to hide.
/// @return "enc:v2:" + base64, or nothing if the key is unusable or no random bytes are available.
std::optional<std::string> encrypt_field(std::string_view key, std::string_view field, std::string_view plaintext);

/// Reverses encrypt_field(). A value without an "enc:" prefix was stored before
/// encryption existed and is returned unchanged. "enc:v1:" values, whose key
/// came from the password, can no longer be read.
/// @return The text, or nothing if the value is damaged or the key is wrong.
std::optional<std::string> decrypt_field(std::string_view key, std::string_view field, std::string_view value);

/// Wraps a secret for storage on disk. On Windows it is encrypted with DPAPI for
/// the current user; elsewhere it relies on the app's private storage.
/// @return Base64 text, or nothing on failure.
std::optional<std::string> protect_secret(std::string_view secret);

/// Reverses protect_secret().
std::optional<std::string> unprotect_secret(std::string_view stored);

/// Overwrites a secret with zeros, then empties it.
void wipe(std::string& secret) noexcept;

}
