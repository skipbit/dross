#include "thread/callback_destination.h"

#include "thread/native.h"

#include <utility>

namespace dross {

callback_destination callback_destination::here()
{
    // On the main thread current() gives the main queue, whose tasks run on
    // this same loop, so the loop is taken directly.
    if (! native::on_main_thread()) {
        if (auto queue = operation_queue::current()) {
            return callback_destination{ std::move(*queue) };
        }
    }
    return callback_destination{ runloop::current() };
}

callback_destination callback_destination::chosen(const operation_queue* destination)
{
    return (destination != nullptr) ? callback_destination{ *destination } : here();
}

callback_destination::callback_destination(operation_queue queue)
    : _target{ std::move(queue) }
{
}

callback_destination::callback_destination(runloop loop)
    : _target{ std::move(loop) }
{
}

void callback_destination::deliver(std::function<void()> callback)
{
    if (auto* loop = std::get_if<runloop>(&_target)) {
        (void)loop->perform(std::move(callback));
    } else {
        (void)std::get<operation_queue>(_target).enqueue(std::move(callback));
    }
}

}  // namespace dross
