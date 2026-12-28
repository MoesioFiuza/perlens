#pragma once

#include <string>

namespace perflens::scripting {

struct IsolationStatus {
    bool no_new_privs{false};
    bool rlimits{false};
    bool seccomp{false};
    bool ok{false};
    std::string detail;
};

[[nodiscard]] IsolationStatus apply_worker_isolation();

} // namespace perflens::scripting
