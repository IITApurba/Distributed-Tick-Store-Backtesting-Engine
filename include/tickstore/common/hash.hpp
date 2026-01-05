#pragma once
// CRC32C for block integrity and SHA-256 for content addressing.
#include <array>
#include <cstdint>
#include <string>

#include "tickstore/common/bytes.hpp"

namespace ts {

std::uint32_t crc32c(ByteView data, std::uint32_t seed = 0);

using Digest = std::array<std::uint8_t, 32>;

class Sha256 {
public:
    Sha256();
    void update(ByteView data);
    void update(const std::string& s);
    template <typename T>
    void update_value(T v) {
        static_assert(std::is_trivially_copyable_v<T>);
        update(ByteView(reinterpret_cast<const std::uint8_t*>(&v), sizeof(T)));
    }
    // Finalises the hash; the object must not be updated afterwards.
    Digest finish();

private:
    void compress(const std::uint8_t* block);

    std::array<std::uint32_t, 8> state_;
    std::array<std::uint8_t, 64> buffer_{};
    std::size_t buffered_ = 0;
    std::uint64_t total_bytes_ = 0;
};

Digest sha256(ByteView data);
std::string to_hex(const Digest& digest);

}  // namespace ts
