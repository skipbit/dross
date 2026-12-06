#pragma once

#include "dross/thread/operation_queue.h"
#include "dross/thread/runloop.h"

#include <functional>
#include <variant>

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

    // A queue, held until the callback is handed to it, so it does not stop
    // meanwhile.
    explicit callback_destination(operation_queue queue);

    // Queues callback there. A loop whose thread has ended, or a queue that
    // refuses it, drops it.
    void deliver(std::function<void()> callback);

private:
    explicit callback_destination(runloop loop);

    std::variant<runloop, operation_queue> _target;
};

}  // namespace dross
