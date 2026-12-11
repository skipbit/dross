#include "thread/callback_destination.h"

#include "dross/thread/operation_queue.h"
#include "dross/thread/runloop.h"
#include "thread/operation_queue_access.h"

#include <functional>
#include <tuple>
#include <utility>

namespace dross {

callback_destination callback_destination::here()
{
    if (auto sink = operation_queue_access::this_workers_callback_sink()) {
        return callback_destination{ std::move(sink) };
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

callback_destination callback_destination::on(const runloop& loop)
{
    return callback_destination{ [loop = loop](std::function<void()> callback) mutable {
        std::ignore = loop.perform(std::move(callback));
    } };
}

void callback_destination::deliver(std::function<void()> callback)
{
    _sink(std::move(callback));
}

}  // namespace dross
