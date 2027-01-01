#pragma once

#include "dross/thread/runloop.h"
#include "dross/thread/thread.h"
#include "thread/time_source.h"

#include <expected>
#include <functional>
#include <memory>
#include <optional>

// Ways to start a thread that the public interface does not offer. Used by
// the library's create(), its own tests and what follows a fork().
namespace dross {

class thread_access final {
public:
    // Threads like the ones create() and create(body) start, except that
    // join() and join_for() on them read the time and wait through source.
    // The thread's own run loop still uses steady().
    static std::expected<thread, error> start(std::shared_ptr<const time_source> source);
    static std::expected<thread, error> start(std::function<void()> body, std::shared_ptr<const time_source> source);

    // In the child of a fork(), before it has another thread. become_main()
    // makes the calling thread's record the main one, or leaves the main one
    // to be made anew when the thread has none. renew_main_id() gives the
    // main record, if there is one, the id the thread has in the child.
    static void become_main() noexcept;
    static void renew_main_id() noexcept;

    // Holds the lock of the record the child of a fork() made now goes on
    // with, if there is one, and that of the list behind thread::all(), and
    // lets them go afterwards, in the parent and in the child.
    static void hold_for_fork();
    static void release_after_fork() noexcept;

    // The run loop of a thread one of the above started; empty for a
    // thread that has none.
    static std::optional<runloop> loop(const thread& which);
};

}  // namespace dross
