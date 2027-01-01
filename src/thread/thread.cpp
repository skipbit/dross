#include "dross/thread/thread.h"

#include "dross/thread/operation_queue.h"
#include "dross/thread/runloop.h"
#include "dross/type/error.h"
#include "dross/type/function_check.h"
#include "thread/callback_destination.h"
#include "thread/deadline.h"
#include "thread/main_thread.h"
#include "thread/native.h"
#include "thread/runloop_access.h"
#include "thread/start_thread.h"
#include "thread/teardown.h"
#include "thread/thread_access.h"
#include "thread/time_source.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <system_error>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace dross {

class thread::storage final {
public:
    explicit storage(std::shared_ptr<const time_source> source = time_source::steady());
    ~storage();

    storage(const storage& other) = delete;
    storage(storage&& other) = delete;
    storage& operator=(const storage& other) = delete;
    storage& operator=(storage&& other) = delete;

    static std::expected<std::shared_ptr<storage>, error> start_loop_thread(std::shared_ptr<const time_source> source);
    // after runs on the new thread once its loop has ended, unless it is
    // empty.
    static std::expected<std::shared_ptr<storage>, error> start_one_shot_thread(std::function<void()> body,
                                                                                std::function<void()> after,
                                                                                std::shared_ptr<const time_source> source);
    // The main slot's pointer to the main thread's record, which is made
    // first when the slot is empty.
    static const std::shared_ptr<storage>* main_thread_storage();
    static std::shared_ptr<storage> current_thread_storage();

    // See thread_access.
    static void become_main() noexcept;
    static void renew_main_id() noexcept;
    static void hold_for_fork();
    static void release_after_fork() noexcept;

    static std::vector<std::shared_ptr<storage>> all();

    std::optional<runloop::task_id> perform(std::function<void()> task);
    bool cancel(const runloop::task_id& id);

    void quit();
    bool quit_requested() const;

    void suspend();
    bool resume();
    bool is_suspended() const;
    void wait_while_suspended();

    void join();
    bool join_for(std::chrono::milliseconds timeout);

    bool running() const;
    bool finished() const;
    bool is_current() const;

    std::optional<std::uint64_t> native_id() const;

    // The thread's loop. Set before the thread is published and never
    // reassigned, so it is read without _mutex.
    const std::optional<runloop>& loop() const noexcept;

private:
    // One per thread, made as the thread's storage is installed. Its
    // destructor is the one place a thread's end is noticed, whether dross
    // started the thread or only adopted it.
    class current_holder final {
    public:
        current_holder() = default;
        ~current_holder();

        current_holder(const current_holder& other) = delete;
        current_holder(current_holder&& other) = delete;
        current_holder& operator=(const current_holder& other) = delete;
        current_holder& operator=(current_holder&& other) = delete;
    };

    // Puts this thread's current_holder in place. Called before a pointer is
    // made to install, so that the pointer has an owner once made.
    static void make_current_holder();

    // Makes what record points to what thread::current() returns on this
    // thread.
    static void install_for_this_thread(const std::shared_ptr<storage>* record) noexcept;

    // What the above has installed for this thread, or nullptr before it
    // has and once the thread's teardown has begun. The main slot's own
    // pointer on the main thread; on another, one the thread made, which the
    // slot takes over in the child of a fork() the thread makes. Kept apart
    // from current_holder, whose first use registers a destructor and so
    // allocates, which that child must not do.
    static const std::shared_ptr<storage>*& installed_for_this_thread() noexcept;

    static main_thread_slot<storage>& main_slot() noexcept;

    // The record whose lock this thread's hold_for_fork() has taken.
    static storage*& held_for_fork() noexcept;

    static std::expected<std::shared_ptr<storage>, error> start(std::function<void()> body,
                                                                std::function<void()> after,
                                                                bool one_shot,
                                                                std::shared_ptr<const time_source> source);
    static std::shared_ptr<storage> make_adopted();
    static void run_on_new_thread(const std::shared_ptr<storage>& self, const std::function<void()>& body, const std::function<void()>& after, bool one_shot);

    static std::mutex& registry_mutex();
    static std::vector<std::shared_ptr<storage>>& registry();
    static void register_self(const std::shared_ptr<storage>& self);

    void set_native_id(std::uint64_t id);
    void ensure_native_id_known();

    void finish();
    void deregister();

    // Waits for the OS thread itself to end, once _finished is set. Only
    // the first caller joins it; the others wait for that join to finish.
    // A thread dross did not start has nothing to join. Called with
    // lock held on _mutex, which is held again on return.
    void join_os_thread(std::unique_lock<std::mutex>& lock);

    // How join() and join_for() read the time and wait. Set once, at
    // construction, and never reassigned, so it is read without _mutex.
    const std::shared_ptr<const time_source> _source;

    mutable std::mutex _mutex;
    std::condition_variable _ready_cv;
    std::condition_variable _done_cv;
    bool _published{ false };
    bool _finished{ false };

    // Set on the record main_thread_storage() builds. In a forked child it
    // moves to that of the thread that becomes the main one. is_current()
    // branches on it instead of on whether the calling thread has been
    // adopted, since a thread can reach this record through thread::all()
    // without ever going through current_thread_storage() itself.
    bool _is_main{ false };

    // kNoId until it is known. Atomic, so the child of a fork() renews it
    // without a lock.
    static constexpr std::uint64_t kNoId = 0;
    std::atomic<std::uint64_t> _native_id{ kNoId };
    std::optional<runloop> _loop;

    // The OS thread, for a thread dross started. Joined by the first
    // join() or join_for() to see the thread finished, and otherwise
    // detached when the last handle goes.
    std::thread _os_thread;
    std::once_flag _join_once;

    // Set with _os_thread and never cleared. join_os_thread() reads this
    // rather than _os_thread.joinable(), which the join itself changes
    // outside _mutex.
    bool _os_thread_kept{ false };
};

thread::storage::storage(std::shared_ptr<const time_source> source)
    : _source{ std::move(source) }
{
}

thread::storage::~storage()
{
    // May run on the thread itself, as its own bookkeeping is torn down,
    // where joining would wait on itself.
    if (_os_thread.joinable()) {
        _os_thread.detach();
    }
}

thread::storage::current_holder::~current_holder()
{
    const auto* const installed = std::exchange(installed_for_this_thread(), nullptr);
    if (installed != nullptr) {
        (*installed)->finish();
        main_slot().discard_unless_kept(installed);
    }
    teardown::torn_down<storage>() = true;
}

void thread::storage::make_current_holder()
{
    thread_local const current_holder kHolder;
    std::ignore = kHolder;
}

void thread::storage::install_for_this_thread(const std::shared_ptr<storage>* record) noexcept
{
    installed_for_this_thread() = record;
}

const std::shared_ptr<thread::storage>*& thread::storage::installed_for_this_thread() noexcept
{
    constinit thread_local const std::shared_ptr<storage>* installed = nullptr;
    return installed;
}

main_thread_slot<thread::storage>& thread::storage::main_slot() noexcept
{
    static constinit main_thread_slot<storage> slot;
    return slot;
}

std::mutex& thread::storage::registry_mutex()
{
    // Never destroyed, alongside the registry it guards; see registry().
    static auto* const kMutex = new std::mutex();
    return *kMutex;
}

std::vector<std::shared_ptr<thread::storage>>& thread::storage::registry()
{
    // Never destroyed. A thread still registered when the program ends
    // would otherwise reach a destroyed container, and thread storage is
    // torn down before anything with static storage duration.
    static auto* const kRegistry = new std::vector<std::shared_ptr<storage>>();
    return *kRegistry;
}

void thread::storage::register_self(const std::shared_ptr<storage>& self)
{
    const std::lock_guard<std::mutex> guard{ registry_mutex() };
    registry().push_back(self);
}

void thread::storage::deregister()
{
    const std::lock_guard<std::mutex> guard{ registry_mutex() };
    std::erase_if(registry(), [this](const std::shared_ptr<storage>& entry) {
        return (entry.get() == this);
    });
}

void thread::storage::finish()
{
    // Out of the registry before anyone can see the thread as finished. The
    // other order lets a caller return from join_for() and still find the
    // thread in thread::all(), which is the opposite of what both promise.
    deregister();

    {
        const std::lock_guard<std::mutex> guard{ _mutex };
        _finished = true;
    }
    _done_cv.notify_all();
}

std::expected<std::shared_ptr<thread::storage>, error> thread::storage::start(std::function<void()> body,
                                                                              std::function<void()> after,
                                                                              bool one_shot,
                                                                              std::shared_ptr<const time_source> source)
{
    // Running out of memory is reported as start_thread() reports it.
    try {
        auto self = std::make_shared<storage>(std::move(source));

        // Held from before the thread starts, so the new thread waits at its
        // first use of _mutex until _os_thread is set. join() through a
        // handle from thread::all() then never finds it unset.
        std::unique_lock<std::mutex> lock{ self->_mutex };

        auto runner = start_thread([self, body = std::move(body), after = std::move(after), one_shot]() {
            run_on_new_thread(self, body, after, one_shot);
        });
        if (! runner) {
            return std::unexpected(std::move(runner).error());
        }

        self->_os_thread = std::move(*runner);
        self->_os_thread_kept = true;
        self->_ready_cv.wait(lock, [&self]() {
            return self->_published;
        });

        return self;
    } catch (const std::bad_alloc&) {
        return std::unexpected(error{ std::errc::not_enough_memory });
    }
}

void thread::storage::run_on_new_thread(const std::shared_ptr<storage>& self, const std::function<void()>& body, const std::function<void()>& after, bool one_shot)
{
    // Installed before anything else, so a call to thread::current() from
    // inside body or the loop returns this exact storage rather than
    // adopting a fresh one.
    make_current_holder();
    install_for_this_thread(new const std::shared_ptr<storage>{ self });
    self->set_native_id(native::thread_id());
    runloop loop = runloop::current();
    self->_loop = loop;
    register_self(self);

    {
        const std::lock_guard<std::mutex> guard{ self->_mutex };
        self->_published = true;
    }
    self->_ready_cv.notify_all();

    // Called directly rather than queued, so quit() never drops body and a
    // run() inside body is the outermost one. Tasks performed while body
    // runs wait on the loop until it returns.
    if (one_shot) {
        body();
    }

    // Once the loop stops it refuses tasks, so none is accepted that would
    // never run, and it drops what quit() left queued.
    if (one_shot) {
        runloop_access::run_to_end_when_idle(loop);
    } else {
        runloop_access::run_to_end(loop);
    }

    if (after) {
        after();
    }

    // The thread ends here. current_holder's destructor, running as
    // this OS thread's storage is torn down, is what marks self finished
    // and removes it from the registry.
}

std::expected<std::shared_ptr<thread::storage>, error> thread::storage::start_loop_thread(std::shared_ptr<const time_source> source)
{
    return start(nullptr, nullptr, false, std::move(source));
}

std::expected<std::shared_ptr<thread::storage>, error> thread::storage::start_one_shot_thread(std::function<void()> body,
                                                                                              std::function<void()> after,
                                                                                              std::shared_ptr<const time_source> source)
{
    return start(std::move(body), std::move(after), true, std::move(source));
}

std::shared_ptr<thread::storage> thread::storage::make_adopted()
{
    auto self = std::make_shared<storage>();
    self->set_native_id(native::thread_id());
    self->_loop = runloop::current();
    register_self(self);
    return self;
}

const std::shared_ptr<thread::storage>* thread::storage::main_thread_storage()
{
    // Built lazily, on whichever thread asks thread::main() or
    // thread::current() first. Which thread that is no longer decides whose
    // id or loop this holds: native::main_thread_id() and runloop::main() are
    // both defined to answer correctly regardless of the calling thread, the
    // former possibly empty (see native_id()'s doc comment), the latter
    // never.
    if (const auto* const kept = main_slot().peek()) {
        return kept;
    }

    auto self = std::make_shared<storage>();
    self->_is_main = true;
    if (const auto id = native::main_thread_id()) {
        self->set_native_id(*id);
    }
    self->_loop = runloop::main();

    // Two threads may both get here. Only the record that is kept is
    // registered, and under one lock, so neither thread goes on to find
    // thread::all() without it.
    const std::lock_guard<std::mutex> guard{ registry_mutex() };
    if (const auto* const kept = main_slot().peek()) {
        return kept;
    }
    // Room first, so that running out of memory leaves the record neither
    // kept nor registered.
    registry().reserve(registry().size() + 1);
    const auto* const kept = main_slot().keep(std::move(self));
    registry().push_back(*kept);
    return kept;
}

void thread::storage::become_main() noexcept
{
    if (const auto* const parents = main_slot().peek()) {
        (*parents)->_is_main = false;
    }
    const auto* const installed = installed_for_this_thread();
    if (installed != nullptr) {
        (*installed)->_is_main = true;
    }
    main_slot().replace(installed);
}

thread::storage*& thread::storage::held_for_fork() noexcept
{
    constinit thread_local storage* held = nullptr;
    return held;
}

void thread::storage::hold_for_fork()
{
    // The main thread's record may be there before that thread has asked for
    // it, and another thread cannot make it from here on.
    registry_mutex().lock();
    const auto* const own = on_main_thread() ? main_slot().peek() : installed_for_this_thread();
    held_for_fork() = (own != nullptr) ? own->get() : nullptr;
    if (held_for_fork() != nullptr) {
        held_for_fork()->_mutex.lock();
    }
}

void thread::storage::release_after_fork() noexcept
{
    if (auto* const held = std::exchange(held_for_fork(), nullptr)) {
        held->_mutex.unlock();
    }
    registry_mutex().unlock();
}

void thread::storage::renew_main_id() noexcept
{
    if (const auto* const kept = main_slot().peek()) {
        (*kept)->set_native_id(native::thread_id());
    }
}

std::shared_ptr<thread::storage> thread::storage::current_thread_storage()
{
    if (teardown::torn_down<storage>()) {
        return teardown::finished_placeholder(&storage::finish);
    }

    if (const auto* const installed = installed_for_this_thread()) {
        return *installed;
    }

    if (on_main_thread()) {
        const auto* const kept = main_thread_storage();
        // Fills in what main_thread_storage() could not, on a platform
        // where the id can only be read from the main thread itself.
        (*kept)->ensure_native_id_known();
        make_current_holder();
        install_for_this_thread(kept);
        return *kept;
    }

    auto self = make_adopted();
    make_current_holder();
    install_for_this_thread(new const std::shared_ptr<storage>{ self });
    return self;
}

std::vector<std::shared_ptr<thread::storage>> thread::storage::all()
{
    const std::lock_guard<std::mutex> guard{ registry_mutex() };
    return registry();
}

std::optional<runloop::task_id> thread::storage::perform(std::function<void()> task)
{
    {
        // Checked first and on its own: destruction order between this
        // storage's holder and the run loop's is not guaranteed, so a
        // thread this module already considers finished may still have a
        // loop willing to queue the task. This thread's own promise not to
        // run it must hold regardless of what the loop still thinks.
        const std::lock_guard<std::mutex> guard{ _mutex };
        if (_finished) {
            return std::nullopt;
        }
    }

    // Only the finished placeholder has no loop, and it returned above.
    if (! _loop) {
        return std::nullopt;
    }
    return _loop->perform(std::move(task));
}

bool thread::storage::cancel(const runloop::task_id& id)
{
    if (! _loop) {
        return false;
    }
    return _loop->cancel(id);
}

const std::optional<runloop>& thread::storage::loop() const noexcept
{
    return _loop;
}

void thread::storage::quit()
{
    if (_loop) {
        _loop->quit();
    }
}

bool thread::storage::quit_requested() const
{
    if (! _loop) {
        return false;
    }
    return _loop->quit_requested();
}

void thread::storage::suspend()
{
    if (_loop) {
        _loop->suspend();
    }
}

bool thread::storage::resume()
{
    if (! _loop) {
        return false;
    }
    return _loop->resume();
}

bool thread::storage::is_suspended() const
{
    if (! _loop) {
        return false;
    }
    return _loop->is_suspended();
}

void thread::storage::wait_while_suspended()
{
    if (_loop) {
        _loop->wait_while_suspended();
    }
}

bool thread::storage::running() const
{
    const std::lock_guard<std::mutex> guard{ _mutex };
    return (! _finished);
}

bool thread::storage::finished() const
{
    const std::lock_guard<std::mutex> guard{ _mutex };
    return _finished;
}

bool thread::storage::is_current() const
{
    // Does not go through current_thread_storage(): asking whether the
    // caller is this thread must not register the caller or build it a run
    // loop as a side effect, and a thread can reach its own record here
    // through thread::all() without ever having been adopted.
    if (_is_main) {
        return native::is_main_thread();
    }

    return (_native_id.load() == native::thread_id());
}

void thread::storage::set_native_id(std::uint64_t id)
{
    _native_id.store(id);
}

void thread::storage::ensure_native_id_known()
{
    if (_native_id.load() == kNoId) {
        _native_id.store(native::thread_id());
    }
}

std::optional<std::uint64_t> thread::storage::native_id() const
{
    const std::uint64_t id = _native_id.load();
    return (id != kNoId) ? std::optional{ id } : std::nullopt;
}

void thread::storage::join()
{
    // Waiting on itself can never succeed: the flag can only become true
    // after this call returns.
    if (is_current()) {
        return;
    }

    std::unique_lock<std::mutex> lock{ _mutex };
    while (! _finished) {
        _source->wait(lock, _done_cv);
    }
    join_os_thread(lock);
}

bool thread::storage::join_for(std::chrono::milliseconds timeout)
{
    if (is_current()) {
        return finished();
    }

    // wait_for() would hand steady_clock::now() + timeout to the clock
    // unclamped; for a timeout as large as milliseconds::max() that
    // overflows.
    const auto deadline = deadline::after(_source->now(), timeout);

    std::unique_lock<std::mutex> lock{ _mutex };
    while ((! _finished) && (_source->now() < deadline)) {
        _source->wait_until(lock, _done_cv, deadline);
    }
    if (! _finished) {
        return false;
    }
    // Not bounded by timeout: once _finished is set, the OS thread is
    // only tearing down what is left of it.
    join_os_thread(lock);
    return true;
}

void thread::storage::join_os_thread(std::unique_lock<std::mutex>& lock)
{
    if (! _os_thread_kept) {
        return;
    }

    lock.unlock();
    std::call_once(_join_once, [this]() {
        _os_thread.join();
    });
    lock.lock();
}

thread::thread(std::shared_ptr<storage> store) noexcept
    : _store{ std::move(store) }
{
}

std::expected<thread, error> thread::create()
{
    return thread_access::start(time_source::steady());
}

std::expected<thread, error> thread::create(std::function<void()> body)
{
    function_check::require(body, "thread::create", "the body is empty");
    return thread_access::start(std::move(body), time_source::steady());
}

std::expected<thread, error> thread::create_ending(std::function<std::function<void()>()> body, const operation_queue* destination)
{
    callback_destination to = callback_destination::chosen(destination);

    // Filled in by body and read once the loop has ended, both on the new
    // thread.
    auto ending = std::make_shared<std::function<void()>>();
    auto run = [body = std::move(body), ending]() {
        *ending = body();
    };
    auto hand_on = [ending, to = std::move(to)]() mutable {
        to.deliver(std::move(*ending));
    };
    auto started = storage::start_one_shot_thread(std::move(run), std::move(hand_on), time_source::steady());
    return started.transform([](std::shared_ptr<storage> store) {
        return thread{ std::move(store) };
    });
}

thread thread::main()
{
    // Asked on the main thread, this goes the long way round so the
    // thread's holder is put in place, the same reason runloop::main() does.
    if (on_main_thread()) {
        return current();
    }

    return thread{ *storage::main_thread_storage() };
}

thread thread::current()
{
    return thread{ storage::current_thread_storage() };
}

std::vector<thread> thread::all()
{
    auto stores = storage::all();

    std::vector<thread> result;
    result.reserve(stores.size());
    for (auto& store : stores) {
        result.emplace_back(thread{ std::move(store) });
    }

    return result;
}

thread::thread(const thread& other) = default;

thread::~thread() = default;

thread& thread::operator=(const thread& other) = default;

std::optional<runloop::task_id> thread::perform(std::function<void()> task)
{
    function_check::require(task, "thread::perform", "the task is empty");
    return _store->perform(std::move(task));
}

bool thread::cancel(const runloop::task_id& id)
{
    return _store->cancel(id);
}

void thread::quit()
{
    _store->quit();
}

bool thread::quit_requested() const
{
    return _store->quit_requested();
}

void thread::suspend()
{
    _store->suspend();
}

bool thread::resume()
{
    return _store->resume();
}

bool thread::is_suspended() const
{
    return _store->is_suspended();
}

void thread::wait_while_suspended()
{
    _store->wait_while_suspended();
}

void thread::join()
{
    _store->join();
}

bool thread::join_for(std::chrono::milliseconds timeout)
{
    return _store->join_for(timeout);
}

bool thread::running() const
{
    return _store->running();
}

bool thread::finished() const
{
    return _store->finished();
}

bool thread::is_current() const
{
    return _store->is_current();
}

std::optional<std::uint64_t> thread::native_id() const
{
    return _store->native_id();
}

bool thread::operator==(const thread& other) const noexcept
{
    return _store == other._store;
}

std::expected<thread, error> thread_access::start(std::shared_ptr<const time_source> source)
{
    return thread::storage::start_loop_thread(std::move(source)).transform([](std::shared_ptr<thread::storage> store) {
        return thread{ std::move(store) };
    });
}

std::expected<thread, error> thread_access::start(std::function<void()> body, std::shared_ptr<const time_source> source)
{
    return thread::storage::start_one_shot_thread(std::move(body), nullptr, std::move(source)).transform([](std::shared_ptr<thread::storage> store) {
        return thread{ std::move(store) };
    });
}

void thread_access::become_main() noexcept
{
    thread::storage::become_main();
}

void thread_access::hold_for_fork()
{
    thread::storage::hold_for_fork();
}

void thread_access::release_after_fork() noexcept
{
    thread::storage::release_after_fork();
}

void thread_access::renew_main_id() noexcept
{
    thread::storage::renew_main_id();
}

std::optional<runloop> thread_access::loop(const thread& which)
{
    return which._store->loop();
}

}  // namespace dross
