#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace scheduler::crypto {

/// Incremental SHA-256 hasher. Its add() functions serialize values the same
/// way the schedule server does, so both sides get the same checksum.
class Sha256 {
    public:
        /// Starts an empty hash.
        Sha256() noexcept;

        /// Appends raw bytes to the hash.
        /// @param bytes The bytes to hash, without a length prefix.
        void update(std::string_view bytes) noexcept;

        /// Appends an integer as 8 big-endian bytes.
        /// @param value The integer to hash.
        void add(std::int64_t value) noexcept;

        /// Appends a string as its byte length (see add(std::int64_t)), then its bytes.
        /// @param value The string to hash.
        void add(std::string_view value) noexcept;

        /// Completes the hash and resets the hasher for reuse.
        /// @return The digest as 64 lowercase hex characters.
        std::string finalize_hex();

    private:
        static constexpr std::size_t kBlockSize = 64;

        std::array<std::uint32_t, 8> state_{};
        std::array<std::uint8_t, kBlockSize> buffer_{};
        std::uint64_t total_bytes_ = 0;
        std::size_t buffer_len_ = 0;

        void reset() noexcept;
        void transform(const std::uint8_t* block) noexcept;
};

}
