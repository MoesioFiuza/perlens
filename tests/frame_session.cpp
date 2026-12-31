#include "collectors/DemoProvider.hpp"
#include "frames/Capture.hpp"
#include "frames/Transport.hpp"
#include "sessions/Recorder.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>
#include <thread>

namespace {
using namespace perflens;
using namespace std::chrono_literals;

struct Scratch {
    char path[64] = "/tmp/perflens-session-test-XXXXXX";
    bool ready = ::mkdtemp(path) != nullptr;
    ~Scratch() {
        std::error_code ec;
        if (ready) std::filesystem::remove_all(path, ec);
    }
};

int exercise() {
    Scratch scratch;
    if (!scratch.ready || ::setenv("XDG_RUNTIME_DIR", scratch.path, 1)
        || ::setenv("XDG_DATA_HOME", scratch.path, 1)) return 1;
    sessions::Recorder recorder(true);
    std::string error;
    if (!recorder.open(error) || !recorder.exclusive()) return 2;
    const auto wait_for = [&](sessions::RecorderState expected) {
        for (int i = 0; i < 250; ++i) {
            if (recorder.state() == expected) return true;
            std::this_thread::sleep_for(4ms);
        }
        return false;
    };
    collectors::DemoProvider demo;
    auto snapshot = demo.collect();
    if (!recorder.start("Frame Session", {}, {}, snapshot, {}, {}, {}, 0, error)) return 3;
    const auto id = recorder.current().id;
    const auto paths = sessions::demo_paths();
    {
        frames::Capture capture(recorder);
        if (!capture.start(error)) {
            std::cerr << "start: " << error << '\n';
            return 4;
        }
        const auto fd = frames::connect_producer(capture.socket_path().c_str());
        if (fd < 0) return 5;
        frames::Present p{};
        p.pid = ::getpid();
        p.process_start = frames::process_start(p.pid);
        p.instance = p.device = p.queue = p.targets[0].swapchain = 1;
        p.targets[1].swapchain = 2;
        p.target_count = 2;
        p.flags = frames::individual_results;
        const auto send = [&] {
            for (int i = 0; i < 7; ++i) {
                ++p.sequence;
                p.enter_ns = p.return_ns = frames::monotonic_ns();
                if (!frames::publish(fd, p)) return false;
                std::this_thread::sleep_for(2ms);
            }
            return true;
        };
        bool ok = send();
        recorder.ingest(demo.collect(), {}, {});
        capture.pause_recording();
        ok = ok && wait_for(sessions::RecorderState::Paused) && send();
        recorder.resume();
        ok = ok && wait_for(sessions::RecorderState::Recording) && send();
        capture.stop_recording();
        ::close(fd);
        if (!ok || !wait_for(sessions::RecorderState::Completed) || recorder.stats().frames_persisted != 14) return 6;
        snapshot.monotonic_ts = std::chrono::steady_clock::now();
        if (!recorder.start("Stop pausado", {}, {}, snapshot, {}, {}, {}, 0, error)) return 7;
        capture.pause_recording();
        if (!wait_for(sessions::RecorderState::Paused)) return 7;
        const auto elapsed = recorder.recording_elapsed_ns();
        std::this_thread::sleep_for(80ms);
        capture.stop_recording();
        if (!wait_for(sessions::RecorderState::Completed) || recorder.recording_elapsed_ns() != elapsed) return 7;
    }
    recorder.close();
    sessions::SqliteDb db;
    if (!db.open(paths.db, SQLITE_OPEN_READONLY, error)) return 8;
    {
        sessions::SqliteStmt telemetry;
        if (!telemetry.prepare(db.get(), "SELECT sample_count FROM sessions WHERE id=?", error)) return 8;
        telemetry.bind_text(1, id);
        if (telemetry.step() != SQLITE_ROW || telemetry.column_int64(0) <= 0) return 8;
    }
    constexpr auto upper = std::numeric_limits<std::int64_t>::max();
    sessions::FrameReplayScope scope{std::uint32_t(::getpid()), frames::process_start(::getpid()), 1, 1, 1};
    const auto first = sessions::SessionStore::read_frames(db.get(), id, 0, upper, 0, upper, 7, error, scope);
    if (!error.empty() || first.size() != 7 || first.back().observation.call.sequence != 7
        || first.back().observation.recording_epoch != 1) return 9;
    const auto second = sessions::SessionStore::read_frames(db.get(), id, first.back().cursor,
                                                           upper, 0, upper, 7, error, scope);
    if (!error.empty() || second.size() != 7 || second.front().observation.call.sequence != 15
        || second.front().observation.recording_epoch != 2 || second.back().observation.call.target_count != 2) return 10;

    sessions::SessionStore store;
    if (!store.open(paths, true, error)) return 11;
    sessions::SessionSummary row;
    row.id = "checkpoint-test";
    row.name = row.id;
    row.origin = "demo";
    row.state = "recording";
    if (!store.insert_session(row, "{}", error)) return 11;
    sessions::PersistenceStats stats;
    sessions::PersistSnapshot mixed;
    mixed.samples.push_back({"bench.test", "", "u", 1., 1, "available", "fresh", ""});
    mixed.frames.push_back(first.front().observation);
    if (!store.write_snapshot(row.id, mixed, 1, stats, error)) return 11;
    if (!db.exec("BEGIN", error)) return 11;
    {
        sessions::SqliteStmt pin;
        if (!pin.prepare(db.get(), "SELECT sample_count FROM sessions WHERE id='checkpoint-test'", error)
            || pin.step() != SQLITE_ROW || pin.column_int64(0) != 1) return 11;
    }
    mixed.samples.front().rel_ns = 2;
    mixed.frames.front() = first.back().observation;
    if (!store.write_snapshot(row.id, mixed, 1, stats, error)
        || !store.checkpoint(false, stats, error) || stats.wal_pending <= 0
        || stats.wal_frames <= stats.wal_checkpointed || stats.checkpoint_reset_rc != -1) return 12;
    if (!db.exec("COMMIT", error) || !store.checkpoint(true, stats, error)
        || stats.wal_frames != stats.wal_checkpointed || stats.checkpoint_reset_rc != SQLITE_OK
        || store.sizes().wal_bytes != 0 || stats.frames_persisted != 2 || stats.persisted != 2) return 13;
    return 0;
}
}

int main() {
    const auto rc = exercise();
    std::cout << "captura integrada, pausa/retomada, replay, múltiplos alvos e checkpoints: "
              << (rc ? "falha " + std::to_string(rc) : "OK") << '\n';
    return rc;
}
