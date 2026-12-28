#include "Paths.hpp"

#include <cstdlib>
#include <filesystem>
#include <system_error>

namespace perflens::sessions {
namespace {

std::string xdg_data_home() {
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) {
        return xdg;
    }
    const char* home = std::getenv("HOME");
    if (home && *home) {
        return std::string(home) + "/.local/share";
    }
    return "/tmp/perflens-data";
}

DataPaths make_paths(const char* leaf) {
    DataPaths p;
    p.root = xdg_data_home() + "/perflens/" + leaf;
    p.db = p.root + "/sessions.sqlite";
    p.lock = p.root + "/sessions.lock";
    return p;
}

} // namespace

DataPaths live_paths() { return make_paths("live"); }
DataPaths demo_paths() { return make_paths("demo"); }

bool ensure_dir(const std::string& path, std::string& error) {
    std::error_code ec;
    std::filesystem::create_directories(path, ec);
    if (ec) {
        error = ec.message();
        return false;
    }
    std::filesystem::permissions(path, std::filesystem::perms::owner_all, std::filesystem::perm_options::replace,
                                 ec);
    return true;
}

} // namespace perflens::sessions
