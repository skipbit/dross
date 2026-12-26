#include "dross/thread/timer.h"

#include "dross/thread/runloop.h"
#include "dross/type/function_check.h"
#include "thread/deadline.h"
#include "thread/first_handle.h"
#include "thread/runloop_storage.h"
#include "thread/timer_storage.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <tuple>
#include <utility>

namespace dross {

namespace {

std::uint64_t next_timer_id()
{
    static std::atomic<std::uint64_t> next{ 0 };
    return next.fetch_add(1);
}

}  // namespace

std::shared_ptr<timer::storage> timer::storage::first_handle(const std::shared_ptr<storage>& store)
{
    auto handle = first_handle_to(store);
    store->_handle = handle;
    return handle;
}

timer::storage::storage(std::chrono::milliseconds interval,
                        bool repeats,
                        std::function<void(timer)> callback,
                        std::weak_ptr<runloop::storage> loop)
    : _interval{ interval }
    , _repeats{ repeats }
    , _callback{ std::move(callback) }
    , _loop{ std::move(loop) }
    , _id{ next_timer_id() }
{
}

void timer::storage::invalidate()
{
    mark_invalid();
    if (auto loop = _loop.lock()) {
        loop->remove_timer(this);
    }
}

bool timer::storage::valid() const
{
    return _callback.valid();
}

bool timer::storage::repeats() const
{
    return _repeats;
}

std::chrono::milliseconds timer::storage::interval() const
{
    return _interval;
}

std::uint64_t timer::storage::id() const noexcept
{
    return _id;
}

void timer::storage::fire()
{
    // Expired when the last handle went after the loop took this fire; the
    // handle's own invalidate() is then on its way.
    auto handle = _handle.lock();
    if (! handle) {
        return;
    }

    auto running = _callback.take();
    if (! running) {
        return;
    }

    running(timer{ std::move(handle) });

    // Left in running, and released with it, by a one-shot and by a timer
    // stopped during the call.
    if (_repeats) {
        std::ignore = _callback.give_back(running);
    }
}

void timer::storage::mark_invalid()
{
    const auto released = _callback.stop();
}

timer::timer(std::shared_ptr<storage> store) noexcept
    : _store{ std::move(store) }
{
}

timer::timer(const timer& other) = default;

timer::~timer() = default;

timer& timer::operator=(const timer& other) = default;

void timer::invalidate()
{
    _store->invalidate();
}

bool timer::valid() const
{
    return _store->valid();
}

bool timer::repeats() const
{
    return _store->repeats();
}

std::chrono::milliseconds timer::interval() const
{
    return _store->interval();
}

bool timer::operator==(const timer& other) const noexcept
{
    return _store == other._store;
}

timer timer::make(std::chrono::milliseconds interval, bool repeats, std::function<void(timer)> callback, const runloop& loop)
{
    function_check::require(callback, repeats ? "timer::repeating" : "timer::once", "the callback is empty");

    auto store = std::make_shared<storage>(interval, repeats, std::move(callback), loop._store);
    auto handle = storage::first_handle(store);

    const auto first_deadline = deadline::after(loop._store->now(), interval);
    if (! loop._store->install_timer(store, first_deadline)) {
        // The loop is already finished; it will never fire.
        store->mark_invalid();
    }

    return timer{ std::move(handle) };
}

timer timer::repeating(std::chrono::milliseconds interval, std::function<void(timer)> callback)
{
    return repeating(interval, std::move(callback), runloop::current());
}

timer timer::repeating(std::chrono::milliseconds interval, std::function<void(timer)> callback, const runloop& loop)
{
    return make(interval, true, std::move(callback), loop);
}

timer timer::once(std::chrono::milliseconds delay, std::function<void(timer)> callback)
{
    return once(delay, std::move(callback), runloop::current());
}

timer timer::once(std::chrono::milliseconds delay, std::function<void(timer)> callback, const runloop& loop)
{
    return make(delay, false, std::move(callback), loop);
}

}  // namespace dross
