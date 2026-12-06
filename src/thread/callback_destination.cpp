#include "thread/callback_destination.h"

#include "thread/native.h"
#include "thread/operation_queue_access.h"

#include <utility>

namespace dross {

callback_destination callback_destination::here()
{
    // On the main thread current() gives the main queue, whose tasks run on
    // this same loop, so the loop is taken directly.
    if (! native::on_main_thread()) {
        if (auto queue = operation_queue::current()) {
            return on(*queue);
        }
    }
    return on(runloop::current());
}

callback_destination callback_destination::chosen(const operation_queue* destination)
{
    return (destination != nullptr) ? on(*destination) : here();
}

callback_destination::callback_destination(std::function<void(std::function<void()>)> sink)
    : _sink{ std::move(sink) }
{
}

callback_destination callback_destination::on(const operation_queue& queue)
{
    return callback_destination{ operation_queue_access::callback_sink(queue) };
}

callback_destination callback_destination::on(runloop loop)
{
    return callback_destination{ [loop = std::move(loop)](std::function<void()> callback) mutable {
        (void)loop.perform(std::move(callback));
    } };
}

void callback_destination::deliver(std::function<void()> callback)
{
    _sink(std::move(callback));
}

}  // namespace dross
