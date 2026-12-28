#include "ReadFile.hpp"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

#include <dirent.h>

namespace perflens::platform::linuxos {
namespace {

class Fd {
public:
    explicit Fd(int fd) : fd_(fd) {}
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    ~Fd() {
        if (fd_ >= 0) {
            ::close(fd_);
        }
    }
    [[nodiscard]] int get() const { return fd_; }

private:
    int fd_{-1};
};

ReadError map_errno(int err) {
    if (err == ENOENT || err == ENOTDIR) {
        return ReadError::NotFound;
    }
    if (err == EACCES || err == EPERM) {
        return ReadError::Permission;
    }
    return ReadError::Io;
}

} // namespace

std::expected<std::string, ReadError> read_file(const char* path, std::size_t limit) {
    if (path == nullptr || path[0] == '\0') {
        return std::unexpected(ReadError::NotFound);
    }

    Fd fd{::open(path, O_RDONLY | O_CLOEXEC | O_NOCTTY)};
    if (fd.get() < 0) {
        return std::unexpected(map_errno(errno));
    }

    std::string out;
    out.resize(4096);
    std::size_t used = 0;
    while (used < limit) {
        const std::size_t remaining = std::min(limit - used, out.size() - used);
        if (remaining == 0) {
            out.resize(std::min(limit, out.size() * 2));
            continue;
        }
        const ssize_t n = ::read(fd.get(), out.data() + used, remaining);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return std::unexpected(map_errno(errno));
        }
        if (n == 0) {
            break;
        }
        used += static_cast<std::size_t>(n);
        if (used == limit) {
            char extra = 0;
            const ssize_t more = ::read(fd.get(), &extra, 1);
            if (more > 0) {
                return std::unexpected(ReadError::TooLarge);
            }
            break;
        }
        if (used == out.size() && used < limit) {
            out.resize(std::min(limit, out.size() * 2));
        }
    }
    out.resize(used);
    if (out.empty()) {
        return std::unexpected(ReadError::Empty);
    }
    return out;
}

std::expected<std::string, ReadError> read_file(const std::string& path, std::size_t limit) {
    return read_file(path.c_str(), limit);
}

std::vector<std::string> list_directory(const char* path) {
    std::vector<std::string> names;
    DIR* dir = ::opendir(path);
    if (dir == nullptr) {
        return names;
    }
    while (dirent* entry = ::readdir(dir)) {
        const std::string_view name = entry->d_name;
        if (name == "." || name == "..") {
            continue;
        }
        names.emplace_back(name);
    }
    ::closedir(dir);
    return names;
}

bool path_exists(const char* path) noexcept {
    return ::access(path, F_OK) == 0;
}

std::expected<std::string, ReadError> read_symlink(const char* path) {
    if (path == nullptr || path[0] == '\0') {
        return std::unexpected(ReadError::NotFound);
    }
    char buf[4096];
    const ssize_t n = ::readlink(path, buf, sizeof(buf) - 1);
    if (n < 0) {
        return std::unexpected(map_errno(errno));
    }
    if (n == 0) {
        return std::unexpected(ReadError::Empty);
    }
    buf[n] = '\0';
    return std::string(buf);
}

} // namespace perflens::platform::linuxos
