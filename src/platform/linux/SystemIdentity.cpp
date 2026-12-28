#include "SystemIdentity.hpp"

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <sys/utsname.h>
#include <unistd.h>

namespace perflens::platform::linuxos {
namespace {

std::string read_file(const char* path) {
    std::ifstream in(path);
    if (!in) {
        return {};
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

std::string trim(std::string value) {
    const auto first = value.find_first_not_of(" \t\r\n\"");
    const auto last = value.find_last_not_of(" \t\r\n\"");
    if (first == std::string::npos || last == std::string::npos) {
        return {};
    }
    return value.substr(first, last - first + 1);
}

std::string os_release_field(const std::string& contents, const std::string& key) {
    std::istringstream stream(contents);
    std::string line;
    while (std::getline(stream, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        if (line.substr(0, eq) == key) {
            return trim(line.substr(eq + 1));
        }
    }
    return {};
}

} // namespace

SystemIdentity read_system_identity() {
    SystemIdentity identity;

    char host[256]{};
    if (gethostname(host, sizeof(host) - 1) == 0) {
        identity.hostname = host;
    }

    const auto release = read_file("/etc/os-release");
    identity.distribution = os_release_field(release, "PRETTY_NAME");
    if (identity.distribution.empty()) {
        identity.distribution = os_release_field(release, "NAME");
    }
    if (identity.distribution.empty()) {
        identity.distribution = "Linux";
    }

    utsname un{};
    if (uname(&un) == 0) {
        identity.kernel = std::string(un.sysname) + " " + un.release;
        identity.architecture = un.machine;
    }

    if (const char* session = std::getenv("XDG_SESSION_TYPE")) {
        identity.session = session;
    }
    if (const char* desktop = std::getenv("XDG_CURRENT_DESKTOP")) {
        identity.desktop = desktop;
    }

    return identity;
}

} // namespace perflens::platform::linuxos
