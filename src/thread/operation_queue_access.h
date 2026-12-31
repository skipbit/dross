#pragma once

#include "dross/thread/operation_queue.h"
#include "dross/thread/runloop.h"
#include "thread/time_source.h"

#include <chrono>
#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <optional>

// Ways to make, refer to and inspect a queue that the public interface does
// not offer. Used by the library's create(), its own tests, the notification
// layer and what follows a fork().
namespace dross {

class operation_queue_access final {
public:
    // A queue like create(max_concurrency) makes, except that its own waits
    // read the time and wait through source.
    static std::expected<operation_queue, error> make(std::size_t max_concurrency, std::shared_ptr<const time_source> source);

    // As make(), with workers that leave after idle with nothing to do
    // rather than the 500 milliseconds create() gives them.
    static std::expected<operation_queue, error> make(std::size_t max_concurrency,
                                                      std::shared_ptr<const time_source> source,
                                                      std::chrono::milliseconds idle);

    // A queue like main(), on loop rather than the main thread's, whose
    // waits read the time and wait through source. It stops as any queue
    // made by create() does.
    static operation_queue make_on(const runloop& loop, std::shared_ptr<const time_source> source);

    // Leaves the main queue to be made anew, on the loop that is the main
    // one by then. For the child of a fork(), before it has another thread.
    static void forget_main() noexcept;

    // A reference to a queue that does not keep it alive. lock() makes a
    // handle for as long as it is held, so a queue whose last other handle
    // goes meanwhile stops when that one does, on the thread that held it.
    using weak_queue = std::weak_ptr<operation_queue::storage>;

    static weak_queue weaken(const operation_queue& queue);

    // A function that queues a callback on queue, to run as its tasks do,
    // even once the queue has stopped. It holds what runs the queue's
    // tasks rather than a handle, so the queue still stops when its last
    // handle goes, and a callback held for the queue's own task keeps no
    // handle to it.
    static std::function<void(std::function<void()>)> callback_sink(const operation_queue& queue);

    // callback_sink() of the queue whose worker the calling thread is, or an
    // empty function on any other thread and on the main one, which a worker
    // becomes in the child it forks. Unlike current(), it is still
    // there once the queue's last handle has gone.
    static std::function<void(std::function<void()>)> this_workers_callback_sink();

    // A handle to the queue, or std::nullopt once its last handle has gone.
    static std::optional<operation_queue> lock(const weak_queue& queue);
};

}  // namespace dross
