#include "thread/main_thread.h"

#include "thread/native.h"
#include "thread/operation_queue_access.h"
#include "thread/runloop_access.h"
#include "thread/thread_access.h"

#include <cstdint>
#include <new>
#include <pthread.h>

namespace dross {

namespace {

enum class answer : std::uint8_t {
    unknown,
    main,
    other
};

answer& this_threads_answer() noexcept
{
    constinit thread_local answer known = answer::unknown;
    return known;
}

// On the thread that forks, before it does. The answer is found here so that
// the child knows which thread it was. The locks of what the child goes on
// with are held over the fork, so that no other thread of the parent has them
// then; nothing takes another lock while it holds one of them.
void before_fork()
{
    on_main_thread();
    runloop_access::hold_for_fork();
    thread_access::hold_for_fork();
}

void in_forking_parent() noexcept
{
    thread_access::release_after_fork();
    runloop_access::release_after_fork();
}

// In the child, on its only thread. Takes no lock and no memory: another
// thread of the parent may have been holding a lock.
void in_forked_child() noexcept
{
    if (this_threads_answer() != answer::main) {
        this_threads_answer() = answer::main;
        runloop_access::become_main();
        thread_access::become_main();
        operation_queue_access::forget_main();
    }
    thread_access::renew_main_id();
    thread_access::release_after_fork();
    runloop_access::release_after_fork();
}

bool follow_forks()
{
    if (::pthread_atfork(before_fork, in_forking_parent, in_forked_child) != 0) {
        throw std::bad_alloc{};
    }
    return true;
}

}  // namespace

bool on_main_thread()
{
    if (this_threads_answer() == answer::unknown) {
        [[maybe_unused]] static const bool kFollowing = follow_forks();
        this_threads_answer() = native::is_main_thread() ? answer::main : answer::other;
    }
    return (this_threads_answer() == answer::main);
}

}  // namespace dross
