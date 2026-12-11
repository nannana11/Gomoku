#pragma once

#include <gomoku_ai.h>
#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace gomoku::ort_support {

using Clock = std::chrono::steady_clock;

// An ONNX request keeps its own RunOptions. Termination can only affect that request.
class RunControl {
public:
    RunControl(Clock::time_point deadline, const std::atomic_bool* cancel)
        : deadline_(deadline), cancel_(cancel), monitor_([this] { monitor(); }) {}

    ~RunControl() {
        {
            std::lock_guard lock(mutex_);
            done_ = true;
        }
        finished_.notify_one();
        monitor_.join();
    }

    const Ort::RunOptions& options() const { return options_; }

    AIFailure stopReason() const {
        if (cancel_ && cancel_->load(std::memory_order_relaxed)) return AIFailure::Cancelled;
        return Clock::now() >= deadline_ ? AIFailure::Timeout : AIFailure::None;
    }

private:
    void monitor() {
        std::unique_lock lock(mutex_);
        while (!done_) {
            if (stopReason() != AIFailure::None) {
                if (auto* status = Ort::GetApi().RunOptionsSetTerminate(options_)) {
                    Ort::GetApi().ReleaseStatus(status);
                }
                return;
            }
            // A stop token is an atomic flag and has no notification to wait on in C++17.
            const auto wakeAt = cancel_ ? std::min(deadline_, Clock::now() + std::chrono::milliseconds(2))
                                        : deadline_;
            finished_.wait_until(lock, wakeAt, [this] { return done_; });
        }
    }

    Clock::time_point deadline_;
    const std::atomic_bool* cancel_;
    Ort::RunOptions options_;
    std::mutex mutex_;
    std::condition_variable finished_;
    bool done_ = false;
    std::thread monitor_;
};

} // namespace gomoku::ort_support
