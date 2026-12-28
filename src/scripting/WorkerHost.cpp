#include "WorkerHost.hpp"

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <filesystem>
#include <vector>

namespace perflens::scripting {
namespace fs = std::filesystem;

namespace {

void close_fd(int& fd) {
    if (fd >= 0) {
        ::close(fd);
        fd = -1;
    }
}

bool executable_file(const fs::path& path) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) {
        return false;
    }
    return ::access(path.c_str(), X_OK) == 0;
}

void cloexec(int fd) {
    const int flags = ::fcntl(fd, F_GETFD);
    if (flags >= 0) {
        ::fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
    }
}

void close_inherited_fds(int keep0, int keep1) {
    if (DIR* dir = ::opendir("/proc/self/fd")) {
        const int dir_fd = ::dirfd(dir);
        while (dirent* ent = ::readdir(dir)) {
            if (ent->d_name[0] < '0' || ent->d_name[0] > '9') {
                continue;
            }
            const int fd = std::atoi(ent->d_name);
            if (fd == keep0 || fd == keep1 || fd == dir_fd || fd < 3) {
                continue;
            }
            ::close(fd);
        }
        ::closedir(dir);
        return;
    }
    for (int fd = 3; fd < 1024; ++fd) {
        if (fd != keep0 && fd != keep1) {
            ::close(fd);
        }
    }
}

std::string exit_reason(int status) {
    if (WIFEXITED(status)) {
        const int code = WEXITSTATUS(status);
        if (code == 127) {
            return "exec recusado (127)";
        }
        if (code == 2) {
            return "worker recusou root";
        }
        if (code == 4) {
            return "isolamento recusado";
        }
        return "worker saiu (" + std::to_string(code) + ")";
    }
    if (WIFSIGNALED(status)) {
        return std::string("worker sinal ") + std::to_string(WTERMSIG(status));
    }
    return "worker encerrado";
}

} // namespace

std::string resolve_worker_binary(std::string_view app_dir, std::string_view argv0) {
    std::vector<fs::path> candidates;
    const fs::path name{"perflens-lua-worker"};
    if (!app_dir.empty()) {
        candidates.emplace_back(fs::path(app_dir) / name);
        candidates.emplace_back(fs::path(app_dir) / "libexec" / name);
        candidates.emplace_back(fs::path(app_dir).parent_path() / "libexec" / name);
        candidates.emplace_back(fs::path(app_dir).parent_path() / "libexec" / "perflens" / name);
    }
    if (!argv0.empty()) {
        std::error_code ec;
        const auto abs = fs::absolute(fs::path(argv0), ec);
        if (!ec) {
            candidates.emplace_back(abs.parent_path() / name);
        }
    }
    candidates.emplace_back("/usr/libexec/perflens/perflens-lua-worker");
    candidates.emplace_back("/usr/libexec/perflens-lua-worker");
    candidates.emplace_back("/usr/bin/perflens-lua-worker");

    for (const auto& p : candidates) {
        if (executable_file(p)) {
            std::error_code ec;
            auto canon = fs::canonical(p, ec);
            return ec ? p.string() : canon.string();
        }
    }
    if (!app_dir.empty()) {
        return (fs::path(app_dir) / name).string();
    }
    return name.string();
}

WorkerHost::~WorkerHost() { terminate(); }

void WorkerHost::set_binary(std::string path) {
    terminate();
    binary_ = std::move(path);
    isolation_ok_ = false;
    isolation_detail_ = binary_.empty() ? "binário perflens-lua-worker ausente" : "worker não iniciado";
}

void WorkerHost::terminate() {
    close_fd(to_worker_);
    close_fd(from_worker_);
    if (pid_ > 0) {
        ::kill(pid_, SIGKILL);
        int status = 0;
        ::waitpid(pid_, &status, 0);
        pid_ = -1;
    }
    isolation_ok_ = false;
    if (isolation_detail_.empty() || isolation_detail_ == "isolado") {
        isolation_detail_ = "worker encerrado";
    }
}

bool WorkerHost::probe() { return ensure_started(); }

bool WorkerHost::ensure_started() {
    if (pid_ > 0) {
        int status = 0;
        const pid_t r = ::waitpid(pid_, &status, WNOHANG);
        if (r == 0) {
            return isolation_ok_;
        }
        pid_ = -1;
        isolation_ok_ = false;
        isolation_detail_ = r > 0 ? exit_reason(status) : "worker encerrado";
        close_fd(to_worker_);
        close_fd(from_worker_);
    }
    if (binary_.empty()) {
        isolation_detail_ = "binário perflens-lua-worker ausente";
        return false;
    }
    if (!executable_file(binary_)) {
        isolation_detail_ = "binário inacessível";
        return false;
    }

    const auto t0 = std::chrono::steady_clock::now();
    int in_pipe[2]{-1, -1};
    int out_pipe[2]{-1, -1};
#if defined(O_CLOEXEC)
    if (::pipe2(in_pipe, O_CLOEXEC) != 0 || ::pipe2(out_pipe, O_CLOEXEC) != 0) {
#else
    if (::pipe(in_pipe) != 0 || ::pipe(out_pipe) != 0) {
#endif
        isolation_detail_ = "falha ao criar pipes";
        return false;
    }
    const pid_t pid = ::fork();
    if (pid < 0) {
        isolation_detail_ = "fork recusado";
        ::close(in_pipe[0]);
        ::close(in_pipe[1]);
        ::close(out_pipe[0]);
        ::close(out_pipe[1]);
        return false;
    }
    if (pid == 0) {
        ::dup2(in_pipe[0], STDIN_FILENO);
        ::dup2(out_pipe[1], STDOUT_FILENO);
        const int nullfd = ::open("/dev/null", O_WRONLY | O_CLOEXEC);
        if (nullfd >= 0) {
            ::dup2(nullfd, STDERR_FILENO);
            if (nullfd > 2) {
                ::close(nullfd);
            }
        }
        ::close(in_pipe[0]);
        ::close(in_pipe[1]);
        ::close(out_pipe[0]);
        ::close(out_pipe[1]);
        close_inherited_fds(-1, -1);
        const char* argv[] = {binary_.c_str(), nullptr};
        ::execv(binary_.c_str(), const_cast<char**>(argv));
        _exit(127);
    }
    ::close(in_pipe[0]);
    ::close(out_pipe[1]);
    cloexec(in_pipe[1]);
    cloexec(out_pipe[0]);
    pid_ = pid;
    to_worker_ = in_pipe[1];
    from_worker_ = out_pipe[0];
    bool timed = false;
    const auto hello = read_frame(from_worker_, kHandshakeTimeoutMs, &timed);
    cost_.spawn_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (!hello) {
        int status = 0;
        const pid_t waited = ::waitpid(pid_, &status, WNOHANG);
        if (waited > 0) {
            isolation_detail_ = exit_reason(status);
            pid_ = -1;
        } else {
            isolation_detail_ = timed ? "timeout de inicialização" : "worker sem handshake";
        }
        terminate();
        return false;
    }
    const auto decoded = decode_response(*hello);
    if (!decoded) {
        isolation_detail_ = "handshake JSON inválido (" + std::to_string(hello->size()) + " B)";
        terminate();
        return false;
    }
    if (!decoded->isolated || !decoded->ok) {
        isolation_detail_ = decoded->error.empty() ? "isolamento recusado" : decoded->error;
        isolation_ok_ = false;
        terminate();
        return false;
    }
    isolation_ok_ = true;
    isolation_detail_ = decoded->error.empty() ? "isolado" : decoded->error;
    return true;
}

IpcResponse WorkerHost::call(const IpcRequest& req, int timeout_ms) {
    IpcResponse res;
    res.id = req.id;
    if (!ensure_started() || !isolation_ok_) {
        res.error = isolation_detail_.empty() ? "isolamento indisponível" : isolation_detail_;
        ++cost_.failures;
        return res;
    }
    const auto payload = encode_request(req);
    const auto t0 = std::chrono::steady_clock::now();
    if (!write_frame(to_worker_, payload)) {
        res.error = "falha IPC a enviar";
        ++cost_.failures;
        isolation_detail_ = res.error;
        terminate();
        return res;
    }
    bool timed = false;
    const auto raw = read_frame(from_worker_, timeout_ms, &timed);
    cost_.ipc_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (!raw) {
        if (timed) {
            res.timeout = true;
            res.error = "timeout de execução";
            ++cost_.timeouts;
        } else {
            int status = 0;
            if (::waitpid(pid_, &status, WNOHANG) > 0) {
                res.error = exit_reason(status);
                pid_ = -1;
            } else {
                res.error = "worker encerrado ou mensagem inválida";
            }
            ++cost_.failures;
        }
        isolation_detail_ = res.error;
        terminate();
        return res;
    }
    auto decoded = decode_response(*raw);
    if (!decoded || decoded->id != req.id) {
        res.error = "resposta IPC não confiável";
        ++cost_.failures;
        isolation_detail_ = res.error;
        terminate();
        return res;
    }
    ++cost_.evals;
    cost_.last_eval_ms = decoded->ms;
    return std::move(*decoded);
}

} // namespace perflens::scripting
