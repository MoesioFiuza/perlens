#pragma once

#include <string>

namespace perflens::platform::linuxos {

struct SystemIdentity {
    std::string hostname;
    std::string distribution;
    std::string kernel;
    std::string session;
    std::string desktop;
    std::string architecture;
};

[[nodiscard]] SystemIdentity read_system_identity();

} // namespace perflens::platform::linuxos
