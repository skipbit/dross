#pragma once

#include "dross/thread/runloop.h"
#include "dross/type/error.h"
#include "platform/poller.h"
#include "thread/io_watch.h"
#include "thread/time_source.h"

#include <cstddef>
#include <expected>
#include <memory>

// Ways to make and inspect a run loop that the public interface does not
// offer. Used by the library's own tests, by the notification layer and by
// what follows a fork().
namespace dross {

// Keeps a declaration in the library's exported symbol table although it
// names a hidden type: the tests link to the library and call these.
#if defined(__GNUC__) || defined(__clang__)
#define DROSS_RUNLOOP_ACCESS_EXPORTED __attribute__((visibility("default")))
#else
#define DROSS_RUNLOOP_ACCESS_EXPORTED
#endif

class runloop_access final {
public:
    // A loop that belongs to no thread and reads the time from source.
    // Nothing marks it finished: its tasks and timers go when its last
    // handle does, and a timer installed on it stays valid() until then.
    static runloop standalone(std::shared_ptr<const time_source> source);

    // Whether loop's thread has ended, so a task given to it never runs.
    static bool finished(const runloop& loop);

    // Makes the calling thread's loop the main one in the child of a fork();
    // see runloop::storage::become_main().
    static void become_main() noexcept;

    // Around a fork(); see runloop::storage.
    static void hold_for_fork();
    static void release_after_fork() noexcept;

    // Whether loop is the calling thread's, as runloop::current() would say,
    // without making the thread a loop when it has none yet.
    static bool is_current(const runloop& loop);

    // Whether a task, a timer's callback or a watch is running on loop right
    // now.
    static bool running_work(const runloop& loop);

    // Whether loop holds no queued task, installed timer or watched
    // descriptor.
    static bool out_of_work(const runloop& loop);

    // Runs loop until quit(), then ends it as its thread's end does: it
    // refuses tasks from then on and drops what it still holds.
    static std::size_t run_to_end(runloop& loop);

    // The same, but runs until nothing is left: no task queued, no timer
    // installed and no descriptor watched. See runloop::storage::run_to_end().
    static std::size_t run_to_end_when_idle(runloop& loop);

    // The watching of file descriptors on loop; see runloop::storage.
    [[nodiscard]] DROSS_RUNLOOP_ACCESS_EXPORTED static std::expected<void, error> install_io_watch(const runloop& loop,
                                                                                                   const std::shared_ptr<io_watch>& which,
                                                                                                   int fd,
                                                                                                   poller::interest wanted);
    [[nodiscard]] DROSS_RUNLOOP_ACCESS_EXPORTED static std::expected<void, error> change_io_watch(const runloop& loop,
                                                                                                  const io_watch* which,
                                                                                                  int fd,
                                                                                                  poller::interest wanted);
    DROSS_RUNLOOP_ACCESS_EXPORTED static void remove_io_watch(const runloop& loop, const io_watch* which, int fd);
};

#undef DROSS_RUNLOOP_ACCESS_EXPORTED

}  // namespace dross
