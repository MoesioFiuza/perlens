#pragma once

#include "Protocol.hpp"

#include <cstdint>
#include <string>
#include <sys/types.h>

namespace perflens::scripting {

class WorkerHost {
public:
    static constexpr int kHandshakeTimeoutMs = 2500;
    static constexpr int kEvalTimeoutMs = 100;

    WorkerHost() = default;
    ~WorkerHost();

    WorkerHost(const WorkerHost&) = delete;
    WorkerHost& operator=(const WorkerHost&) = delete;

    void set_binary(std::string path);
    [[nodiscard]] const std::string& binary() const { return binary_; }
    [[nodiscard]] bool isolation_ok() const noexcept { return isolation_ok_; }
    [[nodiscard]] const std::string& isolation_detail() const { return isolation_detail_; }
    [[nodiscard]] pid_t worker_pid() const noexcept { return pid_; }

    bool probe(std::stop_token stop = {});
    [[nodiscard]] IpcResponse call(const IpcRequest& req, int timeout_ms, std::stop_token stop = {});
    void terminate();

    struct Cost {
        double spawn_ms{0};
        double ipc_ms{0};
        double last_eval_ms{0};
        std::uint64_t timeouts{0};
        std::uint64_t failures{0};
        std::uint64_t evals{0};
    };
    [[nodiscard]] const Cost& cost() const { return cost_; }

private:
    [[nodiscard]] bool ensure_started(std::stop_token stop);
    std::string binary_;
    pid_t pid_{-1};
    int socket_{-1};
    bool isolation_ok_{false};
    std::string isolation_detail_{"worker não iniciado"};
    Cost cost_{};
};

[[nodiscard]] std::string resolve_worker_binary(std::string_view app_dir, std::string_view argv0);

} // namespace perflens::scripting
