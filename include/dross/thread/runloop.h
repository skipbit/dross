#pragma once

#include <chrono>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <ostream>

namespace dross {

class io_source;
class timer;

/**
 * @brief A queue of tasks belonging to one thread, which that thread runs.
 *
 * A run loop holds tasks and runs them on the thread it belongs to. Any
 * thread may add a task; only the owning thread runs them. That is what lets
 * work be aimed at a particular thread, and what lets a result be handed
 * back to the thread it came from.
 *
 * Every thread has one run loop, reached through runloop::current(). The main
 * thread's is also reachable from anywhere through runloop::main(), so a
 * worker can post to it without being handed a copy first.
 *
 * Timers (see dross::timer) and watched file descriptors (see
 * dross::io_source) install onto a loop the same way tasks are queued onto
 * it, and are the loop's other sources of work: waiting stops at whichever
 * comes first, a queued task, an installed timer becoming due, a watched
 * descriptor becoming ready, or quit(). Due timers and ready descriptors
 * come before a queued task; see run()'s own doc comment.
 *
 * Handle semantics:
 * - A runloop is a handle to a loop, not the loop itself. Copying gives
 *   another handle to the same loop
 * - operator== asks whether two handles name the same loop
 * - There is no empty handle and no null state. A handle keeps its loop
 *   alive, so posting to a loop whose thread has ended is well defined and
 *   returns no id rather than reaching into freed memory
 * - Moving copies. The cost is one atomic increment, and it means a
 *   moved-from handle is still a usable handle
 *
 * Thread safety:
 * - Every operation is free of data races when called from any thread
 * - The running operations (run, run_one, run_pending, run_for) are for the
 *   thread the loop belongs to; a run already in progress on a loop whose
 *   owning thread has ended is not woken and keeps waiting
 *
 * Cleanup:
 * - When the thread that installed this loop's own bookkeeping ends, its
 *   queued tasks, installed timers and io_sources are dropped, so captures
 *   held by any are released on that same thread. This happens only for a
 *   thread that installed its own bookkeeping, which for the main thread
 *   means one that has called runloop::current() or runloop::main() itself; see
 *   runloop::main()'s own doc comment for what that leaves unhandled
 *
 * In the child of a fork():
 * - The thread that called fork() is the child's main thread, whichever it
 *   was in the parent, and keeps the loop it had, which is runloop::main()
 *   there. When it was not the parent's main thread, a handle taken from
 *   runloop::main() before the fork names a loop nothing runs in the child
 * - The parent's other threads are not in the child, so nothing runs their
 *   loops, and an operation_queue made before the fork may have no worker
 * - The loop and the dross::thread of the thread that forked can be used
 *   there whatever the parent's other threads were doing. Anything else
 *   another thread was using at the fork, such as an operation_queue, may
 *   be left locked, and a call on it then never returns
 * - None of this is sure when the fork happens just as the process uses a
 *   run loop, a thread or a queue for the first time
 * - Do not run a loop there that an io_source was installed on before the
 *   fork: what it waits on is shared with the parent, or is gone
 * - A child made without fork()'s handlers, as by _Fork() or clone(), is
 *   not told apart from its parent
 *
 * Calling fork():
 * - Not from a signal handler: the signal may have interrupted the thread in
 *   a call on its loop, and fork() then never returns. Where the system has
 *   _Fork(), the handler can call that, and the child exec without using a
 *   run loop, a thread or a queue
 * - The library registers handlers with pthread_atfork() as it is loaded. A
 *   handler the program registered before that, as when it loads the library
 *   with dlopen(), must neither use a run loop, a thread or a queue, nor take
 *   a lock another thread holds while it uses one: fork() may never return
 *
 * Exceptions:
 * - A task, or the callback of a timer or an io_source, lets no exception
 *   out. One that does is a misuse: the loop writes a line to standard error, with what() for a
 *   std::exception, and stops the program
 * - A task that calls pthread_exit(), or runs on a thread that is
 *   cancelled, is not supported: the program stops the same way
 *
 * Misuse:
 * - An empty task given to perform() stops the program
 *
 * @code
 * #include <thread>
 * #include <tuple>
 *
 * int expensive_work();
 * void show(int answer);
 *
 * // On a worker, handing a result back to the main thread.
 * dross::runloop main_loop = dross::runloop::main();
 *
 * std::thread worker{[main_loop]() mutable {
 *     auto answer = expensive_work();
 *     std::ignore = main_loop.perform([answer]() { show(answer); });
 * }};
 *
 * dross::runloop::main().run();  // runs show(answer) here, until quit()
 * worker.join();
 * @endcode
 */
class runloop final {  // NOLINT(cppcoreguidelines-special-member-functions): a handle has no empty state, so moving copies
public:
    /**
     * @brief Names one task perform() has queued, unique within the process.
     *
     * Only perform() makes one. Ids from different loops never compare
     * equal, and an id compares less than every id made after it. On one
     * loop, tasks run in the order of their ids.
     */
    class task_id final {
    public:
        /**
         * @brief Test whether two ids name the same task.
         * @param other The id to compare with
         * @return true when both name one task
         */
        bool operator==(const task_id& other) const noexcept;

        /**
         * @brief Order two ids by when they were made.
         * @param other The id to compare with
         * @return The order, earlier first
         */
        std::strong_ordering operator<=>(const task_id& other) const noexcept;

    private:
        explicit task_id(std::uint64_t value) noexcept;

        std::uint64_t _value;

        friend class runloop;
        friend struct std::hash<task_id>;
        friend std::ostream& operator<<(std::ostream& os, const task_id& id);
    };

    /**
     * @brief Get a handle to the main thread's run loop.
     * @return A handle to the loop belonging to the main thread
     *
     * Callable from any thread, which is what makes it the way back: a
     * worker posts to this loop and the main thread runs the task.
     *
     * The main thread is the one the process started on, as the system
     * reports it, so which thread loaded the library does not come into it.
     * In the child of a fork() it is the thread that forked.
     *
     * Marking this loop finished, and releasing its queued tasks, installed
     * timers and io_sources, happens through the main thread's own bookkeeping,
     * which only the main thread can install for itself. A process whose
     * main thread never calls runloop::current() or runloop::main() leaves
     * this loop never marked finished, its queued tasks never released, and
     * any timer or io_source installed on it from elsewhere sitting
     * uncleaned, even after the process has exited; see runloop's own
     * "Cleanup" doc note. Nothing here calls such a one either, since that
     * still requires something to run the loop.
     */
    [[nodiscard]] static runloop main();

    /**
     * @brief Get a handle to the calling thread's run loop.
     * @return A handle to the loop belonging to this thread
     *
     * The loop is created on first use and belongs to the thread for as long
     * as the thread runs, whether or not dross started that thread. When the
     * thread ends, perform() on a handle to its loop returns no id.
     *
     * Defined even when called from a thread-local destructor that runs
     * after this thread's own bookkeeping has already been torn down, such
     * as a user's own thread-local destructor running after this library's
     * when the user's was constructed first: it then returns a handle to a
     * shared, already-finished loop, the same one every such call gets,
     * rather than reaching into the destroyed one.
     */
    [[nodiscard]] static runloop current();

    /**
     * @brief Copy constructor, giving another handle to the same loop.
     * @param other The handle to copy
     */
    runloop(const runloop& other);

    /**
     * @brief Destructor.
     *
     * Destroying a handle does not stop the loop or discard its tasks.
     */
    ~runloop();

    /**
     * @brief Copy assignment, naming the same loop as the source.
     * @param other The handle to copy
     * @return Reference to this handle
     */
    runloop& operator=(const runloop& other);

    /**
     * @brief Add a task for the owning thread to run.
     * @param task The task, not empty
     * @return The id cancel() takes the task off with, once it was queued
     *
     * The task is queued and this returns at once; it does not wait for the
     * task to run. Tasks run in the order they were added.
     *
     * Returns no id once the owning thread has ended, as the task can then
     * never run.
     *
     * A loop that is merely not running at the moment still accepts tasks,
     * because it may run later.
     */
    [[nodiscard]] std::optional<task_id> perform(std::function<void()> task);

    /**
     * @brief Refuses nullptr, which is an empty task.
     */
    std::optional<task_id> perform(std::nullptr_t) = delete;

    /**
     * @brief Take a task perform() queued off the loop before it starts.
     * @param id The id perform() returned for the task
     * @return true when the task was taken off and will never run
     *
     * Returns false once the task has started, or is no longer queued: it
     * was taken off already, clear() discarded it, or the loop's thread
     * ended and dropped it. Also false for an id from another loop.
     *
     * What the task captured is released on the thread that calls this.
     */
    [[nodiscard]] bool cancel(const task_id& id);

    /**
     * @brief Run tasks, due timers and ready io_sources until quit() is
     * requested.
     * @return The number of tasks run, timer fires and io_source calls
     *
     * Waits when nothing is ready: no task is queued, no installed timer
     * has reached its deadline and no watched descriptor is ready. The wait
     * ends at whichever comes first, a task being queued, a timer becoming
     * due, a descriptor becoming ready, or quit(). On a loop that has
     * watched a descriptor, a timer may fire up to a millisecond later than
     * on one that has not.
     *
     * Work is taken in passes. Within one pass, every timer already due
     * when the pass began fires once, earliest deadline first, before a
     * queued task runs; a timer that becomes due again before the pass
     * ends, such as one with a zero interval, does not get a second turn
     * until the next pass. Then each io_source whose descriptor is ready is
     * called once, the one that has waited longest first. Taking a task ends
     * the pass; the next one starts fresh. This is what stops a timer that
     * is always due, or a descriptor that is always ready, from starving the
     * others and the queue. One pass finds at most 64 ready descriptors, and
     * a later pass finds the rest.
     *
     * Returns once quit() is seen; tasks still queued stay queued. The
     * request is cleared by the outermost running call, so a run started
     * from inside a task stops but leaves the request standing for the run
     * it was started from.
     */
    std::size_t run();

    /**
     * @brief Run one task, due timer or ready io_source, waiting for one if
     * none is ready.
     * @return true when a task ran, a timer fired or an io_source was
     * called, false when quit() is seen
     *
     * A pending quit() ends this at once, even with a task already queued
     * or a timer already due; that task or timer stays for next time.
     * Clearing the request follows the same rule as run().
     *
     * Each call is a pass of its own, so calls to this alone never reach a
     * queued task while a timer is always due or a descriptor always ready.
     */
    bool run_one();

    /**
     * @brief Run the tasks queued, the timers due and the io_sources ready,
     * without waiting.
     * @return The number of tasks run, timer fires and io_source calls
     *
     * Only what was already queued or already due when the call started is
     * run, so a task that adds another, or a timer whose fire reschedules
     * it, does not keep this call going. This is the timer analogue of "the
     * tasks already queued": a due timer fires once here, a repeating one
     * is not chased through every interval it missed while nothing ran it.
     * An io_source whose descriptor is ready is likewise called once.
     * A pending quit() request neither stops this call nor is consumed by
     * it. A suspended loop runs nothing here, and a suspend() from a task
     * this call runs leaves the rest for after resume().
     */
    std::size_t run_pending();

    /**
     * @brief Run tasks, due timers and ready io_sources until the timeout
     * passes or quit() is requested.
     * @param timeout How long to keep running
     * @return The number of tasks run, timer fires and io_source calls
     *
     * Work is taken in passes the same way run() takes it; see its own doc
     * comment. A timeout of zero runs nothing already due and returns at
     * once.
     */
    std::size_t run_for(std::chrono::milliseconds timeout);

    /**
     * @brief Ask the running call to return.
     *
     * Stops the loop; it does not discard the queue. The request stays until
     * the outermost running call sees it, so quitting a loop that is not
     * running yet ends its next run() rather than being lost. Use clear()
     * to drop the tasks.
     */
    void quit();

    /**
     * @brief Test whether quit() has been requested and not yet seen.
     * @return true from quit() until the outermost running call sees it
     *
     * Lets a task that runs long notice that its loop is being stopped and
     * return early. Once the outermost running call has seen the request,
     * this is false again.
     */
    [[nodiscard]] bool quit_requested() const;

    /**
     * @brief Stop running tasks, firing timers and calling io_sources until
     * resume().
     *
     * Takes effect once the task the loop is running returns; a task is
     * never stopped partway, except where it calls wait_while_suspended().
     * While suspended, a running call sleeps without using the processor,
     * except run_pending(), which returns at once with nothing run. Tasks
     * can still be queued, and timers that come due wait: each fires once
     * after resume(), however many times it came due meanwhile. An io_source
     * is called after resume() if its descriptor is still ready then.
     *
     * Suspensions are counted, so the loop runs again only once resume() has
     * been called as many times as this. quit() still stops a suspended loop.
     */
    void suspend();

    /**
     * @brief Undo one suspend().
     * @return true when a suspend() was undone, false when none was left to
     * undo
     *
     * The loop runs again once every suspend() has been undone.
     */
    [[nodiscard]] bool resume();

    /**
     * @brief Test whether a suspend() is left to undo.
     * @return true while suspend() has been called more times than resume()
     */
    [[nodiscard]] bool is_suspended() const;

    /**
     * @brief Sleep while this loop is suspended.
     *
     * Lets a task that runs long, such as the body of thread::create(body),
     * stop at points of its own choosing: called from the task, it returns
     * at once unless the loop is suspended, and otherwise returns once it is
     * resumed or quit() is requested. A task that may be quit tells the two
     * apart with quit_requested(). Called from any thread but the loop's
     * own, it returns at once.
     */
    void wait_while_suspended();

    /**
     * @brief Discard every queued task.
     *
     * Tasks already running are unaffected. The tasks of
     * operation_queue::main() are not among those discarded; see its own
     * doc comment.
     */
    void clear();

    /**
     * @brief Count the queued tasks.
     * @return The number of tasks waiting to run
     */
    [[nodiscard]] std::size_t pending_count() const;

    /**
     * @brief Test whether any task is queued.
     * @return true when nothing is waiting to run
     *
     * Speaks only of the task queue: a loop with no queued tasks can still
     * have work ahead of it in the form of installed timers, which
     * timer_count() counts, and io_sources.
     */
    [[nodiscard]] bool empty() const;

    /**
     * @brief Count the timers currently installed on this loop.
     * @return The number of timers in this loop's own bookkeeping
     *
     * This is the public way to observe that a timer::repeating() or
     * timer::once() call reached this loop. Can differ from a timer's own
     * valid(): a one-shot is dropped from this count before its callback
     * runs, while its valid() does not become false until after that
     * callback returns.
     */
    [[nodiscard]] std::size_t timer_count() const;

    /**
     * @brief Test whether a running call is active on this loop.
     * @return true from inside a task, and while run() waits for one
     */
    [[nodiscard]] bool is_running() const;

    /**
     * @brief Test whether two handles name the same loop.
     * @param other The handle to compare with
     * @return true when both name one loop
     */
    bool operator==(const runloop& other) const noexcept;

private:
    class storage;

    explicit runloop(std::shared_ptr<storage> store) noexcept;

    std::shared_ptr<storage> _store;

    friend class io_source;
    friend class timer;
    friend class runloop_access;
};

/**
 * @brief Write an id, as a number, for a log.
 * @param os The stream
 * @param id The id
 * @return os
 */
std::ostream& operator<<(std::ostream& os, const runloop::task_id& id);

}  // namespace dross

template <>
struct std::hash<dross::runloop::task_id> {
    std::size_t operator()(const dross::runloop::task_id& id) const noexcept;
};
