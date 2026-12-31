#include "dross/thread/operation_queue.h"

#include "dross/thread/operation.h"
#include "dross/thread/runloop.h"
#include "dross/thread/thread.h"
#include "dross/type/error.h"
#include "misuse.h"
#include "thread/callback_destination.h"
#include "thread/deadline.h"
#include "thread/main_thread.h"
#include "thread/operation_access.h"
#include "thread/operation_queue_access.h"
#include "thread/runloop_access.h"
#include "thread/thread_access.h"
#include "thread/time_source.h"

#include <algorithm>
#include <any>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <ranges>
#include <set>
#include <system_error>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace dross {

namespace {

// Whether priority is one of the values operation_priority names, which a
// cast from an integer need not be.
bool names_a_priority(operation_priority priority)
{
    return (static_cast<std::size_t>(priority) <= static_cast<std::size_t>(operation_priority::high));
}

// A number no other queue in this process has, for its results to carry.
std::uint64_t next_queue_number() noexcept
{
    static std::atomic<std::uint64_t> last{ 0 };
    return last.fetch_add(1, std::memory_order_relaxed) + 1;
}

// The queue whose worker the calling thread is, set as the worker starts.
// It expires with the queue's last handle. Read it with this_workers_queue().
operation_queue_access::weak_queue& this_workers_queue_place()
{
    thread_local operation_queue_access::weak_queue queue;
    return queue;
}

// Where the calling thread's callbacks go when it is a worker, set as the
// worker starts and cleared as it leaves. Unlike this_workers_queue(), it
// stays good after the queue's last handle has gone. Read it with
// this_workers_callback_sink().
std::function<void(std::function<void()>)>& this_workers_callback_sink_place()
{
    thread_local std::function<void(std::function<void()>)> sink;
    return sink;
}

// What the two places above hold, or nothing on the main thread. A worker that
// forks is the main thread of the child and no worker there, while what it set
// stays in them.
operation_queue_access::weak_queue this_workers_queue()
{
    if (on_main_thread()) {
        return {};
    }
    return this_workers_queue_place();
}

std::function<void(std::function<void()>)> this_workers_callback_sink()
{
    if (on_main_thread()) {
        return {};
    }
    return this_workers_callback_sink_place();
}

// What runs a queue's tasks shares with the queue's handles: the tasks
// waiting to run, the ones running, and what runs them. What runs them holds
// it, not the handles' storage, so the handles going does not take it from a
// task still running. How the tasks run is up to the class derived from it,
// which takes them with take() and runs each with run_and_report().
class backlog : public std::enable_shared_from_this<backlog> {
public:
    backlog(const backlog& other) = delete;
    backlog(backlog&& other) = delete;
    backlog& operator=(const backlog& other) = delete;
    backlog& operator=(backlog&& other) = delete;

    virtual ~backlog() = default;

    // Called with a task's result once it has been filled in or cancelled.
    using ending = std::function<void(const operation_result&)>;

    // Calls ended, unless it is empty, with a result that is final. Called
    // with no lock of the queue held, so ended may queue work on this same
    // queue.
    static void report(const ending& ended, const operation_result& result)
    {
        if (ended) {
            ended(result);
        }
    }

    // Queues task for the workers, with a result its return value fills
    // in, and ended, unless it is empty, to call once that result is final.
    // The task is wrapped before _mutex is taken, and a task not accepted,
    // or cancelled as it is accepted, is destroyed after it is released.
    // The result is made under _mutex, so within one queue ids follow the
    // order tasks are accepted in, and a task not accepted takes none.
    std::expected<operation_result, error> enqueue(std::function<std::any()> task, const operation_options& options, ending ended)
    {
        if (! names_a_priority(options.priority)) {
            stop_for_misuse("operation_queue::enqueue", "the priority is not one operation_priority names");
        }
        if (! all_from_here(options.after)) {
            stop_for_misuse("operation_queue::enqueue", "a result to run after is from another queue");
        }
        auto held = std::make_unique<std::function<std::any()>>(std::move(task));
        std::optional<operation_result> result;
        bool cancelled = false;
        {
            const std::lock_guard<std::mutex> guard{ _mutex };
            if (! _accepting) {
                return std::unexpected(error(operation_errc::queue_stopped));
            }
            // A task cancelled as it is accepted never runs, so it needs
            // nothing to run it.
            cancelled = any_cancelled(options.after);
            if ((! cancelled) && (! able_to_run())) {
                return std::unexpected(error(operation_errc::queue_stopped));
            }
            result = operation_access::make(_source, _number);
            if (! cancelled) {
                queue(options, *result, std::move(held), std::move(ended));
                return *result;
            }
            operation_access::cancel(*result);
        }
        report(ended, *result);
        return *result;
    }

    // Queues callback, the callback of a task some queue accepted, to run
    // as a task does. It is taken even once this queue has stopped, as a
    // queue runs what it accepted to its end, and is dropped only when
    // nothing can run it: when enqueue() would refuse a task as
    // queue_stopped on a queue still accepting. Like a task not accepted,
    // one dropped is destroyed after _mutex is released.
    void enqueue_callback(std::function<void()> callback)
    {
        auto held = std::make_unique<std::function<std::any()>>([callback = std::move(callback)]() {
            callback();
            return std::any{};
        });
        const std::lock_guard<std::mutex> guard{ _mutex };
        if (! able_to_run()) {
            return;
        }
        queue(operation_options{}, operation_access::make(_source, _number), std::move(held), nullptr);
    }

    // Takes the task whose result has id off the queue, whether it is ready
    // to run or still waiting for what it runs after, and marks its result
    // cancelled; then does the same for every task that runs after it, and
    // after those in turn. The results are marked under _mutex, so a
    // wait_for() that sees the tasks gone also sees their results finished.
    // The tasks themselves are destroyed only once _mutex is released, as
    // take() leaves a task it hands out, since what they captured may use
    // the queue as they go.
    bool cancel(const operation_id& id)
    {
        std::vector<entry> removed;
        {
            const std::lock_guard<std::mutex> guard{ _mutex };
            std::optional<entry> found = take_out(id);
            if (! found) {
                return false;
            }
            removed.push_back(std::move(*found));
            for (std::size_t i = 0; i < removed.size(); ++i) {
                _unfinished.erase(removed[i].order);
                operation_access::cancel(removed[i].result);
                for (entry& after : take_dependents(removed[i].result.id())) {
                    removed.push_back(std::move(after));
                }
            }
        }
        _settled.notify_all();
        for (const entry& each : removed) {
            report(each.ended, each.result);
        }
        return true;
    }

    // Stops accepting tasks. A suspended queue is resumed first, while it
    // is still accepting, so workers start for what is left: once the last
    // handle has gone, nothing could resume it.
    void stop()
    {
        const std::lock_guard<std::mutex> guard{ _mutex };
        if (_suspended > 0) {
            _suspended = 0;
            if (has_ready()) {
                became_ready();
            }
        }
        _accepting = false;
        stopped();
    }

    void suspend()
    {
        const std::lock_guard<std::mutex> guard{ _mutex };
        ++_suspended;
    }

    // Once every suspend() has been undone, hands what is ready to the
    // workers, as a task becoming ready does.
    bool resume()
    {
        const std::lock_guard<std::mutex> guard{ _mutex };
        if (_suspended == 0) {
            return false;
        }
        --_suspended;
        if ((_suspended == 0) && has_ready()) {
            became_ready();
        }
        return true;
    }

    bool is_suspended() const
    {
        const std::lock_guard<std::mutex> guard{ _mutex };
        return (_suspended > 0);
    }

    std::size_t max_concurrency() const noexcept
    {
        return _max_concurrency;
    }

    // Waits until every task accepted before the call has finished, or
    // until timeout has passed. Called from a thread that runs the queue's
    // tasks, it only reports whether they have, since the task it is called
    // from cannot finish while it waits.
    bool wait_for(std::chrono::milliseconds timeout)
    {
        std::unique_lock<std::mutex> lock{ _mutex };
        const std::uint64_t target = _accepted;
        const auto settled = [this, target]() {
            return (_unfinished.empty() || (*_unfinished.begin() >= target));
        };
        const bool wait = (! runs_on_this_thread());
        if ((! wait) || (timeout <= std::chrono::milliseconds::zero())) {
            return settled();
        }

        const auto deadline = deadline::after(_source->now(), timeout);
        while ((! settled()) && (_source->now() < deadline)) {
            _source->wait_until(lock, _settled, deadline);
        }
        return settled();
    }

protected:
    backlog(std::size_t max_concurrency, std::shared_ptr<const time_source> source)
        : _source{ std::move(source) }
        , _number{ next_queue_number() }
        , _max_concurrency{ max_concurrency }
    {
    }

    // A task in the list, with its place in the order tasks were accepted
    // and the result it fills in. The task is behind a pointer, so moving an
    // entry under _mutex runs none of the task's own code, and what the move
    // leaves behind holds nothing: a std::function may copy a small task as
    // it moves.
    struct entry final {
        std::uint64_t order;
        operation_result result;
        std::unique_ptr<std::function<std::any()>> call;
        ending ended;
    };

    // A task that runs after others, with how many of them have not
    // returned yet.
    struct waiting final {
        entry task;
        operation_priority priority;
        std::size_t remaining;
    };

    // The first task of the highest priority waiting, or none once every
    // list is empty or while the queue is suspended. Called with _mutex
    // held.
    std::optional<entry> take()
    {
        if (_suspended > 0) {
            return std::nullopt;
        }
        for (auto& tasks : std::views::reverse(_tasks)) {
            if (! tasks.empty()) {
                entry next = std::move(tasks.front());
                tasks.pop_front();
                return next;
            }
        }
        return std::nullopt;
    }

    // Whether a task is waiting in one of the lists. Called with _mutex
    // held.
    bool has_ready() const
    {
        return std::any_of(_tasks.begin(), _tasks.end(), [](const auto& tasks) {
            return (! tasks.empty());
        });
    }

    // Runs a task take() handed out, fills in its result, and reports it
    // with done(). Called without _mutex held, as done() takes it. A task
    // that lets an exception out is a misuse, and the program stops; only
    // the task's own call counts as that.
    void run_and_report(const entry& task)
    {
        std::any value;
        try {
            value = (*task.call)();
        } catch (const std::exception& thrown) {
            stop_for_misuse("operation_queue", "a task let an exception out", thrown.what());
        } catch (...) {
            stop_for_misuse("operation_queue", "a task let an exception out");
        }
        operation_access::finish(task.result, std::move(value));
        report(task.ended, task.result);
        done(task);
    }

    // How the queue reads the time and waits.
    const std::shared_ptr<const time_source>& source() const noexcept
    {
        return _source;
    }

    // Whether the queue still accepts tasks. Called with _mutex held.
    bool accepting() const noexcept
    {
        return _accepting;
    }

    // Whether a suspend() is left to undo. Called with _mutex held.
    bool suspended() const noexcept
    {
        return (_suspended > 0);
    }

    // Each of these is called with _mutex held.
    // Whether a task accepted now will run; makes it so if it can.
    virtual bool able_to_run() = 0;
    // A task has been added to the list of its priority.
    virtual void became_ready() = 0;
    // The queue has stopped accepting tasks.
    virtual void stopped() = 0;
    virtual bool runs_on_this_thread() const = 0;

    mutable std::mutex _mutex;

private:
    // Marks a task finished and counts it off every task that runs after
    // it; those it was the last for become ready.
    void done(const entry& finished)
    {
        {
            const std::lock_guard<std::mutex> guard{ _mutex };
            _unfinished.erase(finished.order);
            for (const std::uint64_t order : take_dependent_orders(finished.result.id())) {
                const auto found = _waiting.find(order);
                // Gone once cancelled.
                if ((found != _waiting.end()) && (--found->second.remaining == 0)) {
                    waiting ready = std::move(found->second);
                    _waiting.erase(found);
                    make_ready(std::move(ready.task), ready.priority);
                }
            }
        }
        _settled.notify_all();
    }

    // Whether every result in after was made by this queue.
    bool all_from_here(const std::vector<operation_result>& after) const
    {
        return std::all_of(after.begin(), after.end(), [this](const operation_result& before) {
            return (operation_access::queue_of(before) == _number);
        });
    }

    // Whether a result in after was cancelled, so a task to run after it
    // never runs. Called with _mutex held, under which cancel() marks a
    // result.
    static bool any_cancelled(const std::vector<operation_result>& after)
    {
        return std::any_of(after.begin(), after.end(), [](const operation_result& before) {
            return operation_access::is_cancelled(before);
        });
    }

    // Accepts a task. One that runs after results not yet finished waits
    // aside until they have all returned; any other goes straight to the
    // list of its priority. Takes options by reference, so the results in
    // it, which may be the last handles to them, go only once the caller
    // has released _mutex. Called with _mutex held.
    void queue(const operation_options& options, const operation_result& result, std::unique_ptr<std::function<std::any()>> call, ending ended)
    {
        const std::uint64_t order = _accepted++;
        _unfinished.insert(order);
        _dependents.try_emplace(result.id());
        entry accepted{ order, result, std::move(call), std::move(ended) };

        // A result still in _dependents has not finished; any other that
        // got past any_cancelled() has returned, and is already met. A
        // result named more than once in options.after is counted each
        // time, and done() counts it off each time too.
        std::size_t remaining = 0;
        for (const operation_result& before : options.after) {
            const auto found = _dependents.find(before.id());
            if (found != _dependents.end()) {
                found->second.push_back(order);
                ++remaining;
            }
        }
        if (remaining > 0) {
            _waiting.emplace(order, waiting{ std::move(accepted), options.priority, remaining });
        } else {
            make_ready(std::move(accepted), options.priority);
        }
    }

    // Adds a task to the list of its priority. Called with _mutex held.
    void make_ready(entry task, operation_priority priority)
    {
        _tasks[static_cast<std::size_t>(priority)].push_back(std::move(task));
        if (_suspended == 0) {
            became_ready();
        }
    }

    // The task whose result has id, taken off its list or out of those
    // waiting, or none when neither has it. Called with _mutex held.
    std::optional<entry> take_out(const operation_id& id)
    {
        for (auto& tasks : _tasks) {
            const auto found = std::find_if(tasks.begin(), tasks.end(), [&id](const entry& ready) {
                return (ready.result.id() == id);
            });
            if (found != tasks.end()) {
                entry task = std::move(*found);
                tasks.erase(found);
                return task;
            }
        }
        const auto found = std::find_if(_waiting.begin(), _waiting.end(), [&id](const auto& aside) {
            return (aside.second.task.result.id() == id);
        });
        if (found == _waiting.end()) {
            return std::nullopt;
        }
        entry task = std::move(found->second.task);
        _waiting.erase(found);
        return task;
    }

    // Takes the order of every task waiting to run after the one whose
    // result has id out of _dependents; none once it has gone. Called with
    // _mutex held.
    std::vector<std::uint64_t> take_dependent_orders(const operation_id& id)
    {
        auto node = _dependents.extract(id);
        return node ? std::move(node.mapped()) : std::vector<std::uint64_t>{};
    }

    // Takes every task still waiting to run after the one whose result has
    // id out of those waiting. Called with _mutex held.
    std::vector<entry> take_dependents(const operation_id& id)
    {
        std::vector<entry> taken;
        for (const std::uint64_t order : take_dependent_orders(id)) {
            const auto found = _waiting.find(order);
            if (found != _waiting.end()) {
                taken.push_back(std::move(found->second.task));
                _waiting.erase(found);
            }
        }
        return taken;
    }

    // Set once, at construction, and never reassigned, so they are read
    // without _mutex.
    const std::shared_ptr<const time_source> _source;
    const std::uint64_t _number;
    const std::size_t _max_concurrency;

    bool _accepting{ true };
    std::size_t _suspended{ 0 };
    std::condition_variable _settled;
    // One list per operation_priority, indexed by its value so the lowest
    // comes first, each in the order its tasks were accepted.
    static_assert(static_cast<std::size_t>(operation_priority::low) == 0);
    static_assert(static_cast<std::size_t>(operation_priority::normal) == 1);
    static_assert(static_cast<std::size_t>(operation_priority::high) == 2);
    std::array<std::deque<entry>, static_cast<std::size_t>(operation_priority::high) + 1> _tasks;
    std::uint64_t _accepted{ 0 };
    // The order of every task accepted and not yet finished or cancelled,
    // waiting or running, so wait_for() needs only the first.
    std::set<std::uint64_t> _unfinished;
    // Every task that has not finished, by the id of its result, with the
    // order of each task waiting to run after it.
    std::unordered_map<operation_id, std::vector<std::uint64_t>> _dependents;
    // Every task waiting for results to return before it runs, by order.
    std::map<std::uint64_t, waiting> _waiting;
};

// Runs a queue's tasks on worker threads of its own. It starts a worker when
// a task is ready and no worker is free, up to max_concurrency, and holds a
// handle to each until that worker leaves.
// See operation_queue_access::callback_sink().
std::function<void(std::function<void()>)> callback_sink_of(std::shared_ptr<backlog> work)
{
    return [work = std::move(work)](std::function<void()> callback) {
        work->enqueue_callback(std::move(callback));
    };
}

class worker_pool final : public backlog {
public:
    worker_pool(std::size_t max_concurrency, std::shared_ptr<const time_source> source, std::chrono::milliseconds idle)
        : backlog{ max_concurrency, std::move(source) }
        , _idle{ idle }
    {
    }

    // The queue the workers started from now on run tasks for.
    void belongs_to(operation_queue_access::weak_queue queue)
    {
        const std::lock_guard<std::mutex> guard{ _mutex };
        _queue = std::move(queue);
    }

private:
    // A worker, its loop, and whether it has a sweep on that loop.
    struct worker final {
        thread handle;
        runloop loop;
        bool sweeping;

        // Free to take a task at once: no sweep, and nothing else running
        // on its loop.
        [[nodiscard]] bool free() const
        {
            return ((! sweeping) && (! runloop_access::running_work(loop)));
        }
    };

    // With no worker, a task accepted could never run.
    bool able_to_run() override
    {
        return ((! _workers.empty()) || start_worker());
    }

    // Hands a sweep to every worker that has none, starting one first when
    // no worker is free and the queue is still below max_concurrency. A
    // sweep keeps taking until every list is empty, so an existing one
    // reaches the task too. Every idle worker gets one, not just the first,
    // since a worker with no sweep may still be busy running something else
    // on its loop. Whichever gets there first takes the task, and the rest
    // find the lists empty. Once the queue has stopped no worker is started,
    // as the worker whose done() made the task ready takes it as it sweeps.
    void became_ready() override
    {
        const bool none_free = std::none_of(_workers.begin(), _workers.end(), [](const auto& each) {
            return each.second.free();
        });
        if (none_free && accepting() && (_workers.size() < max_concurrency())) {
            // A worker that does not start leaves the task to the others.
            start_worker();
        }
        for (auto& [id, each] : _workers) {
            if (! each.sweeping) {
                each.sweeping = true;
                std::ignore = each.handle.perform(sweep(id));
            }
        }
    }

    // Wakes every worker, so one with nothing left on its loop leaves at
    // once rather than at the end of its idle wait. The wake is queued under
    // _mutex, so a worker still here has it ahead of the check that lets it
    // leave.
    void stopped() override
    {
        for (auto& [id, worker] : _workers) {
            std::ignore = worker.handle.perform([]() {
                runloop::current().quit();
            });
        }
    }

    bool runs_on_this_thread() const override
    {
        return std::any_of(_workers.begin(), _workers.end(), [](const auto& worker) {
            return worker.second.handle.is_current();
        });
    }

    std::shared_ptr<worker_pool> self()
    {
        return std::static_pointer_cast<worker_pool>(shared_from_this());
    }

    // Starts a worker with no sweep yet; false when the system will not
    // start one. Called with _mutex held, which the new thread does not
    // take before it is started.
    bool start_worker()
    {
        const std::uint64_t id = _next_worker++;
        auto started = thread_access::start([self = self(), id, queue = _queue]() {
            self->serve(id, queue);
        }, source());
        if (! started) {
            return false;
        }
        const std::optional<runloop> loop = thread_access::loop(*started);
        if (! loop) {
            return false;
        }
        _workers.emplace(id, worker{ *started, *loop, false });
        return true;
    }

    // The body of a worker: runs its loop, which takes its sweeps, until it
    // leaves.
    void serve(std::uint64_t id, const operation_queue_access::weak_queue& queue)
    {
        this_workers_queue_place() = queue;
        this_workers_callback_sink_place() = callback_sink_of(self());
        runloop loop = runloop::current();
        for (;;) {
            const std::size_t ran = loop.run_for(_idle);
            if (leave(id, ran, loop)) {
                // Cleared here rather than as the thread's storage is torn
                // down, so the queue is never released from there.
                this_workers_callback_sink_place() = nullptr;
                return;
            }
        }
    }

    // Lets the worker go once it has been idle for a whole wait, or at once
    // after the queue has stopped, as long as nothing is queued on its loop,
    // no timer is installed there and no descriptor is watched there. The
    // last worker stays while a task is left in the lists, as one held back
    // by suspend() is, so resume() finds a worker to hand it to. Its handle
    // is dropped once _mutex is released. Called between waits, when no sweep
    // is running on it.
    bool leave(std::uint64_t id, std::size_t ran, const runloop& loop)
    {
        std::optional<thread> gone;
        {
            const std::lock_guard<std::mutex> guard{ _mutex };
            if (accepting() && (ran > 0)) {
                return false;
            }
            if (! runloop_access::out_of_work(loop)) {
                return false;
            }
            if ((_workers.size() == 1) && has_ready()) {
                return false;
            }
            const auto found = _workers.find(id);
            if (found != _workers.end()) {
                gone = std::move(found->second.handle);
                _workers.erase(found);
            }
        }
        return true;
    }

    std::function<void()> sweep(std::uint64_t id)
    {
        return [self = self(), id]() {
            self->run_until_empty(id);
        };
    }

    // Takes and runs tasks until every list is empty, which also clears
    // this worker's sweep so the next task ready hands it another.
    void run_until_empty(std::uint64_t id)
    {
        for (;;) {
            std::optional<entry> next;
            {
                const std::lock_guard<std::mutex> guard{ _mutex };
                next = take();
                if (! next) {
                    _workers.at(id).sweeping = false;
                    return;
                }
            }
            run_and_report(*next);
        }
    }

    // How long a worker waits with nothing to do before it leaves.
    const std::chrono::milliseconds _idle;
    // Every worker that has not left, by a number of its own.
    std::map<std::uint64_t, worker> _workers;
    std::uint64_t _next_worker{ 0 };
    operation_queue_access::weak_queue _queue;
};

// Runs a queue's tasks one at a time on one run loop, one task to each task
// it performs there, so other work on the loop runs between them. It keeps
// at most one such task on the loop, and none while a task of the queue is
// running, so a run of the loop from inside a task does not start the next
// one; the task's end performs another when tasks are left. A clear() of the
// loop does not drop the queue's tasks, as the task it drops performs
// another in its place.
class single_loop final : public backlog {
public:
    single_loop(const runloop& loop, std::shared_ptr<const time_source> source)
        : backlog{ 1, std::move(source) }
        , _loop{ loop }
    {
    }

private:
    // A loop whose thread has ended runs nothing more.
    bool able_to_run() override
    {
        return (! runloop_access::finished(_loop));
    }

    void became_ready() override
    {
        schedule();
    }

    // Tasks left once the queue has stopped still run, so nothing changes.
    void stopped() override
    {
    }

    bool runs_on_this_thread() const override
    {
        return runloop_access::is_current(_loop);
    }

    // The task performed on the loop to run the next of the queue's tasks.
    // One the loop drops without running it performs another in its place.
    // It takes no lock, since a loop that refuses it drops it inside
    // schedule(), where _mutex is held.
    class next_run final {
    public:
        explicit next_run(std::shared_ptr<single_loop> owner) noexcept
            : _owner{ std::move(owner) }
        {
        }

        next_run(const next_run& other) = delete;
        next_run(next_run&& other) = delete;
        next_run& operator=(const next_run& other) = delete;
        next_run& operator=(next_run&& other) = delete;

        ~next_run()
        {
            if (! _ran) {
                _owner->perform_next_run();
            }
        }

        void run()
        {
            _ran = true;
            _owner->run_next();
        }

    private:
        std::shared_ptr<single_loop> _owner;
        bool _ran{ false };
    };

    // Performs a next_run on the loop; false when the loop has finished or
    // there is no memory for it.
    bool perform_next_run() noexcept
    {
        if (runloop_access::finished(_loop)) {
            return false;
        }
        try {
            auto next = std::make_shared<next_run>(std::static_pointer_cast<single_loop>(shared_from_this()));
            const auto queued = _loop.perform([next]() {
                next->run();
            });
            return queued.has_value();
        } catch (const std::bad_alloc&) {
            return false;
        }
    }

    // Performs a next_run, unless one is already there or a task is
    // running. Called with _mutex held.
    void schedule()
    {
        if (_scheduled || _running) {
            return;
        }
        _scheduled = perform_next_run();
    }

    // Runs the task of the highest priority waiting, and then schedules the
    // next unless the queue is suspended, as resume() schedules it then.
    void run_next()
    {
        std::optional<entry> next;
        {
            const std::lock_guard<std::mutex> guard{ _mutex };
            _scheduled = false;
            next = take();
            if (! next) {
                return;
            }
            _running = true;
        }

        run_and_report(*next);

        const std::lock_guard<std::mutex> guard{ _mutex };
        _running = false;
        if (has_ready() && (! suspended())) {
            schedule();
        }
    }

    runloop _loop;
    bool _scheduled{ false };
    bool _running{ false };
};

}  // namespace

class operation_queue::storage final {
public:
    // A new queue, which starts its workers as tasks need them.
    static std::expected<std::shared_ptr<storage>, error> make(std::size_t max_concurrency,
                                                               std::shared_ptr<const time_source> source,
                                                               std::chrono::milliseconds idle);

    // Where main() keeps its queue.
    static main_thread_slot<storage>& main_slot() noexcept;

    // A queue that runs its tasks one at a time on loop.
    static std::shared_ptr<storage> make_on(const runloop& loop, std::shared_ptr<const time_source> source);

    explicit storage(std::shared_ptr<backlog> work) noexcept;
    ~storage();

    storage(const storage& other) = delete;
    storage(storage&& other) = delete;
    storage& operator=(const storage& other) = delete;
    storage& operator=(storage&& other) = delete;

    std::expected<operation_result, error> enqueue_any(std::function<std::any()> task,
                                                       const operation_options& options,
                                                       std::function<void(const operation_result&)> ended);
    bool cancel(const operation_id& id);
    void suspend();
    bool resume();
    [[nodiscard]] bool is_suspended() const;
    bool wait_for(std::chrono::milliseconds timeout);

    [[nodiscard]] std::size_t max_concurrency() const noexcept;

    // See operation_queue_access::callback_sink().
    [[nodiscard]] std::function<void(std::function<void()>)> callback_sink() const;

private:
    std::shared_ptr<backlog> _backlog;
};

std::expected<std::shared_ptr<operation_queue::storage>, error> operation_queue::storage::make(std::size_t max_concurrency,
                                                                                               std::shared_ptr<const time_source> source,
                                                                                               std::chrono::milliseconds idle)
{
    if (max_concurrency == 0) {
        return std::unexpected(error{ std::errc::invalid_argument });
    }
    try {
        auto pool = std::make_shared<worker_pool>(max_concurrency, std::move(source), idle);
        auto store = std::make_shared<storage>(pool);
        pool->belongs_to(store);
        return store;
    } catch (const std::bad_alloc&) {
        return std::unexpected(error{ std::errc::not_enough_memory });
    }
}

main_thread_slot<operation_queue::storage>& operation_queue::storage::main_slot() noexcept
{
    static constinit main_thread_slot<storage> slot;
    return slot;
}

std::shared_ptr<operation_queue::storage> operation_queue::storage::make_on(const runloop& loop, std::shared_ptr<const time_source> source)
{
    return std::make_shared<storage>(std::make_shared<single_loop>(loop, std::move(source)));
}

operation_queue::storage::storage(std::shared_ptr<backlog> work) noexcept
    : _backlog{ std::move(work) }
{
}

operation_queue::storage::~storage()
{
    _backlog->stop();
}

std::expected<operation_result, error> operation_queue::storage::enqueue_any(std::function<std::any()> task,
                                                                             const operation_options& options,
                                                                             std::function<void(const operation_result&)> ended)
{
    return _backlog->enqueue(std::move(task), options, std::move(ended));
}

bool operation_queue::storage::cancel(const operation_id& id)
{
    return _backlog->cancel(id);
}

void operation_queue::storage::suspend()
{
    _backlog->suspend();
}

bool operation_queue::storage::resume()
{
    return _backlog->resume();
}

bool operation_queue::storage::is_suspended() const
{
    return _backlog->is_suspended();
}

bool operation_queue::storage::wait_for(std::chrono::milliseconds timeout)
{
    return _backlog->wait_for(timeout);
}

std::size_t operation_queue::storage::max_concurrency() const noexcept
{
    return _backlog->max_concurrency();
}

std::function<void(std::function<void()>)> operation_queue::storage::callback_sink() const
{
    return callback_sink_of(_backlog);
}

operation_queue::operation_queue(std::shared_ptr<storage> store) noexcept
    : _store{ std::move(store) }
{
}

std::expected<operation_queue, error> operation_queue::create(std::size_t max_concurrency)
{
    return operation_queue_access::make(max_concurrency, time_source::steady());
}

operation_queue operation_queue::main()
{
    // Never destroyed, so it never stops, for the same reason as
    // runloop::main() and built on first use like it.
    if (const auto* const kept = storage::main_slot().peek()) {
        return operation_queue{ *kept };
    }
    return operation_queue{ *storage::main_slot().keep(storage::make_on(runloop::main(), time_source::steady())) };
}

std::optional<operation_queue> operation_queue::current()
{
    if (on_main_thread()) {
        return main();
    }
    return operation_queue_access::lock(this_workers_queue());
}

operation_queue::operation_queue(const operation_queue& other) = default;

operation_queue::~operation_queue() = default;

operation_queue& operation_queue::operator=(const operation_queue& other) = default;

std::expected<operation_result, error> operation_queue::enqueue_any(std::function<std::any()> task,
                                                                    const operation_options& options)
{
    return _store->enqueue_any(std::move(task), options, nullptr);
}

std::expected<operation_result, error> operation_queue::enqueue_ending(std::function<std::any()> task,
                                                                       std::function<void(const operation_result&)> callback,
                                                                       const operation_queue* destination,
                                                                       const operation_options& options)
{
    callback_destination to = callback_destination::chosen(destination);
    auto ended = [callback = std::move(callback), to = std::move(to)](const operation_result& result) mutable {
        to.deliver([callback, result]() {
            callback(result);
        });
    };
    return _store->enqueue_any(std::move(task), options, std::move(ended));
}

bool operation_queue::cancel(const operation_id& id)
{
    return _store->cancel(id);
}

void operation_queue::suspend()
{
    _store->suspend();
}

bool operation_queue::resume()
{
    return _store->resume();
}

bool operation_queue::is_suspended() const
{
    return _store->is_suspended();
}

bool operation_queue::wait_for(std::chrono::milliseconds timeout)
{
    return _store->wait_for(timeout);
}

std::size_t operation_queue::max_concurrency() const noexcept
{
    return _store->max_concurrency();
}

bool operation_queue::operator==(const operation_queue& other) const noexcept
{
    return _store == other._store;
}

std::expected<operation_queue, error> operation_queue_access::make(std::size_t max_concurrency, std::shared_ptr<const time_source> source)
{
    return make(max_concurrency, std::move(source), std::chrono::milliseconds{ 500 });
}

std::expected<operation_queue, error> operation_queue_access::make(std::size_t max_concurrency,
                                                                   std::shared_ptr<const time_source> source,
                                                                   std::chrono::milliseconds idle)
{
    return operation_queue::storage::make(max_concurrency, std::move(source), idle).transform([](std::shared_ptr<operation_queue::storage> store) {
        return operation_queue{ std::move(store) };
    });
}

operation_queue operation_queue_access::make_on(const runloop& loop, std::shared_ptr<const time_source> source)
{
    return operation_queue{ operation_queue::storage::make_on(loop, std::move(source)) };
}

operation_queue_access::weak_queue operation_queue_access::weaken(const operation_queue& queue)
{
    return queue._store;
}

std::function<void(std::function<void()>)> operation_queue_access::callback_sink(const operation_queue& queue)
{
    return queue._store->callback_sink();
}

void operation_queue_access::forget_main() noexcept
{
    operation_queue::storage::main_slot().replace(nullptr);
}

std::function<void(std::function<void()>)> operation_queue_access::this_workers_callback_sink()
{
    return dross::this_workers_callback_sink();
}

std::optional<operation_queue> operation_queue_access::lock(const weak_queue& queue)
{
    if (auto store = queue.lock()) {
        return operation_queue{ std::move(store) };
    }
    return std::nullopt;
}

}  // namespace dross
