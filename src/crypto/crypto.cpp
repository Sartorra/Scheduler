#include "crypto.h"

#include <algorithm>
#include <bit>
#include <cstring>

namespace scheduler::crypto {
namespace {

constexpr std::array<std::uint32_t, 64> kRoundConstants = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
};

}

Sha256::Sha256() noexcept {
    reset();
}

void Sha256::reset() noexcept {
    state_ = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u,
    };
    total_bytes_ = 0;
    buffer_len_ = 0;
}

void Sha256::update(std::string_view bytes) noexcept {
    total_bytes_ += bytes.size();

    while(!bytes.empty()) {
        const std::size_t count = std::min(bytes.size(), kBlockSize - buffer_len_);
        std::memcpy(buffer_.data() + buffer_len_, bytes.data(), count);
        buffer_len_ += count;
        bytes.remove_prefix(count);

        if(buffer_len_ == kBlockSize) {
            transform(buffer_.data());
            buffer_len_ = 0;
        }
    }
}

void Sha256::add(std::int64_t value) noexcept {
    const auto bits = static_cast<std::uint64_t>(value);
    std::array<char, 8> big_endian{};
    for(std::size_t i = 0; i < big_endian.size(); ++i) {
        big_endian[i] = static_cast<char>((bits >> (56 - i * 8)) & 0xFF);
    }
    update({big_endian.data(), big_endian.size()});
}

void Sha256::add(std::string_view value) noexcept {
    add(static_cast<std::int64_t>(value.size()));
    update(value);
}

std::string Sha256::finalize_hex() {
    const std::uint64_t bit_len = total_bytes_ * 8;

    // Padding: a 1 bit, zeros, then the message length in the last 8 bytes of a block.
    buffer_[buffer_len_++] = 0x80;
    if(buffer_len_ > kBlockSize - 8) {
        std::memset(buffer_.data() + buffer_len_, 0, kBlockSize - buffer_len_);
        transform(buffer_.data());
        buffer_len_ = 0;
    }
    std::memset(buffer_.data() + buffer_len_, 0, kBlockSize - 8 - buffer_len_);
    for(std::size_t i = 0; i < 8; ++i) {
        buffer_[kBlockSize - 8 + i] = static_cast<std::uint8_t>((bit_len >> (56 - i * 8)) & 0xFF);
    }
    transform(buffer_.data());

    static constexpr char kHexChars[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(64);
    for(const std::uint32_t word : state_) {
        for(int shift = 28; shift >= 0; shift -= 4) {
            hex.push_back(kHexChars[(word >> shift) & 0x0F]);
        }
    }

    reset();
    return hex;
}

void Sha256::transform(const std::uint8_t* block) noexcept {
    std::array<std::uint32_t, 64> w{};

    for(std::size_t i = 0; i < 16; ++i) {
        w[i] = (static_cast<std::uint32_t>(block[i * 4]) << 24)
            | (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16)
            | (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8)
            | static_cast<std::uint32_t>(block[i * 4 + 3]);
    }
    for(std::size_t i = 16; i < 64; ++i) {
        const std::uint32_t s0 = std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const std::uint32_t s1 = std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    auto [a, b, c, d, e, f, g, h] = state_;

    for(std::size_t i = 0; i < 64; ++i) {
        const std::uint32_t sum1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
        const std::uint32_t choice = (e & f) ^ (~e & g);
        const std::uint32_t temp1 = h + sum1 + choice + kRoundConstants[i] + w[i];
        const std::uint32_t sum0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
        const std::uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
        const std::uint32_t temp2 = sum0 + majority;

        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }

    const std::array<std::uint32_t, 8> result = {a, b, c, d, e, f, g, h};
    for(std::size_t i = 0; i < state_.size(); ++i) {
        state_[i] += result[i];
    }
}

}
