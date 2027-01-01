#include "dross/thread/runloop.h"

#include "dross/type/error.h"
#include "dross/type/function_check.h"
#include "misuse.h"
#include "platform/poller.h"
#include "thread/deadline.h"
#include "thread/io_watch.h"
#include "thread/io_watch_set.h"
#include "thread/main_thread.h"
#include "thread/runloop_access.h"
#include "thread/runloop_storage.h"
#include "thread/teardown.h"
#include "thread/time_source.h"
#include "thread/timer_storage.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <compare>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <ostream>
#include <system_error>
#include <utility>
#include <vector>

namespace dross {

namespace {

// Marks "wait with no deadline". It is a time point, rather than a separate
// flag, so the same parameter carries both cases; the branch that checks for
// it exists to avoid handing time_point::max() to wait_until().
constexpr auto kNoDeadline = std::chrono::steady_clock::time_point::max();

// Shared by every loop, so an id from one loop is never found on another.
std::uint64_t next_task_id() noexcept
{
    static std::atomic<std::uint64_t> last{ 0 };
    return last.fetch_add(1, std::memory_order_relaxed) + 1;
}

// The poller belongs to the loop alone, so asking it fails only when
// something else in the program has closed its descriptors.
[[noreturn]] void stop_for_lost_poller(const error& failure)
{
    stop_for_misuse("runloop", "waiting for file descriptors failed", failure.message().c_str());
}

}  // namespace

const std::shared_ptr<runloop::storage>*& runloop::storage::made_for_this_thread() noexcept
{
    constinit thread_local const std::shared_ptr<storage>* loop = nullptr;
    return loop;
}

main_thread_slot<runloop::storage>& runloop::storage::main_slot() noexcept
{
    static constinit main_thread_slot<storage> slot;
    return slot;
}

runloop::storage::running_mark::running_mark(storage& owner)
    : _owner{ owner }
    , _outermost{ enter(owner) }
{
}

bool runloop::storage::running_mark::enter(storage& owner)
{
    const std::lock_guard<std::mutex> guard{ owner._mutex };
    const bool outermost = (owner._depth == 0);
    ++owner._depth;
    return outermost;
}

runloop::storage::running_mark::~running_mark()
{
    const std::lock_guard<std::mutex> guard{ _owner._mutex };
    --_owner._depth;
}

bool runloop::storage::running_mark::outermost() const noexcept
{
    return _outermost;
}

runloop::storage::storage(std::shared_ptr<const time_source> source)
    : _source{ std::move(source) }
{
}

runloop::storage::pass runloop::storage::fresh_pass() const
{
    return pass{ .boundary = now(), .handled = {}, .ready = std::nullopt };
}

time_source::time_point runloop::storage::now() const
{
    return _source->now();
}

std::shared_ptr<runloop::storage> runloop::storage::main_loop()
{
    return *kept_main_loop();
}

const std::shared_ptr<runloop::storage>* runloop::storage::kept_main_loop()
{
    // Built on first use rather than at load time, so a program that links
    // this library without touching a run loop allocates nothing.
    if (const auto* const kept = main_slot().peek()) {
        return kept;
    }
    const std::lock_guard<std::mutex> guard{ main_making_mutex() };
    return main_slot().keep(std::make_shared<storage>());
}

std::mutex& runloop::storage::main_making_mutex()
{
    // Never destroyed, like the slot it guards.
    static auto* const kMutex = new std::mutex();
    return *kMutex;
}

std::shared_ptr<runloop::storage> runloop::storage::for_current_thread()
{
    // A user's own thread-local destructor may call runloop::current() after
    // the holder below has already run its own destructor; see
    // runloop::current()'s doc comment.
    if (teardown::torn_down<storage>()) {
        return teardown::finished_placeholder(&storage::finish);
    }

    // Destroyed when the thread ends, which is how a loop learns that no
    // task of its will ever run again. This works for threads dross did not
    // start.
    struct holder final {
        holder()
        {
            if (on_main_thread()) {
                loop = kept_main_loop();
            } else {
                loop = new const std::shared_ptr<storage>{ std::make_shared<storage>() };
            }
        }

        holder(const holder& other) = delete;
        holder(holder&& other) = delete;
        holder& operator=(const holder& other) = delete;
        holder& operator=(holder&& other) = delete;

        // The main slot's own pointer on the main thread; on another, one
        // this thread made.
        const std::shared_ptr<storage>* loop{ nullptr };

        ~holder()
        {
            made_for_this_thread() = nullptr;
            // Set before finish(), not after: finish() now runs the
            // destructors of whatever this loop's queued tasks and
            // installed timers captured, and one of those could call back
            // into runloop::current(). That call must see torn_down already
            // true, or it would reach into this very holder while it is
            // mid-destruction.
            teardown::torn_down<storage>() = true;
            (*loop)->finish();
            main_slot().discard_unless_kept(loop);
        }
    };

    static thread_local const holder kHolder;
    made_for_this_thread() = kHolder.loop;

    return *kHolder.loop;
}

bool runloop::storage::is_current_thread_loop() const
{
    // The main thread's loop is main_loop() whether or not that thread has
    // called runloop::current() yet.
    if (on_main_thread()) {
        return (this == main_loop().get());
    }
    const auto* const made = made_for_this_thread();
    return ((made != nullptr) && (this == made->get()));
}

runloop::storage*& runloop::storage::held_for_fork() noexcept
{
    constinit thread_local storage* held = nullptr;
    return held;
}

void runloop::storage::hold_for_fork()
{
    // The main thread's loop may be there before that thread has asked for
    // it, and another thread cannot make it from here on.
    main_making_mutex().lock();
    const auto* const own = on_main_thread() ? main_slot().peek() : made_for_this_thread();
    held_for_fork() = (own != nullptr) ? own->get() : nullptr;
    if (held_for_fork() != nullptr) {
        held_for_fork()->_mutex.lock();
    }
}

void runloop::storage::release_after_fork() noexcept
{
    if (auto* const held = std::exchange(held_for_fork(), nullptr)) {
        held->_mutex.unlock();
    }
    main_making_mutex().unlock();
}

void runloop::storage::become_main() noexcept
{
    main_slot().replace(made_for_this_thread());
}

std::optional<std::uint64_t> runloop::storage::enqueue(std::function<void()>&& task)
{
    // Wrapped before the lock is taken: wrapping may copy a small task.
    // Declared before the guard, so a task refused below is destroyed after
    // the lock is released.
    held_task held = std::make_unique<std::function<void()>>(std::move(task));
    std::uint64_t id = 0;
    {
        const std::lock_guard<std::mutex> guard{ _mutex };
        if (_finished) {
            return std::nullopt;
        }
        // Taken under the lock, so ids on one loop follow the queue order.
        id = next_task_id();
        _pending.emplace_back(_next_sequence++, id, std::move(held));
        wake_poller();
    }

    _wake.notify_one();
    return id;
}

bool runloop::storage::cancel(std::uint64_t id)
{
    // Destroyed after the lock is released: a task's captures run their own
    // code.
    held_task taken;
    {
        const std::lock_guard<std::mutex> guard{ _mutex };
        const auto found = std::find_if(_pending.begin(), _pending.end(), [id](const queued& each) {
            return (each.id == id);
        });
        if (found == _pending.end()) {
            return false;
        }
        taken = std::move(found->task);
        _pending.erase(found);
    }
    return true;
}

bool runloop::storage::install_timer(std::shared_ptr<timer::storage> which, std::chrono::steady_clock::time_point first_deadline)
{
    {
        const std::lock_guard<std::mutex> guard{ _mutex };
        if (_finished) {
            return false;
        }
        _timers.install(std::move(which), first_deadline);
        wake_poller();
    }

    _wake.notify_one();
    return true;
}

void runloop::storage::remove_timer(const timer::storage* which)
{
    std::shared_ptr<timer::storage> removed;
    {
        const std::lock_guard<std::mutex> guard{ _mutex };
        removed = _timers.remove(which);
        wake_poller();
    }

    // removed is destroyed here, outside the lock: if this was the last
    // reference, its callback's captures run their own destructors, and
    // one of those reaching back into this loop, to invalidate another
    // timer or check timer_count(), must not find _mutex already held by
    // this call. clear(), finish() and take_due_timer() all follow the
    // same rule.

    // Correct and symmetric with install_timer()'s own notify below, but a
    // black-box test cannot isolate this one call: any notify on this
    // condition variable wakes a wait blocked on any deadline, so a test
    // that also installs something afterward, the only way to observe a
    // wake at all, cannot tell this notify apart from that install's.
    _wake.notify_one();
}

std::expected<void, error> runloop::storage::install_io_watch(const std::shared_ptr<io_watch>& which, const int fd, const poller::interest wanted)
{
    {
        const std::lock_guard<std::mutex> guard{ _mutex };
        if (_finished) {
            return std::unexpected(error{ std::errc::invalid_argument, "the run loop has finished" });
        }
        if (auto installed = _watches.install(which, fd, wanted); ! installed) {
            return installed;
        }
    }

    // A loop already asleep on the poller sees the descriptor there; one
    // asleep on _wake has yet to learn that there is a poller.
    _wake.notify_one();
    return {};
}

std::expected<void, error> runloop::storage::change_io_watch(const io_watch* which, const int fd, const poller::interest wanted)
{
    const std::lock_guard<std::mutex> guard{ _mutex };
    return _watches.change(which, fd, wanted);
}

void runloop::storage::remove_io_watch(const io_watch* which, const int fd)
{
    // Destroyed after the lock is released, as in remove_timer().
    std::shared_ptr<io_watch> removed;
    {
        const std::lock_guard<std::mutex> guard{ _mutex };
        removed = _watches.remove(which, fd);
        // A loop that ends once idle may have nothing left now.
        wake_poller();
    }
    _wake.notify_one();
}

runloop::storage::held_task runloop::storage::take_ready_watch(pass& current_pass)
{
    if (_watches.empty()) {
        return nullptr;
    }
    if (! current_pass.ready) {
        auto found = _watches.collect();
        if (! found) {
            stop_for_lost_poller(found.error());
        }
        current_pass.ready = std::move(found).value();
    }
    auto claimed = _watches.claim(*current_pass.ready);
    if (! claimed) {
        return nullptr;
    }

    return std::make_unique<std::function<void()>>([this, mine = std::move(*claimed)]() {
        mine.which->ready(mine.what);

        std::shared_ptr<io_watch> dropped;
        {
            const std::lock_guard<std::mutex> guard{ _mutex };
            dropped = _watches.release(mine);
        }
        if (dropped) {
            dropped->mark_invalid();
        }
    });
}

bool runloop::storage::out_of_work_locked() const
{
    return _pending.empty() && _timers.empty() && _watches.empty();
}

void runloop::storage::sleep(std::unique_lock<std::mutex>& lock, const std::chrono::steady_clock::time_point deadline)
{
    if (const auto waiter = _watches.prepare_wait()) {
        _asleep_on_poller = true;
        lock.unlock();
        const auto woken = _source->wait(*waiter, (deadline == kNoDeadline) ? std::nullopt : std::optional{ deadline });
        lock.lock();
        _asleep_on_poller = false;
        if (! woken) {
            stop_for_lost_poller(woken.error());
        }
        return;
    }

    if (deadline == kNoDeadline) {
        _source->wait(lock, _wake);
    } else {
        _source->wait_until(lock, _wake, deadline);
    }
}

void runloop::storage::wake_poller() noexcept
{
    if (_asleep_on_poller) {
        _asleep_on_poller = false;
        _watches.wake();
    }
}

runloop::storage::held_task runloop::storage::take_due_timer(std::chrono::steady_clock::time_point boundary, std::vector<std::uint64_t>& handled)
{
    auto which = _timers.take_due(boundary, now(), handled);
    if (! which) {
        return nullptr;
    }

    if (which->repeats()) {
        return std::make_unique<std::function<void()>>([which]() {
            which->fire();
        });
    }

    return std::make_unique<std::function<void()>>([which]() {
        which->fire();
        which->mark_invalid();
    });
}

bool runloop::storage::wait_while_suspended(std::unique_lock<std::mutex>& lock,
                                            std::chrono::steady_clock::time_point deadline,
                                            when_idle idle)
{
    if ((idle == when_idle::finish) && out_of_work_locked()) {
        _finished = true;
        return false;
    }
    if (deadline == kNoDeadline) {
        _source->wait(lock, _wake);
    } else if (deadline <= now()) {
        return false;
    } else {
        _source->wait_until(lock, _wake, deadline);
    }
    return true;
}

bool runloop::storage::wait_for_work(std::unique_lock<std::mutex>& lock, std::chrono::steady_clock::time_point deadline)
{
    const auto current = now();
    if (deadline <= current) {
        return false;
    }

    // The earlier of the caller's own deadline and the next timer due,
    // so a timer installed after this call started still wakes it: see
    // install_timer()'s notify below.
    const auto wait_deadline = std::min(deadline, _timers.earliest());
    if (wait_deadline <= current) {
        // A timer came due after next() last looked for one, so there is
        // work to take rather than a wait to begin.
        return true;
    }

    // No predicate here on purpose: recomputing wait_deadline from
    // scratch on every wake, rather than trusting a single wait_until()
    // call to keep re-checking a fixed one, is what lets a newly
    // installed timer with an earlier deadline cut this wait short.
    sleep(lock, wait_deadline);
    return true;
}

runloop::storage::held_task runloop::storage::next(std::unique_lock<std::mutex>& lock,
                                                   std::chrono::steady_clock::time_point deadline,
                                                   bool consume_quit,
                                                   when_idle idle,
                                                   pass& current_pass)
{
    // Set once nothing is due or queued in current_pass and it has already
    // been refreshed once this call: a second empty refresh in a row means
    // there really is nothing to do right now, so it is time to wait rather
    // than spin. Local to the call, not the pass: every fresh call gets its
    // own chance to refresh before waiting.
    bool refreshed_this_call = false;

    while (true) {
        if (_quit) {
            if (consume_quit) {
                _quit = false;
            }
            return nullptr;
        }

        if (_suspended > 0) {
            if (! wait_while_suspended(lock, deadline, idle)) {
                return nullptr;
            }
            // Timers that came due while suspended are taken in a pass
            // that starts now.
            current_pass = fresh_pass();
            refreshed_this_call = false;
            continue;
        }

        // Every pass operation below costs a now(); skipped
        // entirely on a loop with no installed timers, so a loop that only
        // ever queues tasks pays nothing for a feature it does not use.
        const bool has_timers = (! _timers.empty());

        if (has_timers) {
            if (auto timer_work = take_due_timer(current_pass.boundary, current_pass.handled)) {
                return timer_work;
            }
        }

        // Empty at once, with no system call, on a loop watching nothing.
        if (auto ready_work = take_ready_watch(current_pass)) {
            return ready_work;
        }

        if (! _pending.empty()) {
            auto work = std::move(_pending.front().task);
            _pending.pop_front();
            if (has_timers || (! _watches.empty())) {
                current_pass = fresh_pass();
            }
            return work;
        }

        if (has_timers && (! refreshed_this_call)) {
            // Nothing left in this pass. A fresh boundary may find what a
            // stale one would miss, so try once more before deciding there
            // is truly nothing to do right now.
            current_pass = fresh_pass();
            refreshed_this_call = true;
            continue;
        }

        if ((idle == when_idle::finish) && out_of_work_locked()) {
            _finished = true;
            return nullptr;
        }

        if (! wait_for_work(lock, deadline)) {
            return nullptr;
        }

        // Give the pass another chance to refresh against the time that
        // just passed, before considering waiting again. What is ready is
        // looked for again too.
        refreshed_this_call = false;
        current_pass.ready = std::nullopt;
    }
}

void runloop::storage::run_released(std::unique_lock<std::mutex>& lock, held_task& work)
{
    ++_running_work;
    lock.unlock();
    // Work that lets an exception out is a misuse, and the program stops.
    try {
        (*work)();
    } catch (const std::exception& thrown) {
        stop_for_misuse("runloop", "a task or a callback let an exception out", thrown.what());
    } catch (...) {
        stop_for_misuse("runloop", "a task or a callback let an exception out");
    }
    work = nullptr;  // release the captures outside the lock
    lock.lock();
    --_running_work;
}

std::size_t runloop::storage::run_until(std::chrono::steady_clock::time_point deadline, when_idle idle)
{
    const running_mark mark{ *this };

    std::size_t ran = 0;
    std::unique_lock<std::mutex> lock{ _mutex };
    pass current_pass = fresh_pass();

    while (deadline == kNoDeadline || now() < deadline) {
        auto work = next(lock, deadline, mark.outermost(), idle, current_pass);
        if (! work) {
            break;
        }

        run_released(lock, work);
        ++ran;
    }

    return ran;
}

std::size_t runloop::storage::run()
{
    return run_until(kNoDeadline, when_idle::wait);
}

std::size_t runloop::storage::run_for(std::chrono::milliseconds timeout)
{
    return run_until(deadline::after(now(), timeout), when_idle::wait);
}

std::size_t runloop::storage::run_to_end(when_idle idle)
{
    // Finished only after run_until() returns, so the destructors of the
    // tasks it drops see is_running() as false.
    const auto ran = run_until(kNoDeadline, idle);
    finish();
    return ran;
}

bool runloop::storage::run_one()
{
    const running_mark mark{ *this };

    std::unique_lock<std::mutex> lock{ _mutex };
    pass current_pass = fresh_pass();
    auto work = next(lock, kNoDeadline, mark.outermost(), when_idle::wait, current_pass);
    if (! work) {
        return false;
    }

    run_released(lock, work);
    return true;
}

std::size_t runloop::storage::run_pending()
{
    const running_mark mark{ *this };

    std::size_t ran = 0;
    std::unique_lock<std::mutex> lock{ _mutex };

    // Both read before anything runs, not just the boundary: a timer fired
    // below can post a task of its own, and that task's sequence number
    // must not be under this call's own cutoff, or it would run inside the
    // same call that queued it.
    const auto boundary = now();
    const std::uint64_t limit = _next_sequence;

    // Only timers already due, and only once each, even a repeating one
    // with a zero interval: boundary is fixed for the whole call, taken
    // once above rather than re-read after each fire.
    pass current_pass{ .boundary = boundary, .handled = {}, .ready = std::nullopt };
    // A suspend() takes effect between two pieces of work, including one
    // made by the work this call runs.
    while (_suspended == 0) {
        auto work = take_due_timer(boundary, current_pass.handled);
        if (! work) {
            break;
        }
        run_released(lock, work);
        ++ran;
    }

    // Each descriptor ready at this point has its turn once.
    while (_suspended == 0) {
        auto work = take_ready_watch(current_pass);
        if (! work) {
            break;
        }
        run_released(lock, work);
        ++ran;
    }

    // Only what was already queued when the call started, so a task that
    // posts another, even after emptying the queue with clear(), does not
    // keep this call going. A pending quit() is left alone: it belongs to
    // the next run(), not to this drain.
    while ((_suspended == 0) && (! _pending.empty()) && (_pending.front().sequence < limit)) {
        auto work = std::move(_pending.front().task);
        _pending.pop_front();

        run_released(lock, work);
        ++ran;
    }

    return ran;
}

void runloop::storage::quit()
{
    {
        const std::lock_guard<std::mutex> guard{ _mutex };
        _quit = true;
        wake_poller();
    }
    _wake.notify_all();
}

bool runloop::storage::quit_requested() const
{
    const std::lock_guard<std::mutex> guard{ _mutex };
    return _quit;
}

void runloop::storage::suspend()
{
    const std::lock_guard<std::mutex> guard{ _mutex };
    ++_suspended;
}

bool runloop::storage::resume()
{
    {
        const std::lock_guard<std::mutex> guard{ _mutex };
        if (_suspended == 0) {
            return false;
        }
        --_suspended;
        if (_suspended > 0) {
            return true;
        }
    }
    // A suspended loop sleeps only on _wake, so notifying it is enough.
    _wake.notify_all();
    return true;
}

bool runloop::storage::is_suspended() const
{
    const std::lock_guard<std::mutex> guard{ _mutex };
    return (_suspended > 0);
}

void runloop::storage::wait_while_suspended()
{
    // Another thread would wait on a loop it does not run, which may have
    // finished and never be resumed.
    if (! is_current_thread_loop()) {
        return;
    }
    std::unique_lock<std::mutex> lock{ _mutex };
    while ((_suspended > 0) && (! _quit)) {
        _source->wait(lock, _wake);
    }
}

void runloop::storage::clear()
{
    std::deque<queued> discarded;
    {
        const std::lock_guard<std::mutex> guard{ _mutex };
        discarded.swap(_pending);
    }
    // Destroyed outside the lock: a task's captures run their own code.
}

void runloop::storage::finish()
{
    std::deque<queued> discarded_tasks;
    std::vector<std::shared_ptr<timer::storage>> discarded_timers;
    std::vector<std::shared_ptr<io_watch>> discarded_watches;
    {
        const std::lock_guard<std::mutex> guard{ _mutex };
        _finished = true;
        discarded_tasks.swap(_pending);
        discarded_timers = _timers.remove_all();
        discarded_watches = _watches.remove_all();
    }

    for (auto& which : discarded_timers) {
        which->mark_invalid();
    }
    for (auto& which : discarded_watches) {
        which->mark_invalid();
    }
    // What was discarded is destroyed here, outside the lock, on this
    // thread: the captures run their own destructors here, not wherever a
    // handle to this loop last happened to be dropped.
}

std::size_t runloop::storage::pending_count() const
{
    const std::lock_guard<std::mutex> guard{ _mutex };
    return _pending.size();
}

std::size_t runloop::storage::timer_count() const
{
    const std::lock_guard<std::mutex> guard{ _mutex };
    return _timers.size();
}

bool runloop::storage::is_running() const
{
    const std::lock_guard<std::mutex> guard{ _mutex };
    return (_depth > 0);
}

bool runloop::storage::finished() const
{
    const std::lock_guard<std::mutex> guard{ _mutex };
    return _finished;
}

bool runloop::storage::running_work() const
{
    const std::lock_guard<std::mutex> guard{ _mutex };
    return (_running_work > 0);
}

bool runloop::storage::out_of_work() const
{
    const std::lock_guard<std::mutex> guard{ _mutex };
    return out_of_work_locked();
}

runloop runloop::main()
{
    // Asked on the main thread, this goes the long way round so the thread's
    // holder is put in place: that holder is what marks the loop finished
    // when the main thread ends, and a program that only ever says
    // runloop::main() would otherwise never install one.
    if (on_main_thread()) {
        return current();
    }

    return runloop{ storage::main_loop() };
}

runloop runloop::current()
{
    return runloop{ storage::for_current_thread() };
}

runloop::task_id::task_id(std::uint64_t value) noexcept
    : _value{ value }
{
}

bool runloop::task_id::operator==(const task_id& other) const noexcept
{
    return (_value == other._value);
}

std::strong_ordering runloop::task_id::operator<=>(const task_id& other) const noexcept
{
    return (_value <=> other._value);
}

std::ostream& operator<<(std::ostream& os, const runloop::task_id& id)
{
    return (os << id._value);
}

runloop::runloop(std::shared_ptr<storage> store) noexcept
    : _store{ std::move(store) }
{
}

runloop::runloop(const runloop& other) = default;

runloop::~runloop() = default;

runloop& runloop::operator=(const runloop& other) = default;

std::optional<runloop::task_id> runloop::perform(std::function<void()> task)
{
    function_check::require(task, "runloop::perform", "the task is empty");
    const auto value = _store->enqueue(std::move(task));
    if (! value) {
        return std::nullopt;
    }
    return task_id{ *value };
}

bool runloop::cancel(const task_id& id)
{
    return _store->cancel(id._value);
}

std::size_t runloop::run()
{
    return _store->run();
}

bool runloop::run_one()
{
    return _store->run_one();
}

std::size_t runloop::run_pending()
{
    return _store->run_pending();
}

std::size_t runloop::run_for(std::chrono::milliseconds timeout)
{
    return _store->run_for(timeout);
}

void runloop::quit()
{
    _store->quit();
}

bool runloop::quit_requested() const
{
    return _store->quit_requested();
}

void runloop::suspend()
{
    _store->suspend();
}

bool runloop::resume()
{
    return _store->resume();
}

bool runloop::is_suspended() const
{
    return _store->is_suspended();
}

void runloop::wait_while_suspended()
{
    _store->wait_while_suspended();
}

void runloop::clear()
{
    _store->clear();
}

std::size_t runloop::pending_count() const
{
    return _store->pending_count();
}

bool runloop::empty() const
{
    return (_store->pending_count() == 0);
}

std::size_t runloop::timer_count() const
{
    return _store->timer_count();
}

bool runloop::is_running() const
{
    return _store->is_running();
}

bool runloop::operator==(const runloop& other) const noexcept
{
    return _store == other._store;
}

runloop runloop_access::standalone(std::shared_ptr<const time_source> source)
{
    return runloop{ std::make_shared<runloop::storage>(std::move(source)) };
}

bool runloop_access::finished(const runloop& loop)
{
    return loop._store->finished();
}

void runloop_access::hold_for_fork()
{
    runloop::storage::hold_for_fork();
}

void runloop_access::release_after_fork() noexcept
{
    runloop::storage::release_after_fork();
}

void runloop_access::become_main() noexcept
{
    runloop::storage::become_main();
}

bool runloop_access::is_current(const runloop& loop)
{
    return loop._store->is_current_thread_loop();
}

bool runloop_access::running_work(const runloop& loop)
{
    return loop._store->running_work();
}

bool runloop_access::out_of_work(const runloop& loop)
{
    return loop._store->out_of_work();
}

std::size_t runloop_access::run_to_end(runloop& loop)
{
    return loop._store->run_to_end(runloop::storage::when_idle::wait);
}

std::size_t runloop_access::run_to_end_when_idle(runloop& loop)
{
    return loop._store->run_to_end(runloop::storage::when_idle::finish);
}

std::expected<void, error> runloop_access::install_io_watch(const runloop& loop,
                                                            const std::shared_ptr<io_watch>& which,
                                                            const int fd,
                                                            const poller::interest wanted)
{
    return loop._store->install_io_watch(which, fd, wanted);
}

std::expected<void, error> runloop_access::change_io_watch(const runloop& loop, const io_watch* which, const int fd, const poller::interest wanted)
{
    return loop._store->change_io_watch(which, fd, wanted);
}

void runloop_access::remove_io_watch(const runloop& loop, const io_watch* which, const int fd)
{
    loop._store->remove_io_watch(which, fd);
}

}  // namespace dross

std::size_t std::hash<dross::runloop::task_id>::operator()(const dross::runloop::task_id& id) const noexcept
{
    return std::hash<std::uint64_t>{}(id._value);
}
