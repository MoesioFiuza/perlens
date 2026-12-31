#pragma once

#include "Protocol.hpp"
#include <charconv>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace perflens::frames {
static_assert(std::endian::native == std::endian::little);
static_assert(sizeof(Target) == 16 && sizeof(Present) == 240 && alignof(Present) == 8);
static_assert(offsetof(Present, targets) == 96 && std::is_trivially_copyable_v<Present>);

inline std::uint64_t process_start(pid_t pid) noexcept {
    char path[64], line[4096];
    std::snprintf(path, sizeof(path), "/proc/%d/stat", int(pid));
    auto* f = std::fopen(path, "re");
    if (!f) return 0;
    const bool ok = std::fgets(line, sizeof(line), f);
    std::fclose(f);
    if (!ok) return 0;
    const auto* p = std::strrchr(line, ')');
    if (!p) return 0;
    std::string_view fields(p + 2);
    for (int i = 3; i < 22; ++i) {
        const auto sep = fields.find(' ');
        if (sep == fields.npos) return 0;
        fields.remove_prefix(sep + 1);
    }
    std::uint64_t ticks{};
    return std::from_chars(fields.data(), fields.data() + fields.size(), ticks).ec == std::errc{} ? ticks : 0;
}

inline bool address(std::string_view path, sockaddr_un& addr) noexcept {
    if (path.empty() || path.front() != '/' || path.size() >= sizeof(addr.sun_path)) return false;
    addr = {};
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, path.data(), path.size());
    return true;
}

inline int connect_producer(const char* path) noexcept {
    if (!path || !*path) return -1;
    sockaddr_un addr{};
    if (!address(path, addr)) return -1;
    struct stat s{};
    if (::lstat(path, &s) || !S_ISSOCK(s.st_mode) || s.st_uid != ::geteuid() || (s.st_mode & 077))
        return -1;
    // Connecting a datagram socket does not wait for a receiver/accept.
    const int fd = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd >= 0 && ::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

inline bool publish(int fd, const Present& observation) noexcept {
    return ::send(fd, &observation, sizeof(observation), MSG_DONTWAIT | MSG_NOSIGNAL)
        == sizeof(observation);
}
}
