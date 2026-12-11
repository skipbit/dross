#pragma once

#include "dross/thread/operation_queue.h"
#include "dross/thread/runloop.h"

#include <functional>

// Where the callback given to thread::create() or operation_queue::enqueue()
// runs once there is something to call it with.
namespace dross {

class callback_destination final {
public:
    // The default: the queue the calling thread is a worker of, so a
    // callback outlives the worker, and otherwise the calling thread's loop.
    static callback_destination here();

    // The given queue, or here() when destination is null. Called on the
    // calling thread, which is what here() looks at.
    static callback_destination chosen(const operation_queue* destination);

    // Queues callback there. A loop whose thread has ended drops it, and so
    // does a queue that nothing can run it on; see
    // operation_queue_access::callback_sink().
    void deliver(std::function<void()> callback);

private:
    explicit callback_destination(std::function<void(std::function<void()>)> sink);

    static callback_destination on(const operation_queue& queue);
    static callback_destination on(const runloop& loop);

    std::function<void(std::function<void()>)> _sink;
};

}  // namespace dross
