#pragma once

#include <memory>
#include <string>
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
    TraceData trace(const std::optional<StreamKey>& selection);
    void set_threshold(double ms);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

int receiver_cli(int argc, char** argv);
}
