#pragma once
// RAII file descriptor plus the few file operations the store needs.
#include <cstdint>
#include <string>

#include "tickstore/common/bytes.hpp"

namespace ts::io {

class File {
public:
    File() = default;
    ~File() { close(); }
    File(File&& other) noexcept;
    File& operator=(File&& other) noexcept;
    File(const File&) = delete;
    File& operator=(const File&) = delete;

    // `direct` asks for unbuffered reads and silently falls back where unsupported.
    static Result<File> open_read(const std::string& path, bool direct = false);
    static Result<File> create(const std::string& path);

    int fd() const { return fd_; }
    bool is_open() const { return fd_ >= 0; }
    bool direct() const { return direct_; }
    const std::string& path() const { return path_; }

    Result<std::uint64_t> size() const;
    Status append(ByteView data);
    Status read_exact(std::uint64_t offset, std::uint8_t* dest, std::size_t length) const;
    Status sync();
    void close();

private:
    int fd_ = -1;
    bool direct_ = false;
    std::string path_;
};

// Write to a temporary sibling, fsync, then rename so readers never see partial files.
Status write_file_atomic(const std::string& path, ByteView data);
Result<Bytes> read_file(const std::string& path);

}  // namespace ts::io
