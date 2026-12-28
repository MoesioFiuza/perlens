#pragma once

#include <pthread.h>

#include <string_view>

namespace perflens::platform::linuxos {

inline void set_thread_name(std::string_view name) {
    char buf[16]{};
    const auto n = name.size() < 15 ? name.size() : 15;
    for (std::size_t i = 0; i < n; ++i) {
        buf[i] = name[i];
    }
    (void)pthread_setname_np(pthread_self(), buf);
}

} // namespace perflens::platform::linuxos
