#pragma once

#include "platform/poller.h"

namespace dross {

// Hides a declaration from the library's exported symbol table, as
// poller.h does.
#if defined(__GNUC__) || defined(__clang__)
#define DROSS_IO_WATCH_HIDDEN __attribute__((visibility("hidden")))
#else
#define DROSS_IO_WATCH_HIDDEN
#endif

// Something watching a file descriptor on a run loop. The loop calls it, and
// neither knows nor cares what it does with the call.
class DROSS_IO_WATCH_HIDDEN io_watch {
public:
    io_watch() = default;
    virtual ~io_watch() = default;

    io_watch(const io_watch& other) = delete;
    io_watch(io_watch&& other) = delete;
    io_watch& operator=(const io_watch& other) = delete;
    io_watch& operator=(io_watch&& other) = delete;

    // The descriptor is ready. Called on the loop's thread with the loop's
    // lock released, and not again until it has returned.
    virtual void ready(const poller::event& what) = 0;

    // The loop has dropped this watch by itself. Called with the loop's lock
    // released.
    virtual void mark_invalid() = 0;
};

#undef DROSS_IO_WATCH_HIDDEN

}  // namespace dross
