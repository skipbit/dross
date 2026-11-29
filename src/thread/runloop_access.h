#pragma once

#include "dross/thread/runloop.h"
#include "thread/time_source.h"

#include <cstddef>
#include <memory>

// Ways to make and inspect a run loop that the public interface does not
// offer. Used by the library's own tests and by the notification layer.
namespace dross {

class runloop_access final {
public:
    // A loop that belongs to no thread and reads the time from source.
    // Nothing marks it finished: its tasks and timers go when its last
    // handle does, and a timer installed on it stays valid() until then.
    static runloop standalone(std::shared_ptr<const time_source> source);

    // Whether loop's thread has ended, so a task given to it never runs.
    static bool finished(const runloop& loop);

    // Whether loop is the calling thread's, as runloop::current() would say,
    // without making the thread a loop when it has none yet.
    static bool is_current(const runloop& loop);

    // Whether a task or a timer's callback is running on loop right now.
    static bool running_work(const runloop& loop);

    // Runs loop until quit(), then ends it as its thread's end does: it
    // refuses tasks from then on and drops what it still holds.
    static std::size_t run_to_end(runloop& loop);

    // The same, but runs until nothing is left: no task queued and no
    // timer installed. See runloop::storage::run_to_end().
    static std::size_t run_to_end_when_idle(runloop& loop);
};

}  // namespace dross
