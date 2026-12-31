#include "WorkerHost.hpp"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <fcntl.h>
#include <spawn.h>
#include <sys/socket.h>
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

pid_t wait_child(pid_t pid, int* status, int options) {
    pid_t result;
    do {
        result = ::waitpid(pid, status, options);
    } while (result < 0 && errno == EINTR);
    return result;
}

// Não execute alocadores nem percorra /proc entre fork e exec num host multithread.
pid_t spawn_worker(const std::string& binary, int fd) {
    posix_spawn_file_actions_t actions;
    if (::posix_spawn_file_actions_init(&actions) != 0) return -1;
    pid_t pid = -1;
    char* argv[]{const_cast<char*>(binary.c_str()), nullptr};
    if (::posix_spawn_file_actions_adddup2(&actions, fd, STDIN_FILENO) == 0
        && ::posix_spawn_file_actions_adddup2(&actions, fd, STDOUT_FILENO) == 0
        && ::posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0) == 0
        && ::posix_spawn_file_actions_addclosefrom_np(&actions, 3) == 0) {
        if (::posix_spawn(&pid, binary.c_str(), &actions, nullptr, argv, environ) != 0) pid = -1;
    }
    ::posix_spawn_file_actions_destroy(&actions);
    return pid;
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
    close_fd(socket_);
    if (pid_ > 0) {
        ::kill(pid_, SIGKILL);
        int status = 0;
        wait_child(pid_, &status, 0);
        pid_ = -1;
    }
    isolation_ok_ = false;
    if (isolation_detail_.empty() || isolation_detail_ == "isolado") {
        isolation_detail_ = "worker encerrado";
    }
}

bool WorkerHost::probe(std::stop_token stop) { return ensure_started(stop); }

bool WorkerHost::ensure_started(std::stop_token stop) {
    if (stop.stop_requested()) return false;
    if (pid_ > 0) {
        int status = 0;
        const pid_t r = wait_child(pid_, &status, WNOHANG);
        if (r == 0) {
            return isolation_ok_;
        }
        pid_ = -1;
        isolation_ok_ = false;
        isolation_detail_ = r > 0 ? exit_reason(status) : "worker encerrado";
        close_fd(socket_);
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
    int pair[2]{-1, -1};
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair) != 0) {
        isolation_detail_ = "falha ao criar canal de comunicação";
        return false;
    }
    // Só o lado do host é não bloqueante. O worker continua usando read/write em stdin/stdout.
    const int flags = ::fcntl(pair[0], F_GETFL);
    if (flags >= 0 && ::fcntl(pair[0], F_SETFL, flags | O_NONBLOCK) == 0) {
        pid_ = spawn_worker(binary_, pair[1]);
    }
    close_fd(pair[1]);
    if (pid_ <= 0) {
        isolation_detail_ = "falha ao iniciar o processo isolado";
        close_fd(pair[0]);
        return false;
    }
    socket_ = pair[0];
    bool timed = false;
    const auto deadline = t0 + std::chrono::milliseconds(kHandshakeTimeoutMs);
    const auto hello = read_frame_until(socket_, deadline, stop, &timed);
    cost_.spawn_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (!hello) {
        int status = 0;
        const pid_t waited = wait_child(pid_, &status, WNOHANG);
        if (waited > 0) {
            isolation_detail_ = exit_reason(status);
            pid_ = -1;
        } else {
            isolation_detail_ = stop.stop_requested() ? "inicialização cancelada"
                : timed ? "timeout de inicialização" : "worker sem handshake";
            if (timed) ++cost_.timeouts;
        }
        terminate();
        return false;
    }
    const auto decoded = decode_response(*hello);
    if (!decoded || decoded->id != "handshake") {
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

IpcResponse WorkerHost::call(const IpcRequest& req, int timeout_ms, std::stop_token stop) {
    IpcResponse res;
    res.id = req.id;
    if (!ensure_started(stop) || !isolation_ok_) {
        if (stop.stop_requested()) return res;
        res.error = isolation_detail_.empty() ? "isolamento indisponível" : isolation_detail_;
        ++cost_.failures;
        return res;
    }
    const auto payload = encode_request(req);
    if (payload.size() > kMaxMessageBytes || req.code.size() > 128 * 1024) {
        res.error = "Pedido muito grande. Reduza o script.";
        ++cost_.failures;
        return res;
    }
    const auto t0 = std::chrono::steady_clock::now();
    const auto deadline = t0 + std::chrono::milliseconds(timeout_ms);
    bool timed = false;
    std::optional<std::string> raw;
    if (send_frame_until(socket_, payload, deadline, stop, &timed)) {
        raw = read_frame_until(socket_, deadline, stop, &timed);
    }
    cost_.ipc_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (!raw) {
        if (stop.stop_requested()) {
            res.error = "execução cancelada";
        } else if (timed) {
            res.timeout = true;
            res.error = "timeout de execução";
            ++cost_.timeouts;
        } else {
            int status = 0;
            if (wait_child(pid_, &status, WNOHANG) > 0) {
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
    if (!decoded || !decoded->isolated || decoded->id != req.id) {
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
