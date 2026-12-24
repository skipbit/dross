#pragma once

#include "dross/type/error.h"
#include "platform/poller.h"
#include "thread/runloop_access.h"
#include "thread/time_source.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <expected>
#include <memory>
#include <mutex>
#include <optional>

namespace dross_test {

// A time source that moves only when told to. A wait for a deadline does not
// sleep: it moves the time to that deadline and returns, so time the loop
// would spend idle passes at once, exactly.
//
// For a loop driven from one thread. Work queued from another thread while
// the loop is idle is not what this models.
class manual_time_source final : public dross::time_source {
public:
    time_point now() const override
    {
        return _now.load();
    }

    // Nothing to move the time to, so this waits for a notify like any other
    // source would.
    void wait(std::unique_lock<std::mutex>& lock, std::condition_variable& wake) const override
    {
        wake.wait(lock);
    }

    void wait_until(std::unique_lock<std::mutex>& /*lock*/, std::condition_variable& /*wake*/, time_point deadline) const override
    {
        if (deadline > _now.load()) {
            _now.store(deadline);
        }
    }

    // Moves the time only when no descriptor is ready, as a real wait would
    // then have lasted until the deadline.
    [[nodiscard]] std::expected<void, dross::error> wait(dross::poller& waiter, const std::optional<time_point> deadline) const override
    {
        const auto ready = deadline ? waiter.wait(std::chrono::milliseconds{ 0 }) : waiter.wait();
        if (! ready) {
            return std::unexpected(ready.error());
        }
        if (deadline && ready->empty() && (*deadline > _now.load())) {
            _now.store(*deadline);
        }
        return {};
    }

    void advance(std::chrono::nanoseconds by)
    {
        _now.store(_now.load() + by);
    }

private:
    // Any fixed point will do; an hour in keeps arithmetic clear of the epoch.
    mutable std::atomic<time_point> _now{ time_point{} + std::chrono::hours{ 1 } };
};

// A time source that moves on by one step each time it is read, so time passes
// between any two reads, as it does with a real clock. A wait for a deadline
// moves the time to that deadline and returns.
//
// For a loop driven from one thread.
class ticking_time_source final : public dross::time_source {
public:
    explicit ticking_time_source(const std::chrono::nanoseconds step)
        : _step{ step }
    {
    }

    time_point now() const override
    {
        _clock.advance(_step);
        return _clock.now();
    }

    void wait(std::unique_lock<std::mutex>& lock, std::condition_variable& wake) const override
    {
        _clock.wait(lock, wake);
    }

    void wait_until(std::unique_lock<std::mutex>& lock, std::condition_variable& wake, time_point deadline) const override
    {
        _clock.wait_until(lock, wake, deadline);
    }

    [[nodiscard]] std::expected<void, dross::error> wait(dross::poller& waiter, const std::optional<time_point> deadline) const override
    {
        return _clock.wait(waiter, deadline);
    }

private:
    const std::chrono::nanoseconds _step;
    mutable manual_time_source _clock;
};

// A loop of its own, reading the time from a clock the test advances.
struct manual_loop {
    std::shared_ptr<manual_time_source> clock = std::make_shared<manual_time_source>();
    dross::runloop loop = dross::runloop_access::standalone(clock);
};

}  // namespace dross_test
