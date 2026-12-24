#pragma once

#include <optional>
#include <string>

namespace scheduler::vault {

/// What a device keeps so that a signed-in user needn't retype their password.
struct SavedKeys {
    /// Derived from the password; needs the PIN to become the key.
    std::string seed;
    /// The encryption key, or empty if the PIN is to be asked at each start.
    std::string key;
    /// See auth::AuthSession::no_pin.
    bool no_pin = false;
    /// See auth::AuthSession::converting.
    bool converting = false;
};

/// Keeps one account's SavedKeys in a file, encrypted with DPAPI on Windows.
/// The PIN is never stored.
class KeyStore {
    public:
        /// @param file_path Path of the file.
        explicit KeyStore(std::string file_path);

        /// Replaces whatever is saved.
        /// @param username Account name; ASCII letter case is ignored.
        /// @return False if it could not be written.
        bool save(const std::string& username, const SavedKeys& keys) const;

        /// @return What is saved for this account, if anything usable.
        std::optional<SavedKeys> load(const std::string& username) const;

        /// Clears `converting` in what is saved for this account.
        void finish_converting(const std::string& username) const;

        /// Deletes what is saved.
        void forget() const;

    private:
        std::string file_path_;
};

}
