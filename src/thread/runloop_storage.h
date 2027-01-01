#pragma once

#include "dross/thread/runloop.h"
#include "dross/thread/timer.h"
#include "dross/type/error.h"
#include "platform/poller.h"
#include "thread/io_watch.h"
#include "thread/io_watch_set.h"
#include "thread/main_thread.h"
#include "thread/time_source.h"
#include "thread/timer_schedule.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <expected>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

// The state behind a runloop handle, and the timer bookkeeping that shares
// its lock and condition variable. Given its own header, rather than living
// only in runloop.cpp, because timer.cpp and io_source.cpp need the
// complete type too: a timer or a source installs and removes itself here
// directly.
namespace dross {

// Hides a declaration from the library's exported symbol table, as
// poller.h does.
#if defined(__GNUC__) || defined(__clang__)
#define DROSS_RUNLOOP_STORAGE_HIDDEN __attribute__((visibility("hidden")))
#else
#define DROSS_RUNLOOP_STORAGE_HIDDEN
#endif

class DROSS_RUNLOOP_STORAGE_HIDDEN runloop::storage final {
public:
    // What a running call does on finding no task queued, no timer installed
    // and no descriptor watched: wait for more work, or finish the loop. See
    // next().
    enum class when_idle : std::uint8_t {
        wait,
        finish
    };

    explicit storage(std::shared_ptr<const time_source> source = time_source::steady());

    static std::shared_ptr<storage> main_loop();
    static std::shared_ptr<storage> for_current_thread();

    // Makes the calling thread's loop the main one, or, when it has none
    // yet, leaves the main one to be made anew. For the child of a fork()
    // made by a thread other than the main one, before it has another
    // thread.
    static void become_main() noexcept;

    // Holds the lock of the loop the child of a fork() made now goes on
    // with, if there is one, and that of making the main one, and lets them
    // go afterwards, in the parent and in the child.
    static void hold_for_fork();
    static void release_after_fork() noexcept;

    // Whether this is the calling thread's loop, without making the thread
    // a loop when it has none yet.
    bool is_current_thread_loop() const;

    // Returns the id of the queued task, or nothing when the task is empty
    // or the loop is finished.
    std::optional<std::uint64_t> enqueue(std::function<void()>&& task);

    // Takes the queued task with this id off the queue. False when no
    // queued task has it.
    bool cancel(std::uint64_t id);

    std::size_t run();
    bool run_one();
    std::size_t run_pending();
    std::size_t run_for(std::chrono::milliseconds timeout);

    // Runs the loop as run() does, or, given when_idle::finish, until
    // nothing is left (see next()), and then finishes it as its thread's
    // end does: it refuses tasks from then on and drops what quit() left.
    std::size_t run_to_end(when_idle idle);

    void quit();
    bool quit_requested() const;
    void suspend();
    bool resume();
    bool is_suspended() const;
    void wait_while_suspended();
    void clear();
    void finish();

    std::size_t pending_count() const;
    bool is_running() const;
    bool finished() const;

    // Whether a task, a timer's callback or a watch is running on this loop.
    bool running_work() const;

    // Whether nothing is left that could give this loop work, as
    // out_of_work_locked() says.
    [[nodiscard]] bool out_of_work() const;

    // Adds which to this loop's installed timers, due at first_deadline.
    // Returns false, without installing it, once this loop is finished.
    bool install_timer(std::shared_ptr<timer::storage> which, std::chrono::steady_clock::time_point first_deadline);

    // Drops which from this loop's installed timers, if it is still there.
    // A no-op, not an error, when it already fired (one-shot) or was
    // already removed.
    void remove_timer(const timer::storage* which);

    std::size_t timer_count() const;

    // Watches fd for which. Fails once this loop is finished, and as
    // io_watch_set::install() does.
    [[nodiscard]] std::expected<void, error> install_io_watch(const std::shared_ptr<io_watch>& which, int fd, poller::interest wanted);

    // Changes what which waits for on fd. Fails when it is not installed.
    [[nodiscard]] std::expected<void, error> change_io_watch(const io_watch* which, int fd, poller::interest wanted);

    // Drops which from this loop, if it is still there.
    void remove_io_watch(const io_watch* which, int fd);

    // The time as this loop's time_source counts it. Does not take _mutex.
    time_source::time_point now() const;

private:
    // The loop for_current_thread() has made for this thread, or nullptr
    // before it has made one and once the thread's teardown has begun.
    static const std::shared_ptr<storage>*& made_for_this_thread() noexcept;

    static main_thread_slot<storage>& main_slot() noexcept;

    // The main slot's pointer to the main thread's loop, which is made first
    // when the slot is empty.
    static const std::shared_ptr<storage>* kept_main_loop();

    // Held while the main thread's loop is made and kept.
    static std::mutex& main_making_mutex();

    // The loop whose lock this thread's hold_for_fork() has taken.
    static storage*& held_for_fork() noexcept;

    // Each task is behind a pointer, so moving it under _mutex runs none of
    // its own code, and what the move leaves behind holds nothing: a
    // std::function may copy a small task as it moves.
    using held_task = std::unique_ptr<std::function<void()>>;

    // Tracks how many running calls are nested on this loop, so a quit() is
    // consumed only by the outermost one and a run from inside a task leaves
    // the outer run's is_running() answer standing when it returns.
    class running_mark final {
    public:
        explicit running_mark(storage& owner);
        ~running_mark();

        running_mark(const running_mark& other) = delete;
        running_mark(running_mark&& other) = delete;
        running_mark& operator=(const running_mark& other) = delete;
        running_mark& operator=(running_mark&& other) = delete;

        [[nodiscard]] bool outermost() const noexcept;

    private:
        // Counts one more running call; true when it is the outermost.
        static bool enter(storage& owner);

        storage& _owner;
        bool _outermost;
    };

    // One pass of a running call over what is due: a boundary snapshot, the
    // timers already taken since it was taken, and the descriptors found
    // ready, once the pass has looked for them. run_until() and
    // run_one() each own one and pass it into next() by reference across
    // however many calls the pass lasts, so a timer already taken in this
    // pass is not taken again until the next one, even if it reschedules
    // itself immediately due again (a zero interval, say). That is what
    // stops one always-due timer from starving every other timer and the
    // task queue: see next()'s own comment.
    struct pass {
        std::chrono::steady_clock::time_point boundary;
        std::vector<std::uint64_t> handled;
        std::optional<std::vector<io_watch_set::ready_watch>> ready;
    };

    // A pass whose boundary is now.
    pass fresh_pass() const;

    // Takes the next task, due timer or ready descriptor for current_pass,
    // waiting until the deadline. Returns the work, or an empty pointer when
    // quit() was seen, which consumes the request only when consume_quit is
    // true, or when the deadline passed with nothing to run.
    //
    // Within current_pass, a due timer takes priority over a queued task,
    // and the earliest-due timer not yet taken this pass wins over any
    // other due timer, so an overdue one is not starved by one that keeps
    // rescheduling itself sooner. Then each watched descriptor that is ready
    // has its turn, once in the pass. Taking a task ends the pass: the
    // caller's next call starts a fresh one. Finding nothing due or queued
    // also ends it, since a fresh boundary may find what a stale one would
    // miss.
    //
    // With when_idle::finish, finding no task queued, no timer installed and
    // no descriptor watched marks the loop finished and returns an empty
    // pointer, even while the loop is suspended. With when_idle::wait, it
    // waits for more work instead. While suspended, it takes nothing and
    // waits for resume(), quit() or the deadline.
    held_task next(std::unique_lock<std::mutex>& lock,
                   std::chrono::steady_clock::time_point deadline,
                   bool consume_quit,
                   when_idle idle,
                   pass& current_pass);

    // While suspended: waits for resume(), quit() or the deadline. False
    // when next() should return nothing: the deadline has passed, or, with
    // when_idle::finish, no work is left and the loop is marked finished.
    [[nodiscard]] bool wait_while_suspended(std::unique_lock<std::mutex>& lock,
                                            std::chrono::steady_clock::time_point deadline,
                                            when_idle idle);

    // With nothing to take: waits until the earlier of deadline and the next
    // timer due, a watched descriptor being ready, or a wake. False only when
    // deadline has already passed; a timer already due is work for next() to
    // take.
    [[nodiscard]] bool wait_for_work(std::unique_lock<std::mutex>& lock, std::chrono::steady_clock::time_point deadline);

    // Runs one task, timer fire or watch call with the lock released, and
    // takes the lock back after. The captures go too, so their own code runs
    // outside the lock as well. Work that lets an exception out stops the
    // program.
    void run_released(std::unique_lock<std::mutex>& lock, held_task& work);

    std::size_t run_until(std::chrono::steady_clock::time_point deadline, when_idle idle);

    // Claims the next timer due at or before boundary and not yet in
    // handled, as timer_schedule::take_due() does, and returns a work item
    // that fires it with the lock released. Empty when none remain. Must
    // hold _mutex.
    held_task take_due_timer(std::chrono::steady_clock::time_point boundary, std::vector<std::uint64_t>& handled);

    // Claims the next descriptor of current_pass that is ready, looking for
    // them first if the pass has not, and returns a work item that calls its
    // watch with the lock released. Empty when none remain. Must hold _mutex.
    held_task take_ready_watch(pass& current_pass);

    // Whether nothing is left that could give this loop work, other than
    // another thread. Must hold _mutex.
    [[nodiscard]] bool out_of_work_locked() const;

    // Sleeps until deadline, kNoDeadline for none, or a wake: on the poller
    // once a descriptor has been watched, and on _wake until then. May
    // return early. Releases lock while it sleeps.
    void sleep(std::unique_lock<std::mutex>& lock, std::chrono::steady_clock::time_point deadline);

    // Ends a sleep on the poller. Must hold _mutex. A loop sleeps on the
    // poller or on _wake, so a change that brings work or asks the loop to
    // return calls this under the lock, and notifies _wake after releasing
    // it.
    void wake_poller() noexcept;

    // Set once, at construction, and never reassigned, so it is read without
    // _mutex.
    const std::shared_ptr<const time_source> _source;

    mutable std::mutex _mutex;
    std::condition_variable _wake;

    // A queued task, its place in the order tasks were posted, and the id
    // perform() handed out for it.
    struct queued final {
        std::uint64_t sequence;
        std::uint64_t id;
        held_task task;
    };

    std::deque<queued> _pending;
    timer_schedule<std::shared_ptr<timer::storage>> _timers;
    io_watch_set _watches;
    // Set while a sleep on the poller has not been woken yet, so a wake
    // makes its system call only when there is one to end.
    bool _asleep_on_poller{ false };
    std::uint64_t _next_sequence{ 0 };
    std::size_t _depth{ 0 };
    std::size_t _running_work{ 0 };
    std::size_t _suspended{ 0 };
    bool _quit{ false };
    bool _finished{ false };
};

#undef DROSS_RUNLOOP_STORAGE_HIDDEN

}  // namespace dross
