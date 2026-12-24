// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#pragma once

#include "knx/config.hpp"
#include "knx/util/inplace_function.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>

namespace knx {
namespace netip {

class SessionKeepaliveRunner {
public:
    using PulseFunction = util::InplaceFunction<void(), ::knx::config::callbackBytes(32)>;

    explicit SessionKeepaliveRunner(PulseFunction pulse = {})
        : pulse_(std::move(pulse))
    {
    }

    ~SessionKeepaliveRunner() { stop(); }

    SessionKeepaliveRunner(const SessionKeepaliveRunner&) = delete;
    SessionKeepaliveRunner& operator=(const SessionKeepaliveRunner&) = delete;

    void start(uint32_t intervalMs)
    {
        bool running = false;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            intervalMs_ = intervalMs;
            ++changes_;
            running = active_.load();
        }
        if (running) {
            cv_.notify_all();
            return;
        }

        if (thread_.joinable()) {
            thread_.join();
        }

        active_.store(true);
        thread_ = std::thread([this]() { run(); });
    }

    void stop()
    {
        {
            // Under the mutex: the thread is then either before its check of
            // active_ or already waiting, never in between, where it would
            // miss the notification and sleep for a whole interval.
            const std::lock_guard<std::mutex> lock(mutex_);
            active_.store(false);
        }
        cv_.notify_all();
        if (thread_.joinable()) {
            if (std::this_thread::get_id() == thread_.get_id()) {
                thread_.detach();
                return;
            }
            thread_.join();
        }
    }

    bool isActive() const noexcept
    {
        return active_.load();
    }

private:
    void run()
    {
        std::unique_lock<std::mutex> lock(mutex_);
        while (active_.load()) {
            const uint32_t seen = changes_;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(intervalMs_);
            const bool interrupted =
                cv_.wait_until(lock, deadline, [this, seen]() { return !active_.load() || changes_ != seen; });
            if (interrupted) {
                continue;  // stopped, or a new interval to wait for
            }
            if (pulse_) {
                lock.unlock();  // the pulse may call start() or stop()
                pulse_();
                lock.lock();
            }
        }
    }

    PulseFunction pulse_;
    std::atomic_bool active_{false};
    uint32_t intervalMs_{60000};  ///< guarded by mutex_
    uint32_t changes_{0};         ///< start() calls, guarded by mutex_
    std::thread thread_{};
    mutable std::mutex mutex_;
    std::condition_variable cv_;
};

} // namespace netip
} // namespace knx