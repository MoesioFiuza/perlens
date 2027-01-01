#pragma once

#include "core/telemetry/ITelemetryProvider.hpp"
#include "platform/linux/ThreadName.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <stop_token>
#include <thread>

namespace perflens::core {

class CollectionScheduler {
public:
    using Listener = std::function<void(TelemetrySnapshot)>;

    CollectionScheduler() = default;
    CollectionScheduler(const CollectionScheduler&) = delete;
    CollectionScheduler& operator=(const CollectionScheduler&) = delete;

    ~CollectionScheduler() { stop(); }

    void set_provider(ITelemetryProvider* provider) {
        std::lock_guard lock(mutex_);
        provider_ = provider;
    }

    void set_listener(Listener listener) {
        std::lock_guard lock(mutex_);
        listener_ = std::move(listener);
    }

    void set_interval(std::chrono::milliseconds interval) {
        std::lock_guard lock(mutex_);
        const auto bounded = interval.count() < 100 ? 100 : interval.count();
        if (interval_.exchange(bounded) == bounded) return;
        reschedule_ = true;
        cv_.notify_all();
    }

    // Only the latest inspection is useful. It must also run while collection is paused.
    void request_view(std::function<void()> render) {
        std::lock_guard lock(mutex_);
        render_ = std::move(render);
        cv_.notify_one();
    }

    [[nodiscard]] std::chrono::milliseconds interval() const {
        return std::chrono::milliseconds{interval_.load(std::memory_order_relaxed)};
    }

    void start() {
        if (worker_.joinable()) {
            return;
        }
        worker_ = std::jthread([this](std::stop_token stop) { run(stop); });
    }

    void stop() {
        if (worker_.joinable()) {
            worker_.request_stop();
            cv_.notify_all();
            worker_.join();
        }
    }

    [[nodiscard]] bool running() const noexcept { return worker_.joinable(); }

    void pause(bool paused) {
        std::lock_guard lock(mutex_);
        if (paused_ == paused) return;
        paused_ = paused;
        reschedule_ = true;
        cv_.notify_all();
    }

private:
    void run(std::stop_token stop) {
        perflens::platform::linuxos::set_thread_name("pl-collect");
        std::uint64_t sequence = 0;
        auto next_due = std::chrono::steady_clock::now();
        while (!stop.stop_requested()) {
            ITelemetryProvider* provider = nullptr;
            Listener listener;
            std::function<void()> render;
            std::chrono::milliseconds period;
            {
                std::unique_lock lock(mutex_);
                cv_.wait_until(lock, stop, next_due, [&] { return reschedule_ || render_; });
                if (stop.stop_requested()) break;
                if (reschedule_) {
                    next_due = std::chrono::steady_clock::now();
                    reschedule_ = false;
                }
                period = interval();
                render.swap(render_);
                provider = provider_;
                if (!paused_) listener = listener_;
            }

            if (render) render();
            const auto tick_start = std::chrono::steady_clock::now();
            if (tick_start < next_due) continue;
            double lag_ms = 0.0;
            if (tick_start > next_due) {
                lag_ms = std::chrono::duration<double, std::milli>(tick_start - next_due).count();
            }

            if (provider != nullptr && listener && !stop.stop_requested()) {
                TelemetrySnapshot snapshot = provider->collect();
                snapshot.sequence = ++sequence;
                snapshot.interval = period;
                snapshot.stats.lag_ms = lag_ms;
                listener(std::move(snapshot));
            }

            next_due += period;
            const auto now = std::chrono::steady_clock::now();
            if (next_due < now) {
                next_due = now + period;
            }
        }
    }

    std::mutex mutex_;
    std::condition_variable_any cv_;
    std::jthread worker_;
    bool paused_{}, reschedule_{};
    std::function<void()> render_;
    std::atomic<long> interval_{1000};
    ITelemetryProvider* provider_{nullptr};
    Listener listener_;
};

} // namespace perflens::core
