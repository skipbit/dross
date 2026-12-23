#include "thread/time_source.h"

#include "dross/type/error.h"
#include "platform/poller.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>

namespace dross {

namespace {

// The longest a poller is asked to sleep in one go, which keeps the count of
// milliseconds within what the system call takes.
constexpr std::chrono::milliseconds kLongestSleep = std::chrono::hours{ 24 };

class steady_source final : public time_source {
public:
    [[nodiscard]] time_point now() const override
    {
        return std::chrono::steady_clock::now();
    }

    void wait(std::unique_lock<std::mutex>& lock, std::condition_variable& wake) const override
    {
        wake.wait(lock);
    }

    void wait_until(std::unique_lock<std::mutex>& lock, std::condition_variable& wake, time_point deadline) const override
    {
        wake.wait_until(lock, deadline);
    }

    [[nodiscard]] std::expected<void, error> wait(poller& waiter, const std::optional<time_point> deadline) const override
    {
        std::optional<std::chrono::milliseconds> timeout;
        if (deadline) {
            // Rounded up: rounded down, the last part of a millisecond would
            // be spent asking over and over without sleeping.
            const auto left = std::chrono::ceil<std::chrono::milliseconds>(*deadline - now());
            timeout = std::clamp(left, std::chrono::milliseconds{ 0 }, kLongestSleep);
        }
        const auto woken = waiter.wait(timeout);
        if (! woken) {
            return std::unexpected(woken.error());
        }
        return {};
    }
};

}  // namespace

std::shared_ptr<const time_source> time_source::steady()
{
    // Never destroyed, for the same reason as the main loop: a thread still
    // running when the program ends may still be waiting on it.
    static const std::shared_ptr<const time_source>* const kSource = new std::shared_ptr<const time_source>{ std::make_shared<steady_source>() };
    return *kSource;
}

}  // namespace dross
