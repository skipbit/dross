#pragma once

#include "dross/thread/operation.h"

#include <any>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

namespace dross {

/**
 * @brief A task operation_queue::enqueue() takes: callable with no arguments,
 * copyable, and returning nothing or a value operation_result can give back.
 */
template <typename F>
concept operation_task_type = std::copy_constructible<std::decay_t<F>> && std::invocable<std::decay_t<F>&>
                              && operation_value_type<std::decay_t<std::invoke_result_t<std::decay_t<F>&>>>;

/**
 * @brief What a task given to operation_queue::enqueue() returns.
 */
template <operation_task_type F>
using operation_task_result_t = std::decay_t<std::invoke_result_t<std::decay_t<F>&>>;

/**
 * @brief A callback operation_queue::enqueue() takes with a task returning T:
 * copyable, and callable with a std::expected<T, error>.
 */
template <typename C, typename T>
concept operation_callback_type = std::copy_constructible<std::decay_t<C>> && std::invocable<std::decay_t<C>&, std::expected<T, error>>;

/**
 * @brief How a queue runs a task given to operation_queue::enqueue().
 *
 * Every member has a default, so a task given no options gets them all, and
 * one given some can name just those:
 * @code
 * void load();
 * void check();
 * void render();
 * void save();
 *
 * auto queue = dross::operation_queue::create(4);
 * if (queue) {
 *     auto loaded = queue->enqueue(load);
 *     auto checked = queue->enqueue(check);
 *
 *     auto rendered = queue->enqueue(render, { .priority = dross::operation_priority::high });
 *     auto saved = queue->enqueue(save, { .after = { *loaded, *checked } });
 * }
 * @endcode
 */
struct operation_options final {
    operation_priority priority{ operation_priority::normal };  ///< How soon it runs, next to the others waiting
    // NOLINTNEXTLINE(readability-redundant-member-init): keeps GCC quiet when a designated initializer leaves it out
    std::vector<operation_result> after{};  ///< Results of tasks on the same queue to return before it runs
};

/**
 * @brief Worker threads, up to a set number, that run submitted tasks, the
 * higher priority first and otherwise in the order they were submitted.
 *
 * Where runloop and thread aim work at one particular thread, a queue hands
 * it to whichever of its workers is free. main() is the exception: it runs
 * its tasks on the main thread, as described there, and what is said here of
 * workers does not apply to it. Each worker is a dross::thread
 * running its own run loop, so a task can use thread::current() and
 * runloop::current() as the way back to its worker, and install a timer on
 * it, the same as on any other thread dross started. current() is the way
 * back to the queue itself.
 *
 * Workers:
 * - A queue starts with no worker. It starts one when a task is ready to
 *   run and every worker it has is busy, until it has max_concurrency()
 *   of them, so no more tasks than that run at once
 * - A worker that has had nothing to do for about half a second ends. One
 *   with a task queued on its loop or a timer installed there stays
 * - When the system will not start a worker, the tasks wait for the
 *   workers the queue has; when it has none, enqueue() refuses the task
 * - The tasks wait in one list that every worker takes from. A worker takes
 *   the task of the highest operation_priority waiting, and of those, the
 *   one submitted first, so tasks of one priority start in the order they
 *   were submitted; with more than one worker, they may finish in any order
 *
 * Running after others:
 * - A task given results in operation_options::after starts only once
 *   every one of them has returned; until then it waits aside, and its
 *   priority orders it only from then on
 * - A result that has already returned by the time the task is submitted
 *   counts as returned
 * - Only a result from the same queue can be named, and only once its task
 *   has been accepted, so tasks cannot run after one another in a circle
 * - When one of them is cancelled, whether before the task is submitted or
 *   after, the task is cancelled too and never runs, and so is every task
 *   that runs after it in turn
 *
 * Handle semantics:
 * - An operation_queue is a handle to a queue, not the queue itself.
 *   Copying gives another handle to the same queue
 * - operator== asks whether two handles name the same queue
 * - There is no empty handle and no null state, so moving copies; a
 *   moved-from handle is still a usable handle naming the same queue
 *
 * Lifetime:
 * - When the last handle goes, the queue stops accepting tasks. Its
 *   workers run what is left, both the queue's tasks and what those tasks
 *   queued on their own worker's loop, and then end on their own; a worker
 *   with a timer installed on its loop ends after the timer has stopped
 * - A callback that thread::create() or enqueue() hands to the queue is
 *   taken and run even once the queue has stopped, as part of a task some
 *   queue accepted
 * - A task another thread queues on a worker's loop once the queue has
 *   stopped may not run, the same as one queued on any dross::thread whose
 *   loop is quitting
 * - The destructor never waits for that, even the last one
 * - thread::current().quit() from a task does not end its worker. A
 *   quit() from another thread may end an idle worker early, the same as
 *   one that has had nothing to do for long enough
 *
 * Waiting:
 * - wait_for() waits for the tasks already submitted to finish, while the
 *   queue goes on accepting more
 * - Called from a thread that runs the queue's tasks, one of its workers
 *   or, for main(), the main thread, it returns at once instead, since the
 *   task it is called from can never finish while it waits
 *
 * Thread safety:
 * - Every operation is free of data races when called from any thread,
 *   including from a task running on one of the queue's own workers or,
 *   for main(), on the main thread
 *
 * Exceptions:
 * - A task lets no exception out. One that does is a misuse: the queue
 *   writes a line to standard error, with what() for a std::exception, and
 *   stops the program, on a worker and on the main queue alike, the same as
 *   for a task given to thread::perform()
 *
 * @code
 * int expensive_work();
 * void show(int answer);
 *
 * auto queue = dross::operation_queue::create(4);
 * if (queue) {
 *     dross::runloop main_loop = dross::runloop::main();
 *     auto started = queue->enqueue([main_loop]() mutable {
 *         auto answer = expensive_work();
 *         std::ignore = main_loop.perform([answer]() { show(answer); });
 *     });
 *     if (!started) {
 *         show(expensive_work());
 *     }
 * }
 * @endcode
 */
class operation_queue final {  // NOLINT(cppcoreguidelines-special-member-functions): a handle has no empty state, so moving copies
public:
    /**
     * @brief Make a queue that runs at most max_concurrency tasks at once.
     * @param max_concurrency The most workers the queue has at once, at least
     * one
     * @return A handle to the new queue, or std::errc::invalid_argument when
     * max_concurrency is zero, or std::errc::not_enough_memory when there is
     * no memory to make it
     *
     * Starts no worker; the first task does.
     */
    [[nodiscard]] static std::expected<operation_queue, error> create(std::size_t max_concurrency);

    /**
     * @brief Get a handle to the main queue, whose tasks run on the main
     * thread.
     * @return A handle to the main queue, the same queue on every call
     *
     * Callable from any thread. The main queue runs its tasks one at a
     * time on runloop::main(), so they run only while the main thread runs
     * that loop. Each task runs as a task of its own on the loop, so the
     * loop's other work runs between them. A run of the loop from inside
     * one of its tasks does not start the next one.
     *
     * The main queue never stops: no handle going stops it. max_concurrency()
     * is 1. enqueue() refuses a task with operation_errc::queue_stopped once
     * the main thread has ended.
     *
     * runloop::clear() on the main thread's loop leaves the main queue's
     * tasks to run, as cancel() is what takes one off. While the queue has
     * tasks waiting, the loop holds the task that runs the next of them, so
     * it is not empty after a clear().
     */
    [[nodiscard]] static operation_queue main();

    /**
     * @brief Get a handle to the queue the calling thread runs tasks for.
     * @return The queue whose worker the caller is, the main queue on the
     * main thread, or std::nullopt on any other thread
     *
     * Callable from any thread. On a worker, everything that runs on its
     * loop gets the worker's queue, not only the queue's own tasks: so does
     * a task another thread queued there with thread::perform(), and a
     * timer's callback. Once the last handle to the queue has gone, its
     * workers get std::nullopt for what they still run, as a queue that has
     * stopped can be given no new handle.
     */
    [[nodiscard]] static std::optional<operation_queue> current();

    /**
     * @brief Copy constructor, giving another handle to the same queue.
     * @param other The handle to copy
     */
    operation_queue(const operation_queue& other);

    /**
     * @brief Destructor.
     *
     * Destroying the last handle stops the queue accepting tasks, without
     * waiting for its workers to end.
     */
    ~operation_queue();

    /**
     * @brief Copy assignment, naming the same queue as the source.
     * @param other The handle to copy
     * @return Reference to this handle
     */
    operation_queue& operator=(const operation_queue& other);

    /**
     * @brief Add a task for one of the workers to run, and get a handle to
     * what it returns.
     * @param task The task
     * @param options How to run it
     * @return The result, not yet filled in, or the reason the task was not
     * queued: operation_errc::empty_task for a null function pointer or an
     * empty std::function, operation_errc::invalid_priority for a priority
     * operation_priority does not name, operation_errc::foreign_dependency
     * when options.after names a result from another queue, or
     * operation_errc::queue_stopped when the queue has no worker and the
     * system will not start one
     *
     * The task is queued and this returns at once; it does not wait for the
     * task to run. The result is filled in when the task returns. A task
     * that lets an exception out stops the program, as the class's
     * "Exceptions" note says.
     */
    template <operation_task_type F>
    [[nodiscard]] std::expected<operation_result, error> enqueue(F&& task, const operation_options& options = {});

    /**
     * @brief As enqueue(task, options), and call callback with what task
     * returned once it has returned, or with operation_errc::cancelled when
     * it was cancelled before it started.
     * @param task The task
     * @param callback Called with what task returned, or with
     * operation_errc::cancelled when the task was cancelled before it
     * started
     * @param options How to run the task
     * @return What enqueue(task, options) returns, or
     * operation_errc::empty_task for an empty callback, as for an empty task
     *
     * callback is called only for a task the queue accepted, once its result
     * is filled in. It is queued on the calling thread's loop, or, when the
     * caller is a worker of a queue, on that queue, even once its last
     * handle has gone. The calling thread's loop runs it only while that
     * thread runs its loop, and drops it once that thread has ended. A
     * callback that lets an exception out stops the program, as a task does.
     *
     * @code
     * int expensive_work();
     * void show(int answer);
     *
     * // On the main thread, which runs its loop.
     * auto workers = dross::operation_queue::create(4);
     * if (workers) {
     *     std::ignore = workers->enqueue(expensive_work, [](std::expected<int, dross::error> answer) {
     *         if (answer) {
     *             show(*answer);  // back on the main thread
     *         }
     *     });
     * }
     * @endcode
     */
    template <operation_task_type F, typename C>
        requires operation_callback_type<C, operation_task_result_t<F>>
    [[nodiscard]] std::expected<operation_result, error> enqueue(F&& task, C&& callback, const operation_options& options = {});

    /**
     * @brief As enqueue(task, callback, options), with callback queued on
     * destination.
     * @param task The task
     * @param callback Called with what task returned, or with
     * operation_errc::cancelled when the task was cancelled before it
     * started
     * @param destination The queue callback runs on. callback runs there
     * even once the queue has stopped, as a queue runs what it accepted,
     * and is dropped only when the queue has no worker and the system will
     * not start one, as enqueue() then refuses a task with
     * operation_errc::queue_stopped
     * @param options How to run the task
     * @return What enqueue(task, callback, options) returns
     */
    template <operation_task_type F, typename C>
        requires operation_callback_type<C, operation_task_result_t<F>>
    [[nodiscard]] std::expected<operation_result, error> enqueue(F&& task, C&& callback, const operation_queue& destination, const operation_options& options = {});

    /**
     * @brief Take a task given to enqueue() off the queue before it starts.
     * @param id The id of the task's result
     * @return true when the task was still waiting and has been taken off
     *
     * A task taken off never runs. Its result counts as finished and reports
     * operation_errc::cancelled, whatever waits for it wakes, and wait_for()
     * no longer waits for it. Every task that runs after it is taken off the
     * same way, and every task that runs after those in turn. A task still
     * waiting for others to return counts as not started. Returns false,
     * and changes nothing, once the task has started or been cancelled, and
     * for an id from another queue. A task that has started is never
     * stopped.
     */
    [[nodiscard]] bool cancel(const operation_id& id);

    /**
     * @brief Stop starting tasks until resume().
     *
     * Tasks already running go on to their end, and enqueue() still accepts
     * tasks; none starts until the queue is resumed. Suspensions are
     * counted, so the queue starts tasks again only once resume() has been
     * called as many times as this.
     *
     * Only the queue's own tasks wait. Work queued straight onto a worker's
     * loop, and timers installed there, still run, and so does what the main
     * thread's loop runs besides the main queue's tasks.
     *
     * When the last handle goes while the queue is suspended, it is resumed,
     * so its workers run what is left as the class's "Lifetime" note says.
     */
    void suspend();

    /**
     * @brief Undo one suspend().
     * @return true when a suspend() was undone, false when none was left to
     * undo
     *
     * The queue starts tasks again once every suspend() has been undone.
     */
    [[nodiscard]] bool resume();

    /**
     * @brief Test whether a suspend() is left to undo.
     * @return true while suspend() has been called more times than resume()
     */
    [[nodiscard]] bool is_suspended() const;

    /**
     * @brief Wait for the tasks submitted so far to finish, for at most
     * timeout.
     * @param timeout How long to wait
     * @return true when every task submitted before this call has finished
     *
     * Tasks submitted after the call starts are not waited for. A timeout of
     * zero does not wait; it reports whether they have already finished.
     * Called from a thread that runs the queue's tasks, one of its workers
     * or, for main(), the main thread, this does not wait either, for the
     * same reason as thread::join().
     */
    [[nodiscard]] bool wait_for(std::chrono::milliseconds timeout);

    /**
     * @brief Get the most workers the queue has at once.
     * @return The count the queue was made with, not the number of workers
     * it has now
     */
    [[nodiscard]] std::size_t max_concurrency() const noexcept;

    /**
     * @brief Test whether two handles name the same queue.
     * @param other The handle to compare with
     * @return true when both name one queue
     */
    bool operator==(const operation_queue& other) const noexcept;

private:
    class storage;

    explicit operation_queue(std::shared_ptr<storage> store) noexcept;

    // A std::function of any signature. A class derived from one is not,
    // since std::function never takes such a class as empty either.
    template <typename F>
    struct is_std_function : std::false_type { };

    template <typename R, typename... Args>
    struct is_std_function<std::function<R(Args...)>> : std::true_type { };

    // Empty the way std::function takes a task as empty; a task of any other
    // type is never empty.
    template <typename F>
    static bool is_empty(const F& task) noexcept
    {
        if constexpr (std::is_function_v<std::remove_pointer_t<F>> || is_std_function<F>::value) {
            return (task == nullptr);
        } else {
            return false;
        }
    }

    // task wrapped for enqueue_any(): it returns what task returned, or an
    // empty std::any for a task that returns nothing.
    template <typename F>
    static std::function<std::any()> wrap(F&& task);

    // enqueue(task, callback, ...) with its checks, for a destination that
    // is null for the default one.
    template <typename F, typename C>
    std::expected<operation_result, error> enqueue_with(F&& task, C&& callback, const operation_queue* destination, const operation_options& options);

    // enqueue() without its type.
    std::expected<operation_result, error> enqueue_any(std::function<std::any()> task, const operation_options& options);

    // enqueue(task, callback, ...) without its types. callback is called on
    // destination, or on the default one when it is null, with the task's
    // result once it is filled in.
    std::expected<operation_result, error> enqueue_ending(std::function<std::any()> task,
                                                          std::function<void(const operation_result&)> callback,
                                                          const operation_queue* destination,
                                                          const operation_options& options);

    std::shared_ptr<storage> _store;

    friend class operation_queue_access;
};

template <operation_task_type F>
std::expected<operation_result, error> operation_queue::enqueue(F&& task, const operation_options& options)
{
    if (is_empty<std::decay_t<F>>(task)) {
        return std::unexpected(error{ operation_errc::empty_task });
    }
    return enqueue_any(wrap(std::forward<F>(task)), options);
}

template <operation_task_type F, typename C>
    requires operation_callback_type<C, operation_task_result_t<F>>
std::expected<operation_result, error> operation_queue::enqueue(F&& task, C&& callback, const operation_options& options)
{
    return enqueue_with(std::forward<F>(task), std::forward<C>(callback), nullptr, options);
}

template <operation_task_type F, typename C>
    requires operation_callback_type<C, operation_task_result_t<F>>
std::expected<operation_result, error> operation_queue::enqueue(F&& task, C&& callback, const operation_queue& destination, const operation_options& options)
{
    return enqueue_with(std::forward<F>(task), std::forward<C>(callback), &destination, options);
}

template <typename F>
std::function<std::any()> operation_queue::wrap(F&& task)
{
    using value_type = operation_task_result_t<F>;

    // Wrapped here, not in the library, so the value is put in on the same
    // side of a shared library boundary as get_as() takes it out.
    return [task = std::forward<F>(task)]() mutable {
        if constexpr (std::is_void_v<value_type>) {
            task();
            return std::any{};
        } else {
            return std::make_any<value_type>(task());
        }
    };
}

template <typename F, typename C>
std::expected<operation_result, error> operation_queue::enqueue_with(F&& task, C&& callback, const operation_queue* destination, const operation_options& options)
{
    using value_type = operation_task_result_t<F>;

    // Held as std::function, which is empty when made from an empty
    // std::function or a null pointer to a function.
    std::function<void(std::expected<value_type, error>)> back{ std::forward<C>(callback) };
    if (is_empty<std::decay_t<F>>(task) || (! back)) {
        return std::unexpected(error{ operation_errc::empty_task });
    }
    return enqueue_ending(wrap(std::forward<F>(task)), [back](const operation_result& result) {
        back(result.get_as<value_type>());
    }, destination, options);
}

}  // namespace dross
