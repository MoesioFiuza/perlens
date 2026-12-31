#pragma once

#include "Transport.hpp"
#include "apps/AppId.hpp"

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <dirent.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <ctime>
#include <cerrno>
#include <cstring>
#include <string>
#include <string_view>

namespace perflens::frames {

inline constexpr const char* kIpcDirName = "perflens";
inline constexpr const char* kCaptureSocketName = "capture.sock";
inline constexpr const char* kReceiverLockName = "receiver.lock";
inline constexpr const char* kClaimsDirName = "claims";

struct EndpointPaths {
    std::string runtime;
    std::string dir;
    std::string socket;
    std::string lock;
    std::string claims;
};

inline bool private_dir(const char* path, struct stat& st) noexcept {
    return path && path[0] == '/' && !::lstat(path, &st) && S_ISDIR(st.st_mode) && st.st_uid == ::geteuid()
        && (st.st_mode & 077) == 0;
}

inline bool default_paths(EndpointPaths& out) noexcept {
    const char* base = std::getenv("XDG_RUNTIME_DIR");
    struct stat st{};
    if (!private_dir(base, st)) {
        return false;
    }
    out.runtime = base;
    out.dir = out.runtime + '/' + kIpcDirName;
    out.socket = out.dir + '/' + kCaptureSocketName;
    out.lock = out.dir + '/' + kReceiverLockName;
    out.claims = out.dir + '/' + kClaimsDirName;
    return true;
}

inline const char* env_or_default_socket() noexcept {
    if (const char* e = std::getenv("PERFLENS_FRAME_SOCKET"); e && *e) {
        return e;
    }
    static char buf[sizeof(sockaddr_un::sun_path)]{};
    static bool ready = [] {
        EndpointPaths p;
        if (!default_paths(p) || p.socket.size() >= sizeof(buf)) {
            return false;
        }
        std::memcpy(buf, p.socket.data(), p.socket.size());
        return true;
    }();
    return ready ? buf : nullptr;
}

inline bool ensure_ipc_dir(const EndpointPaths& p, std::string& error) {
    struct stat st{};
    if (::lstat(p.dir.c_str(), &st) == 0) {
        if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode) || st.st_uid != ::geteuid()) {
            error = "directório IPC inseguro";
            return false;
        }
    } else if (errno == ENOENT) {
        if (::mkdir(p.dir.c_str(), 0700) != 0) {
            error = std::strerror(errno);
            return false;
        }
    } else {
        error = std::strerror(errno);
        return false;
    }
    if (::chmod(p.dir.c_str(), 0700) != 0 || ::lstat(p.dir.c_str(), &st) || !S_ISDIR(st.st_mode)
        || st.st_uid != ::geteuid() || (st.st_mode & 077)) {
        error = "directório IPC recusado";
        return false;
    }
    if (::lstat(p.claims.c_str(), &st) == 0) {
        if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode) || st.st_uid != ::geteuid()) {
            error = "directório de identidades inseguro";
            return false;
        }
        if (::chmod(p.claims.c_str(), 0700) != 0) {
            error = "directório de identidades recusado";
            return false;
        }
    } else if (::mkdir(p.claims.c_str(), 0700) != 0 && errno != EEXIST) {
        error = std::strerror(errno);
        return false;
    }
    return true;
}

// Identidade declarada pelo launcher. Metadado, não credencial.
//
// Ficheiro claims/<pid do launcher>, uma linha:
//   perflens-claim 1 <início do processo> <inode do namespace de PID> <app_id>
// O início vem de /proc/<pid>/stat (campo 22), a mesma fonte usada para os
// produtores; nunca é comparado com relógios de outro domínio.
struct AppClaim {
    std::string app_id;
    std::uint64_t start{};
    std::uint64_t pidns{};
};

inline constexpr std::size_t kClaimMaxBytes = 160;
inline constexpr int kClaimAncestors = 32;

inline bool valid_app_id(std::string_view id) noexcept {
    return perflens::apps::valid_app_id(id);
}

inline std::uint64_t pid_namespace(pid_t pid) noexcept {
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/%d/ns/pid", int(pid));
    struct stat st{};
    return ::stat(path, &st) == 0 ? std::uint64_t(st.st_ino) : 0;
}

inline pid_t parent_of(pid_t pid) noexcept {
    char path[64], line[4096];
    std::snprintf(path, sizeof(path), "/proc/%d/stat", int(pid));
    auto* f = std::fopen(path, "re");
    if (!f) return 0;
    const bool ok = std::fgets(line, sizeof(line), f);
    std::fclose(f);
    if (!ok) return 0;
    const auto* p = std::strrchr(line, ')');
    if (!p || p[1] != ' ' || !p[2] || p[3] != ' ') return 0;
    int parent{};
    const std::string_view rest(p + 4);
    return std::from_chars(rest.data(), rest.data() + rest.size(), parent).ec == std::errc{} ? parent : 0;
}

inline bool claims_dir(std::string& out) noexcept {
    EndpointPaths p;
    struct stat st{};
    if (!default_paths(p) || !private_dir(p.dir.c_str(), st) || !private_dir(p.claims.c_str(), st)) {
        return false;
    }
    out = p.claims;
    return true;
}

// Lê um claim sem seguir symlinks. Recusa dono, modo, tamanho ou formato inesperados.
inline bool read_claim_file(const std::string& path, AppClaim& out) {
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) {
        return false;
    }
    struct stat st{};
    char buf[kClaimMaxBytes + 1]{};
    ssize_t n = -1;
    if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == ::geteuid() && !(st.st_mode & 077)
        && st.st_size > 0 && st.st_size <= off_t(kClaimMaxBytes)) {
        n = ::read(fd, buf, kClaimMaxBytes);
    }
    ::close(fd);
    if (n <= 0) {
        return false;
    }
    std::string_view text(buf, std::size_t(n));
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) {
        text.remove_suffix(1);
    }
    constexpr std::string_view head = "perflens-claim 1 ";
    if (!text.starts_with(head)) {
        return false;
    }
    text.remove_prefix(head.size());
    auto number = [&](std::uint64_t& v) {
        const auto sep = text.find(' ');
        if (sep == text.npos || sep == 0) return false;
        const auto r = std::from_chars(text.data(), text.data() + sep, v);
        if (r.ec != std::errc{} || r.ptr != text.data() + sep) return false;
        text.remove_prefix(sep + 1);
        return true;
    };
    AppClaim c;
    if (!number(c.start) || !number(c.pidns) || !c.start || !c.pidns || !valid_app_id(text)) {
        return false;
    }
    c.app_id = std::string(text);
    out = std::move(c);
    return true;
}

// Escrita atómica: ficheiro temporário exclusivo e rename.
inline bool write_app_claim(pid_t pid, std::string_view app_id, std::string& error) {
    EndpointPaths p;
    if (!default_paths(p) || !ensure_ipc_dir(p, error)) {
        if (error.empty()) error = "XDG_RUNTIME_DIR privado é necessário";
        return false;
    }
    const auto start = process_start(pid);
    const auto ns = pid_namespace(pid);
    if (!valid_app_id(app_id) || !start || !ns) {
        error = "identidade recusada";
        return false;
    }
    const auto path = p.claims + '/' + std::to_string(int(pid));
    const auto tmp = p.claims + "/.tmp." + std::to_string(int(::getpid())) + '.' + std::to_string(int(pid));
    ::unlink(tmp.c_str());
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) {
        error = std::strerror(errno);
        return false;
    }
    const auto body = "perflens-claim 1 " + std::to_string(start) + ' ' + std::to_string(ns) + ' '
                      + std::string(app_id) + '\n';
    const auto n = ::write(fd, body.data(), body.size());
    ::close(fd);
    if (n != static_cast<ssize_t>(body.size()) || ::rename(tmp.c_str(), path.c_str()) != 0) {
        error = "falha ao gravar identidade";
        ::unlink(tmp.c_str());
        return false;
    }
    return true;
}

// PERFLENS_APP_ID no ambiente de um ancestral vivo. Não substitui o claim:
// só entra depois de o ficheiro falhar, e continua sujeito a valid_app_id.
inline std::string env_app_id(pid_t pid) noexcept {
    if (pid <= 1) {
        return {};
    }
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/%d/environ", int(pid));
    const int fd = ::open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) {
        return {};
    }
    std::string buf;
    buf.resize(65536);
    const auto n = ::read(fd, buf.data(), buf.size());
    ::close(fd);
    if (n <= 0) {
        return {};
    }
    buf.resize(std::size_t(n));
    constexpr std::string_view key = "PERFLENS_APP_ID=";
    std::string_view text(buf);
    while (!text.empty()) {
        const auto end = text.find('\0');
        const auto entry = text.substr(0, end == text.npos ? text.size() : end);
        if (entry.starts_with(key)) {
            const auto id = entry.substr(key.size());
            return valid_app_id(id) ? std::string(id) : std::string{};
        }
        if (end == text.npos) {
            break;
        }
        text.remove_prefix(end + 1);
    }
    return {};
}

// Sobe a cadeia de ancestrais do produtor no namespace do receptor. O ficheiro
// pode chamar-se pelo PID host ou por um NSpid interior; o inode de namespace
// tem de coincidir com o do ancestral vivo, e o início com /proc/stat. Sem
// correspondência, tenta PERFLENS_APP_ID nesse ancestral. Sem heurística de
// executável.
inline std::string resolve_app_claim(pid_t producer) {
    std::string dir;
    const bool have_claims = producer > 1 && claims_dir(dir);
    if (producer <= 1) {
        return {};
    }
    pid_t cur = producer;
    for (int depth = 0; depth < kClaimAncestors && cur > 1; ++depth) {
        const auto start = process_start(cur);
        if (!start) {
            return {};
        }
        if (have_claims) {
            const auto ns = pid_namespace(cur);
            auto names = nspid_list(cur);
            if (names.empty()) {
                names.push_back(cur);
            } else if (std::ranges::find(names, cur) == names.end()) {
                names.insert(names.begin(), cur);
            }
            for (const auto name : names) {
                AppClaim claim;
                if (name > 1 && read_claim_file(dir + '/' + std::to_string(int(name)), claim)
                    && claim.start == start && ns && claim.pidns == ns) {
                    return claim.app_id;
                }
            }
        }
        if (auto from_env = env_app_id(cur); !from_env.empty()) {
            return from_env;
        }
        cur = parent_of(cur);
    }
    return {};
}

// Remove claims comprovadamente obsoletos. Um PID invisível só prova a morte
// do processo quando o claim foi emitido neste mesmo namespace de PID; fora
// disso o claim só expira por idade.
inline unsigned sweep_claims(unsigned budget = 64) {
    std::string dir;
    if (!claims_dir(dir)) {
        return 0;
    }
    const auto own_ns = pid_namespace(::getpid());
    const int dfd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (dfd < 0) {
        return 0;
    }
    auto* d = ::fdopendir(dfd);
    if (!d) {
        ::close(dfd);
        return 0;
    }
    constexpr time_t foreign_age = 24 * 3600, temp_age = 60;
    const auto now = ::time(nullptr);
    unsigned removed{}, scanned{};
    while (const auto* ent = ::readdir(d)) {
        if (removed >= budget || ++scanned > 2048) {
            break;
        }
        const std::string_view name(ent->d_name);
        if (name == "." || name == "..") {
            continue;
        }
        struct stat st{};
        if (::fstatat(dfd, ent->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISREG(st.st_mode)
            || st.st_uid != ::geteuid()) {
            continue;
        }
        bool stale = false;
        if (name.starts_with(".tmp.")) {
            stale = now - st.st_mtime > temp_age;
        } else {
            int pid{};
            const auto r = std::from_chars(name.data(), name.data() + name.size(), pid);
            if (r.ec != std::errc{} || r.ptr != name.data() + name.size() || pid <= 1) {
                continue;
            }
            AppClaim claim;
            if (own_ns && read_claim_file(dir + '/' + std::string(name), claim) && claim.pidns == own_ns) {
                stale = process_start(pid) != claim.start;
            } else {
                stale = now - st.st_mtime > foreign_age;
            }
        }
        if (stale && ::unlinkat(dfd, ent->d_name, 0) == 0) {
            ++removed;
        }
    }
    ::closedir(d);
    return removed;
}

class CaptureBind {
public:
    CaptureBind() = default;
    CaptureBind(const CaptureBind&) = delete;
    CaptureBind& operator=(const CaptureBind&) = delete;
    ~CaptureBind() { close(); }

    bool open(std::string& error) {
        close();
        if (::geteuid() == 0) {
            error = "captura recusada como root";
            return false;
        }
        EndpointPaths p;
        if (!default_paths(p)) {
            error = "XDG_RUNTIME_DIR privado e válido é necessário";
            return false;
        }
        if (!ensure_ipc_dir(p, error)) {
            return false;
        }
        lock_fd_ = ::open(p.lock.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (lock_fd_ < 0) {
            error = std::strerror(errno);
            return false;
        }
        struct stat st{};
        if (::fstat(lock_fd_, &st) || !S_ISREG(st.st_mode) || st.st_uid != ::geteuid()) {
            error = "ficheiro de exclusão inseguro";
            close();
            return false;
        }
        if (::flock(lock_fd_, LOCK_EX | LOCK_NB) != 0) {
            error = "receptor já activo";
            close();
            return false;
        }
        if (::lstat(p.socket.c_str(), &st) == 0) {
            if (!S_ISSOCK(st.st_mode) || st.st_uid != ::geteuid()) {
                error = "socket existente recusado";
                close();
                return false;
            }
            const int probe = connect_producer(p.socket.c_str());
            if (probe >= 0) {
                ::close(probe);
                error = "socket em uso por processo activo";
                close();
                return false;
            }
            if (::unlink(p.socket.c_str()) != 0 && errno != ENOENT) {
                error = std::strerror(errno);
                close();
                return false;
            }
        } else if (errno != ENOENT) {
            error = std::strerror(errno);
            close();
            return false;
        }
        sockaddr_un addr{};
        if (!address(p.socket, addr)) {
            error = "caminho de socket inválido";
            close();
            return false;
        }
        fd_ = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        const int yes = 1;
        if (fd_ < 0 || ::setsockopt(fd_, SOL_SOCKET, SO_PASSCRED, &yes, sizeof(yes)) != 0
            || ::bind(fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0
            || ::chmod(p.socket.c_str(), 0600) != 0) {
            error = std::strerror(errno);
            close();
            return false;
        }
        socket_ = p.socket;
        dir_ = p.dir;
        return true;
    }

    void close() {
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
        if (!socket_.empty()) {
            ::unlink(socket_.c_str());
            socket_.clear();
        }
        if (lock_fd_ >= 0) {
            ::flock(lock_fd_, LOCK_UN);
            ::close(lock_fd_);
            lock_fd_ = -1;
        }
        dir_.clear();
    }

    [[nodiscard]] int fd() const noexcept { return fd_; }
    [[nodiscard]] const std::string& path() const { return socket_; }
    [[nodiscard]] const std::string& dir() const { return dir_; }

private:
    int fd_{-1};
    int lock_fd_{-1};
    std::string socket_;
    std::string dir_;
};

} // namespace perflens::frames
