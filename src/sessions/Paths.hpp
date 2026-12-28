#pragma once

#include <string>

namespace perflens::sessions {

struct DataPaths {
    std::string root;
    std::string db;
    std::string lock;
};

[[nodiscard]] DataPaths live_paths();
[[nodiscard]] DataPaths demo_paths();
[[nodiscard]] bool ensure_dir(const std::string& path, std::string& error);

} // namespace perflens::sessions
