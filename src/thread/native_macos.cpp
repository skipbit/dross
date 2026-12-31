#include "thread/native.h"

#include <atomic>
#include <cstdint>
#include <optional>
#include <pthread.h>
#include <tuple>

namespace dross::native {

namespace {

// The id of the thread that forked, in the child of a fork(), and 0 in a
// process made in another way. pthread_main_np() says no to that thread
// unless it was the main one of the parent.
std::atomic<std::uint64_t>& forking_thread() noexcept
{
    static constinit std::atomic<std::uint64_t> id{ 0 };
    return id;
}

void note_forking_thread() noexcept
{
    forking_thread().store(thread_id());
}

// As the library is loaded, since a process may fork before it has used the
// library, and the child cannot find out later. Without memory for it,
// pthread_main_np() is all there is to go by.
__attribute__((constructor)) void follow_forks() noexcept
{
    std::ignore = ::pthread_atfork(nullptr, nullptr, note_forking_thread);
}

}  // namespace

std::uint64_t thread_id()
{
    std::uint64_t id = 0;
    if (pthread_threadid_np(nullptr, &id) == 0) {
        return id;
    }
    // pthread_threadid_np() documents no cause for failure, but its output
    // is left at 0 on one; the Mach port name is the fallback rather than
    // returning that, which would otherwise look like a valid, if wrong, id.
    return static_cast<std::uint64_t>(pthread_mach_thread_np(pthread_self()));
}

bool is_main_thread()
{
    return ((pthread_main_np() != 0) || (forking_thread().load() == thread_id()));
}

std::optional<std::uint64_t> main_thread_id()
{
    if (const std::uint64_t id = forking_thread().load(); id != 0) {
        return id;
    }
    // No API answers this for a thread other than the one asking, so this
    // is only ever known once the main thread has used the module itself.
    return is_main_thread() ? std::optional{ thread_id() } : std::nullopt;
}

}  // namespace dross::native
