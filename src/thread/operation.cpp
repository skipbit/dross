#include "dross/thread/operation.h"

#include "dross/type/error.h"
#include "thread/deadline.h"
#include "thread/operation_access.h"
#include "thread/time_source.h"

#include <any>
#include <atomic>
#include <chrono>
#include <compare>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <ostream>
#include <string>
#include <system_error>
#include <utility>

namespace dross {

namespace {

class operation_category_type final : public std::error_category {
public:
    [[nodiscard]] const char* name() const noexcept override
    {
        return "dross.operation";
    }

    [[nodiscard]] std::string message(int value) const override
    {
        // Converting first would cut value to the 8 bits of operation_errc.
        switch (value) {
        case static_cast<int>(operation_errc::cancelled):
            return "operation was cancelled";
        case static_cast<int>(operation_errc::not_finished):
            return "operation has not finished";
        case static_cast<int>(operation_errc::type_mismatch):
            return "operation result is not of the requested type";
        case static_cast<int>(operation_errc::queue_stopped):
            return "operation queue has stopped";
        case static_cast<int>(operation_errc::invalid_priority):
            return "operation priority is not one operation_priority names";
        case static_cast<int>(operation_errc::foreign_dependency):
            return "operation is to run after a result from another queue";
        case static_cast<int>(operation_errc::empty_task):
            return "operation task is empty";
        default:
            return "unknown operation error";
        }
    }
};

}  // namespace

const std::error_category& operation_category() noexcept
{
    static const operation_category_type kCategory;
    return kCategory;
}

std::error_code make_error_code(operation_errc e) noexcept
{
    return { static_cast<int>(e), operation_category() };
}

operation_id::operation_id(std::uint64_t value) noexcept
    : _value{ value }
{
}

bool operation_id::operator==(const operation_id& other) const noexcept
{
    return (_value == other._value);
}

std::strong_ordering operation_id::operator<=>(const operation_id& other) const noexcept
{
    return (_value <=> other._value);
}

std::ostream& operator<<(std::ostream& os, const operation_id& id)
{
    return (os << id._value);
}

class operation_result::storage final {
public:
    storage(operation_id id, std::uint64_t queue, std::shared_ptr<const time_source> source)
        : _id{ id }
        , _queue{ queue }
        , _source{ std::move(source) }
    {
    }

    [[nodiscard]] std::uint64_t queue() const noexcept
    {
        return _queue;
    }

    [[nodiscard]] operation_id id() const noexcept
    {
        return _id;
    }

    bool is_finished()
    {
        const std::lock_guard<std::mutex> guard{ _mutex };
        return (_state != state::pending);
    }

    bool wait_for(std::chrono::milliseconds timeout)
    {
        std::unique_lock<std::mutex> lock{ _mutex };
        if (timeout <= std::chrono::milliseconds::zero()) {
            return (_state != state::pending);
        }

        const auto deadline = deadline::after(_source->now(), timeout);
        while ((_state == state::pending) && (_source->now() < deadline)) {
            _source->wait_until(lock, _changed, deadline);
        }
        return (_state != state::pending);
    }

    std::expected<const std::any*, error> held()
    {
        const std::lock_guard<std::mutex> guard{ _mutex };
        if (_state == state::pending) {
            return std::unexpected(error(operation_errc::not_finished));
        }
        if (_state == state::cancelled) {
            return std::unexpected(error(operation_errc::cancelled));
        }
        return &_value;
    }

    void finish(std::any value)
    {
        {
            const std::lock_guard<std::mutex> guard{ _mutex };
            if (_state != state::pending) {
                return;
            }
            _value = std::move(value);
            _state = state::returned;
        }
        _changed.notify_all();
    }

    void cancel()
    {
        {
            const std::lock_guard<std::mutex> guard{ _mutex };
            if (_state != state::pending) {
                return;
            }
            _state = state::cancelled;
        }
        _changed.notify_all();
    }

private:
    // Whether the operation is still waiting, has returned, or was
    // cancelled before it ran.
    enum class state : std::uint8_t {
        pending,
        returned,
        cancelled
    };

    // Set once, at construction, and never reassigned, so they are read
    // without _mutex.
    const operation_id _id;
    const std::uint64_t _queue;
    const std::shared_ptr<const time_source> _source;

    std::mutex _mutex;
    std::condition_variable _changed;
    // Written once, before _state leaves pending, and never again, so
    // held() hands out a pointer to it that stays good.
    std::any _value;
    state _state{ state::pending };
};

operation_result::operation_result(std::shared_ptr<storage> store) noexcept
    : _store{ std::move(store) }
{
}

operation_result::operation_result(const operation_result& other) = default;

operation_result::~operation_result() = default;

operation_result& operation_result::operator=(const operation_result& other) = default;

operation_id operation_result::id() const noexcept
{
    return _store->id();
}

bool operation_result::is_finished() const
{
    return _store->is_finished();
}

bool operation_result::wait_for(std::chrono::milliseconds timeout) const
{
    return _store->wait_for(timeout);
}

std::expected<const std::any*, error> operation_result::held() const
{
    return _store->held();
}

operation_id operation_access::next_id() noexcept
{
    static std::atomic<std::uint64_t> last{ 0 };
    return operation_id{ last.fetch_add(1, std::memory_order_relaxed) + 1 };
}

operation_result operation_access::make(std::shared_ptr<const time_source> source, std::uint64_t queue)
{
    return operation_result{ std::make_shared<operation_result::storage>(next_id(), queue, std::move(source)) };
}

std::uint64_t operation_access::queue_of(const operation_result& result) noexcept
{
    return result._store->queue();
}

bool operation_access::is_cancelled(const operation_result& result)
{
    const auto value = result.held();
    return (! value) && (value.error() == operation_errc::cancelled);
}

void operation_access::finish(const operation_result& result, std::any value)
{
    result._store->finish(std::move(value));
}

void operation_access::cancel(const operation_result& result)
{
    result._store->cancel();
}

}  // namespace dross

std::size_t std::hash<dross::operation_id>::operator()(const dross::operation_id& id) const noexcept
{
    return std::hash<std::uint64_t>{}(id._value);
}
