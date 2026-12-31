#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "TraceData.hpp"

namespace perflens::sessions { class Recorder; }

namespace perflens::frames {
// Optional application-owned receiver; keeps the application's existing writer.
class Capture {
public:
    explicit Capture(sessions::Recorder& recorder);
    ~Capture();
    Capture(const Capture&) = delete;
    Capture& operator=(const Capture&) = delete;

    bool start(std::string& error);
    const std::string& socket_path() const;
    void pause_recording();
    void stop_recording();
    // Host PID and start ticks at the last receiver check. Empty also on contention.
    std::vector<std::pair<std::uint32_t, std::uint64_t>> monitored_processes() const;
    TraceData trace(const std::optional<StreamKey>& selection);
    void set_threshold(double ms);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

int receiver_cli(int argc, char** argv);
}
