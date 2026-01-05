#pragma once
// Little-endian serialisation helpers for headers, footers and checkpoints.
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "tickstore/common/status.hpp"

namespace ts {

#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "tickstore requires a little-endian target"
#endif

using Bytes = std::vector<std::uint8_t>;
using ByteView = std::span<const std::uint8_t>;

class ByteWriter {
public:
    template <typename T>
    void put(T value) {
        static_assert(std::is_trivially_copyable_v<T>);
        const auto offset = buf_.size();
        buf_.resize(offset + sizeof(T));
        std::memcpy(buf_.data() + offset, &value, sizeof(T));
    }
    void put_bytes(ByteView bytes) { buf_.insert(buf_.end(), bytes.begin(), bytes.end()); }
    void put_string(std::string_view s) {
        put<std::uint32_t>(static_cast<std::uint32_t>(s.size()));
        buf_.insert(buf_.end(), s.begin(), s.end());
    }
    void put_blob(ByteView bytes) {
        put<std::uint64_t>(bytes.size());
        put_bytes(bytes);
    }

    std::size_t size() const { return buf_.size(); }
    const Bytes& bytes() const { return buf_; }
    Bytes take() { return std::move(buf_); }

private:
    Bytes buf_;
};

// Bounds-checked reader; every accessor reports truncation as corruption.
class ByteReader {
public:
    explicit ByteReader(ByteView data) : data_(data) {}

    template <typename T>
    Status get(T& out) {
        static_assert(std::is_trivially_copyable_v<T>);
        if (remaining() < sizeof(T)) return Status::corruption("truncated buffer");
        std::memcpy(&out, data_.data() + pos_, sizeof(T));
        pos_ += sizeof(T);
        return Status::ok();
    }
    Status get_view(std::size_t n, ByteView& out) {
        if (remaining() < n) return Status::corruption("truncated buffer");
        out = data_.subspan(pos_, n);
        pos_ += n;
        return Status::ok();
    }
    Status get_string(std::string& out) {
        std::uint32_t n = 0;
        TS_RETURN_IF_ERROR(get(n));
        ByteView view;
        TS_RETURN_IF_ERROR(get_view(n, view));
        out.assign(view.begin(), view.end());
        return Status::ok();
    }
    Status get_blob(Bytes& out) {
        std::uint64_t n = 0;
        TS_RETURN_IF_ERROR(get(n));
        ByteView view;
        TS_RETURN_IF_ERROR(get_view(n, view));
        out.assign(view.begin(), view.end());
        return Status::ok();
    }

    std::size_t remaining() const { return data_.size() - pos_; }
    std::size_t position() const { return pos_; }

private:
    ByteView data_;
    std::size_t pos_ = 0;
};

}  // namespace ts
