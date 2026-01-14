#pragma once
// Heap buffer with the alignment O_DIRECT requires.
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <new>

namespace ts::io {

inline constexpr std::size_t kDirectAlignment = 4096;

inline constexpr std::uint64_t align_down(std::uint64_t v, std::uint64_t a) { return v / a * a; }
inline constexpr std::uint64_t align_up(std::uint64_t v, std::uint64_t a) {
    return align_down(v + a - 1, a);
}

class AlignedBuffer {
public:
    AlignedBuffer() = default;
    explicit AlignedBuffer(std::size_t size) { reset(size); }

    void reset(std::size_t size) {
        if (size <= capacity_) {
            size_ = size;
            return;
        }
        const std::size_t capacity = align_up(size, kDirectAlignment);
        void* p = std::aligned_alloc(kDirectAlignment, capacity);
        if (p == nullptr) throw std::bad_alloc();
        data_.reset(static_cast<std::uint8_t*>(p));
        capacity_ = capacity;
        size_ = size;
    }

    std::uint8_t* data() { return data_.get(); }
    const std::uint8_t* data() const { return data_.get(); }
    std::size_t size() const { return size_; }

private:
    struct Free {
        void operator()(std::uint8_t* p) const { std::free(p); }
    };
    std::unique_ptr<std::uint8_t, Free> data_;
    std::size_t size_ = 0;
    std::size_t capacity_ = 0;
};

}  // namespace ts::io
