#include "thread/main_thread.h"

#include "thread/native.h"
#include "thread/operation_queue_access.h"
#include "thread/runloop_access.h"
#include "thread/thread_access.h"

#include <atomic>
#include <cstdint>
#include <new>
#include <pthread.h>
#include <tuple>
#include <utility>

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

// Whether the process has used any of this. A fork() before that has nothing
// to put right.
std::atomic<bool>& in_use() noexcept
{
    static constinit std::atomic<bool> used{ false };
    return used;
}

// Whether the fork() this thread is making has taken the locks, for what
// follows it to let go.
bool& following_this_fork() noexcept
{
    constinit thread_local bool following = false;
    return following;
}

// On the thread that forks, before it does. The answer is found here so that
// the child knows which thread it was. The locks of what the child goes on
// with are held over the fork, so that no other thread of the parent has them
// then; nothing takes another lock while it holds one of them.
void before_fork()
{
    following_this_fork() = in_use().load();
    if (! following_this_fork()) {
        return;
    }
    on_main_thread();
    runloop_access::hold_for_fork();
    thread_access::hold_for_fork();
}

void in_forking_parent() noexcept
{
    if (! std::exchange(following_this_fork(), false)) {
        return;
    }
    thread_access::release_after_fork();
    runloop_access::release_after_fork();
}

// In the child, on its only thread. Takes no lock and no memory: another
// thread of the parent may have been holding a lock.
void in_forked_child() noexcept
{
    if (! std::exchange(following_this_fork(), false)) {
        return;
    }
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

// Whether fork() calls the three above, which the first call arranges.
bool follow_forks() noexcept
{
    static const bool kFollowing = (::pthread_atfork(before_fork, in_forking_parent, in_forked_child) == 0);
    return kFollowing;
}

// As the library is loaded, so before the program registers handlers of its
// own. fork() calls the ones registered first last on the way in and first on
// the way out, so the program's never run while the locks are held.
__attribute__((constructor)) void follow_forks_from_the_start() noexcept
{
    std::ignore = follow_forks();
}

}  // namespace

bool on_main_thread()
{
    if (this_threads_answer() == answer::unknown) {
        if (! follow_forks()) {
            throw std::bad_alloc{};
        }
        in_use().store(true);
        this_threads_answer() = native::is_main_thread() ? answer::main : answer::other;
    }
    return (this_threads_answer() == answer::main);
}

}  // namespace dross
