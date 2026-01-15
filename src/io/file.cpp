#include "tickstore/io/file.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <utility>

namespace ts::io {
namespace {
Status errno_status(const std::string& what, const std::string& path) {
    return Status::io(what + " " + path + ": " + std::strerror(errno));
}
}  // namespace

File::File(File&& other) noexcept
    : fd_(std::exchange(other.fd_, -1)), direct_(other.direct_), path_(std::move(other.path_)) {}

File& File::operator=(File&& other) noexcept {
    if (this != &other) {
        close();
        fd_ = std::exchange(other.fd_, -1);
        direct_ = other.direct_;
        path_ = std::move(other.path_);
    }
    return *this;
}

Result<File> File::open_read(const std::string& path, bool direct) {
    File file;
    file.path_ = path;
#if defined(O_DIRECT)
    if (direct) {
        file.fd_ = ::open(path.c_str(), O_RDONLY | O_DIRECT | O_CLOEXEC);
        file.direct_ = file.fd_ >= 0;
    }
#endif
    if (file.fd_ < 0) file.fd_ = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (file.fd_ < 0) return errno_status("open", path);
#if defined(__APPLE__)
    if (direct) ::fcntl(file.fd_, F_NOCACHE, 1);
#else
    (void)direct;
#endif
    return file;
}

Result<File> File::create(const std::string& path) {
    File file;
    file.path_ = path;
    file.fd_ = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (file.fd_ < 0) return errno_status("create", path);
    return file;
}

Result<std::uint64_t> File::size() const {
    struct stat st {};
    if (::fstat(fd_, &st) != 0) return errno_status("stat", path_);
    return static_cast<std::uint64_t>(st.st_size);
}

Status File::append(ByteView data) {
    std::size_t done = 0;
    while (done < data.size()) {
        const ssize_t n = ::write(fd_, data.data() + done, data.size() - done);
        if (n < 0) {
            if (errno == EINTR) continue;
            return errno_status("write", path_);
        }
        done += static_cast<std::size_t>(n);
    }
    return Status::ok();
}

Status File::read_exact(std::uint64_t offset, std::uint8_t* dest, std::size_t length) const {
    std::size_t done = 0;
    while (done < length) {
        const ssize_t n =
            ::pread(fd_, dest + done, length - done, static_cast<off_t>(offset + done));
        if (n < 0) {
            if (errno == EINTR) continue;
            return errno_status("pread", path_);
        }
        if (n == 0) return Status::corruption("unexpected end of file in " + path_);
        done += static_cast<std::size_t>(n);
    }
    return Status::ok();
}

Status File::sync() {
    if (::fsync(fd_) != 0) return errno_status("fsync", path_);
    return Status::ok();
}

void File::close() {
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
}

Status write_file_atomic(const std::string& path, ByteView data) {
    const std::string tmp = path + ".tmp";
    {
        TS_ASSIGN_OR_RETURN(File file, File::create(tmp));
        TS_RETURN_IF_ERROR(file.append(data));
        TS_RETURN_IF_ERROR(file.sync());
    }
    if (std::rename(tmp.c_str(), path.c_str()) != 0) return errno_status("rename", tmp);
    return Status::ok();
}

Result<Bytes> read_file(const std::string& path) {
    TS_ASSIGN_OR_RETURN(File file, File::open_read(path));
    TS_ASSIGN_OR_RETURN(const std::uint64_t size, file.size());
    Bytes out(size);
    TS_RETURN_IF_ERROR(file.read_exact(0, out.data(), out.size()));
    return out;
}

}  // namespace ts::io
