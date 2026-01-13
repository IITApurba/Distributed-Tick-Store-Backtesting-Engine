#include "tickstore/codec/column_codec.hpp"

#include <algorithm>
#include <array>
#include <vector>

#include "tickstore/codec/bitpack.hpp"

namespace ts::codec {
namespace {

// Deltas use unsigned arithmetic so that extreme inputs wrap instead of overflowing.
void apply_transform(std::span<const std::int64_t> in, Transform t,
                     std::vector<std::uint64_t>& out) {
    out.resize(in.size());
    std::uint64_t prev = 0;
    std::uint64_t prev_delta = 0;
    for (std::size_t i = 0; i < in.size(); ++i) {
        const auto value = static_cast<std::uint64_t>(in[i]);
        std::uint64_t residual = value;
        if (t != Transform::kNone) {
            const std::uint64_t delta = value - prev;
            residual = t == Transform::kDelta ? delta : delta - prev_delta;
            prev = value;
            prev_delta = delta;
        }
        out[i] = zigzag_encode(static_cast<std::int64_t>(residual));
    }
}

void undo_transform(Transform t, std::span<std::int64_t> values) {
    if (t == Transform::kNone) return;
    std::uint64_t prev = 0;
    std::uint64_t prev_delta = 0;
    for (auto& v : values) {
        std::uint64_t delta = static_cast<std::uint64_t>(v);
        if (t == Transform::kDeltaOfDelta) delta += prev_delta;
        prev += delta;
        prev_delta = delta;
        v = static_cast<std::int64_t>(prev);
    }
}

void write_packed(const std::uint32_t* values, unsigned width, ByteWriter& out) {
    std::array<std::uint32_t, packed_words(32)> words{};
    pack_group(values, width, words.data());
    out.put_bytes(ByteView(reinterpret_cast<const std::uint8_t*>(words.data()),
                           packed_words(width) * sizeof(std::uint32_t)));
}

Status read_packed(ByteReader& in, unsigned width, std::uint32_t* values) {
    if (width > 32) return Status::corruption("bit width out of range");
    ByteView view;
    TS_RETURN_IF_ERROR(in.get_view(packed_words(width) * sizeof(std::uint32_t), view));
    std::array<std::uint32_t, packed_words(32)> words{};
    if (!view.empty()) std::memcpy(words.data(), view.data(), view.size());
    unpack_group(words.data(), width, values);
    return Status::ok();
}

}  // namespace

// Layout: u8 transform, then per group: u64 reference, u8 low_width, u8 high_width,
// packed low words, packed high words.
void encode_column(std::span<const std::int64_t> values, Transform transform, ByteWriter& out) {
    std::vector<std::uint64_t> residuals;
    apply_transform(values, transform, residuals);
    out.put<std::uint8_t>(static_cast<std::uint8_t>(transform));

    std::array<std::uint32_t, kGroupSize> low{};
    std::array<std::uint32_t, kGroupSize> high{};
    for (std::size_t start = 0; start < residuals.size(); start += kGroupSize) {
        const std::size_t n = std::min(kGroupSize, residuals.size() - start);
        const auto first = residuals.begin() + static_cast<std::ptrdiff_t>(start);
        const std::uint64_t reference =
            *std::min_element(first, first + static_cast<std::ptrdiff_t>(n));
        low.fill(0);
        high.fill(0);
        for (std::size_t i = 0; i < n; ++i) {
            const std::uint64_t offset = residuals[start + i] - reference;
            low[i] = static_cast<std::uint32_t>(offset);
            high[i] = static_cast<std::uint32_t>(offset >> 32);
        }
        const unsigned low_width = bit_width_of(low.data(), kGroupSize);
        const unsigned high_width = bit_width_of(high.data(), kGroupSize);
        out.put<std::uint64_t>(reference);
        out.put<std::uint8_t>(static_cast<std::uint8_t>(low_width));
        out.put<std::uint8_t>(static_cast<std::uint8_t>(high_width));
        write_packed(low.data(), low_width, out);
        if (high_width > 0) write_packed(high.data(), high_width, out);
    }
}

Status decode_column(ByteReader& in, std::span<std::int64_t> out) {
    std::uint8_t transform_byte = 0;
    TS_RETURN_IF_ERROR(in.get(transform_byte));
    if (transform_byte > static_cast<std::uint8_t>(Transform::kDeltaOfDelta)) {
        return Status::corruption("unknown column transform");
    }
    std::array<std::uint32_t, kGroupSize> low{};
    std::array<std::uint32_t, kGroupSize> high{};
    for (std::size_t start = 0; start < out.size(); start += kGroupSize) {
        const std::size_t n = std::min(kGroupSize, out.size() - start);
        std::uint64_t reference = 0;
        std::uint8_t low_width = 0;
        std::uint8_t high_width = 0;
        TS_RETURN_IF_ERROR(in.get(reference));
        TS_RETURN_IF_ERROR(in.get(low_width));
        TS_RETURN_IF_ERROR(in.get(high_width));
        TS_RETURN_IF_ERROR(read_packed(in, low_width, low.data()));
        if (high_width > 0) {
            TS_RETURN_IF_ERROR(read_packed(in, high_width, high.data()));
        } else {
            high.fill(0);
        }
        for (std::size_t i = 0; i < n; ++i) {
            const std::uint64_t offset =
                (static_cast<std::uint64_t>(high[i]) << 32) | static_cast<std::uint64_t>(low[i]);
            out[start + i] = zigzag_decode(offset + reference);
        }
    }
    undo_transform(static_cast<Transform>(transform_byte), out);
    return Status::ok();
}

void encode_column_auto(std::span<const std::int64_t> values, ByteWriter& out) {
    Bytes best;
    for (auto t : {Transform::kNone, Transform::kDelta, Transform::kDeltaOfDelta}) {
        ByteWriter candidate;
        encode_column(values, t, candidate);
        if (best.empty() || candidate.size() < best.size()) best = candidate.take();
    }
    out.put_bytes(best);
}

}  // namespace ts::codec
