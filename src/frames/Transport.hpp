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
#include <vector>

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

// Relação entre o PID visto pelo receptor e o PID declarado pelo produtor.
// Match: NSpid contém o declarado, ou ambos coincidem no mesmo namespace.
// Mismatch: NSpid legível e o declarado não aparece — rejeitar.
// Unknown: /proc ilegível; a identidade fica o PID das credenciais do kernel.
enum class NspidView { Match, Mismatch, Unknown };

inline NspidView nspid_relation(pid_t seen, std::uint32_t declared) noexcept {
    if (seen <= 0 || !declared) {
        return NspidView::Unknown;
    }
    if (std::uint32_t(seen) == declared) {
        return NspidView::Match;
    }
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/%d/status", int(seen));
    auto* f = std::fopen(path, "re");
    if (!f) {
        return NspidView::Unknown;
    }
    char line[256];
    bool listed = false;
    bool found = false;
    while (std::fgets(line, sizeof(line), f)) {
        if (std::strncmp(line, "NSpid:", 6) != 0) {
            continue;
        }
        listed = true;
        std::string_view fields(line + 6);
        while (!fields.empty()) {
            const auto c = fields.front();
            if (c == ' ' || c == '\t') {
                fields.remove_prefix(1);
                continue;
            }
            if (c == '\n' || c == '\r') {
                break;
            }
            std::uint32_t v{};
            const auto r = std::from_chars(fields.data(), fields.data() + fields.size(), v);
            if (r.ec != std::errc{} || r.ptr == fields.data()) {
                break;
            }
            found = found || v == declared;
            fields.remove_prefix(std::size_t(r.ptr - fields.data()));
        }
        break;
    }
    std::fclose(f);
    if (!listed) {
        return NspidView::Unknown;
    }
    return found ? NspidView::Match : NspidView::Mismatch;
}

// PIDs do processo em cada namespace visível (host primeiro). Vazio se /proc ilegível.
inline std::vector<pid_t> nspid_list(pid_t seen) noexcept {
    std::vector<pid_t> out;
    if (seen <= 0) {
        return out;
    }
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/%d/status", int(seen));
    auto* f = std::fopen(path, "re");
    if (!f) {
        return out;
    }
    char line[256];
    while (std::fgets(line, sizeof(line), f)) {
        if (std::strncmp(line, "NSpid:", 6) != 0) {
            continue;
        }
        std::string_view fields(line + 6);
        while (!fields.empty() && out.size() < 8) {
            const auto c = fields.front();
            if (c == ' ' || c == '\t') {
                fields.remove_prefix(1);
                continue;
            }
            if (c == '\n' || c == '\r') {
                break;
            }
            unsigned v{};
            const auto r = std::from_chars(fields.data(), fields.data() + fields.size(), v);
            if (r.ec != std::errc{} || r.ptr == fields.data() || !v) {
                break;
            }
            out.push_back(pid_t(v));
            fields.remove_prefix(std::size_t(r.ptr - fields.data()));
        }
        break;
    }
    std::fclose(f);
    return out;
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
