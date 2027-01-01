#include "dross/thread/operation_queue.h"
#include "dross/thread/runloop.h"
#include "dross/thread/thread.h"
#include "test_support.h"
#include "thread/native.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <functional>
#include <pthread.h>
#include <string>
#include <sys/types.h>
#include <sys/wait.h>
#include <thread>
#include <tuple>
#include <unistd.h>

#if defined(__SANITIZE_THREAD__)
#define DROSS_TEST_THREAD_SANITIZER
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define DROSS_TEST_THREAD_SANITIZER
#endif
#endif

namespace {

constexpr auto kLoopTime = std::chrono::milliseconds{ 50 };

// ThreadSanitizer ends the child of a fork() made with several threads
// running when that child starts a thread.
#if defined(DROSS_TEST_THREAD_SANITIZER)
constexpr bool kChildMayStartThreads = false;
#else
constexpr bool kChildMayStartThreads = true;
#endif

// What a child found, told to the parent by its exit code. gtest's own
// checks would be lost with the child.
class findings final {
public:
    void check(bool holds, const char* what)
    {
        if (! holds) {
            std::ignore = std::fprintf(stderr, "in the child: not %s\n", what);
            ++_failures;
        }
    }

    [[nodiscard]] int failures() const
    {
        return _failures;
    }

private:
    int _failures{ 0 };
};

// Forks on the calling thread, runs body in the child and returns how many
// of its checks failed, or -1 when the child ended in some other way.
int failures_in_child(const std::function<void(findings&)>& body)
{
    constexpr unsigned kChildSeconds = 20;
    const pid_t child = ::fork();
    if (child == 0) {
        ::alarm(kChildSeconds);
        findings found;
        body(found);
        ::_exit(found.failures());
    }
    int status = 0;
    if ((child < 0) || (::waitpid(child, &status, 0) != child) || (! WIFEXITED(status))) {
        return -1;
    }
    return WEXITSTATUS(status);
}

void check_the_caller_is_main(findings& found)
{
    found.check(dross::operation_queue::current() == dross::operation_queue::main(), "on the main queue");
    found.check(dross::runloop::current() == dross::runloop::main(), "on the main loop");
    found.check(dross::thread::current() == dross::thread::main(), "the main thread");
    found.check(dross::thread::main().is_current(), "main().is_current()");
    found.check(dross::thread::current().native_id() == dross::native::thread_id(), "the id the thread has in the child");

    int ran = 0;
    const auto count = [&ran]() {
        ++ran;
    };
    std::ignore = dross::runloop::main().perform(count);
    std::ignore = dross::thread::main().perform(count);
    std::ignore = dross::operation_queue::main().enqueue(count);
    dross::runloop::current().run_for(kLoopTime);
    found.check(ran == 3, "running all that was given to main()");
}

// Runs body on a thread that is not the main one.
void on_another_thread(const std::function<void()>& body)
{
    std::thread{ body }.join();
}

// What a thread may have used before it forks, each of which the library
// keeps something of its own for.
struct used_before final {
    const char* name;
    std::function<void()> use;
};

class fork_test : public testing::TestWithParam<used_before> {
};

std::string name_of(const testing::TestParamInfo<used_before>& info)
{
    return info.param.name;
}

}  // namespace

TEST_P(fork_test, the_thread_that_forked_is_the_main_one_of_the_child)
{
    on_another_thread([]() {
        GetParam().use();
        EXPECT_EQ(failures_in_child(check_the_caller_is_main), 0);
        EXPECT_NE(dross::runloop::current(), dross::runloop::main());
        EXPECT_NE(dross::thread::current(), dross::thread::main());
    });
}

TEST_P(fork_test, work_another_thread_of_the_child_gives_the_main_one_runs)
{
    if (! kChildMayStartThreads) {
        GTEST_SKIP() << "ThreadSanitizer lets this child start no thread";
    }
    on_another_thread([]() {
        GetParam().use();
        const int failures = failures_in_child([](findings& found) {
            int ran = 0;
            const auto count = [&ran]() {
                ++ran;
            };
            // Before the main thread itself has asked for anything.
            on_another_thread([&count]() {
                std::ignore = dross::runloop::main().perform(count);
                std::ignore = dross::thread::main().perform(count);
                std::ignore = dross::operation_queue::main().enqueue(count);
            });
            dross::runloop::main().run_for(kLoopTime);
            found.check(ran == 3, "running all that was given to main()");
        });
        EXPECT_EQ(failures, 0);
    });
}

TEST_P(fork_test, a_child_of_the_child_follows_the_same_rule)
{
    if (! kChildMayStartThreads) {
        GTEST_SKIP() << "ThreadSanitizer lets this child start no thread";
    }
    on_another_thread([]() {
        GetParam().use();
        const int failures = failures_in_child([](findings& found) {
            check_the_caller_is_main(found);
            found.check(failures_in_child(check_the_caller_is_main) == 0, "right in a child of the main thread");
            on_another_thread([&found]() {
                GetParam().use();
                found.check(failures_in_child(check_the_caller_is_main) == 0, "right in a child of another thread");
            });
        });
        EXPECT_EQ(failures, 0);
    });
}

INSTANTIATE_TEST_SUITE_P(after_using,
                         fork_test,
                         testing::Values(used_before{ "nothing", []() {
                                                     } },
                                         used_before{ "the_current_queue", []() {
                                                         std::ignore = dross::operation_queue::current();
                                                     } },
                                         used_before{ "the_main_loop", []() {
                                                         std::ignore = dross::runloop::main();
                                                     } },
                                         used_before{ "the_current_loop", []() {
                                                         std::ignore = dross::runloop::current();
                                                     } },
                                         used_before{ "the_current_thread", []() {
                                                         std::ignore = dross::thread::current();
                                                     } }),
                         name_of);

TEST(fork_once_test, a_thread_dross_started_is_the_main_one_of_the_child)
{
    int failures = -1;
    auto worker = dross::thread::create([&failures]() {
        failures = failures_in_child(check_the_caller_is_main);
    });
    ASSERT_TRUE(worker.has_value());
    worker->join();
    EXPECT_EQ(failures, 0);
}

TEST(fork_once_test, the_loop_a_task_forks_from_is_the_one_still_running_in_the_child)
{
    int failures = -1;
    auto worker = dross::thread::create();
    ASSERT_TRUE(worker.has_value());
    ASSERT_TRUE(worker->perform([&failures]() {
        failures = failures_in_child([](findings& found) {
            found.check(dross::runloop::main().is_running(), "running the main loop");
            found.check(dross::runloop::main() == dross::runloop::current(), "on the main loop");
        });
    }));
    ASSERT_TRUE(worker->perform([]() {
        dross::thread::current().quit();
    }));
    worker->join();
    EXPECT_EQ(failures, 0);
}

TEST(fork_once_test, a_queues_worker_gets_its_callbacks_on_the_main_loop_of_the_child)
{
    int failures = -1;
    const auto queue = dross::operation_queue::create(1);
    ASSERT_TRUE(queue.has_value());
    auto forking = *queue;
    ASSERT_TRUE(forking.enqueue([&failures]() {
        failures = failures_in_child([](findings& found) {
            check_the_caller_is_main(found);
            bool called = false;
            std::ignore = dross::operation_queue::main().enqueue([]() {
            }, [&called](const auto&...) {
                called = true;
            });
            dross::runloop::main().run_for(kLoopTime);
            found.check(called, "calling back on the main loop");
        });
    }));
    ASSERT_TRUE(forking.wait_for(std::chrono::seconds{ 30 }));
    EXPECT_EQ(failures, 0);
}

TEST(fork_once_test, the_child_of_another_thread_leaves_the_parents_main_work_alone)
{
    dross_test::reset_main_loop();
    bool ran = false;
    std::ignore = dross::runloop::main().perform([&ran]() {
        ran = true;
    });
    on_another_thread([&ran]() {
        const int failures = failures_in_child([&ran](findings& found) {
            dross::runloop::main().run_for(kLoopTime);
            found.check(! ran, "leaving the parent's task alone");
        });
        EXPECT_EQ(failures, 0);
    });
    dross::runloop::main().run_pending();
    EXPECT_TRUE(ran);
}

TEST(fork_once_test, a_parent_whose_main_thread_used_everything_makes_no_difference)
{
    dross_test::reset_main_loop();
    const auto queue = dross::operation_queue::main();
    const auto main = dross::thread::main();
    on_another_thread([&queue, &main]() {
        const int failures = failures_in_child([&queue, &main](findings& found) {
            check_the_caller_is_main(found);
            found.check(dross::operation_queue::main() != queue, "on a queue of its own");
            found.check(dross::thread::main() != main, "a thread of its own");
            found.check(! main.is_current(), "told apart from the parent's main thread");
        });
        EXPECT_EQ(failures, 0);
    });
}

// A lock one of them holds at the fork would stay held in the child.
TEST(fork_once_test, other_threads_using_what_the_child_goes_on_with_leave_it_usable)
{
    constexpr int kForks = 40;
    on_another_thread([]() {
        auto loop = dross::runloop::current();
        auto self = dross::thread::current();
        std::atomic<bool> done{ false };
        // One thread for each lock, as one waiting for a lock holds no other.
        const auto keep_doing = [&done](const std::function<void()>& what) {
            return std::thread{ [&done, what]() {
                while (! done.load()) {
                    what();
                }
            } };
        };
        std::thread on_the_loop = keep_doing([&loop]() {
            std::ignore = loop.pending_count();
        });
        std::thread on_the_thread = keep_doing([&self]() {
            std::ignore = self.finished();
        });
        std::thread on_the_list = keep_doing([]() {
            std::ignore = dross::thread::all();
        });
        int failed = 0;
        for (int i = 0; (i < kForks) && (failed == 0); ++i) {
            failed = failures_in_child([](findings& found) {
                found.check(dross::runloop::main().empty(), "an empty loop");
                found.check(dross::thread::main().running(), "running");
                found.check(! dross::thread::all().empty(), "listed");
            });
        }
        done.store(true);
        on_the_loop.join();
        on_the_thread.join();
        on_the_list.join();
        EXPECT_EQ(failed, 0);
    });
}

// All of it in a child, as handlers cannot be taken back. That child has not
// used the library when it registers them, as long as this runs in a process
// of its own, which is how ctest runs it.
TEST(fork_once_test, handlers_the_program_registered_first_may_use_the_library)
{
    const int failures = failures_in_child([](findings& found) {
        const auto use = []() {
            std::ignore = dross::thread::all();
            std::ignore = dross::runloop::current().pending_count();
            std::ignore = dross::runloop::main().pending_count();
        };
        found.check(::pthread_atfork(use, use, use) == 0, "registered");
        on_another_thread([&found]() {
            std::ignore = dross::thread::current();
            found.check(failures_in_child(check_the_caller_is_main) == 0, "a child that works");
        });
    });
    EXPECT_EQ(failures, 0);
}

TEST(fork_once_test, the_child_of_the_main_thread_keeps_its_loop_and_gets_its_own_id)
{
    dross_test::reset_main_loop();
    const auto loop = dross::runloop::main();
    const auto queue = dross::operation_queue::main();
    const auto main = dross::thread::main();
    ASSERT_EQ(main.native_id(), dross::native::thread_id());

    const int failures = failures_in_child([&loop, &queue, &main](findings& found) {
        check_the_caller_is_main(found);
        found.check(dross::runloop::main() == loop, "the loop it had");
        found.check(dross::operation_queue::main() == queue, "the queue it had");
        found.check(dross::thread::main() == main, "the thread it was");
    });
    EXPECT_EQ(failures, 0);
    EXPECT_EQ(main.native_id(), dross::native::thread_id());
}

// The main thread has asked the library for nothing when it forks, as long as
// this runs in a process of its own, which is how ctest runs it.
TEST(fork_once_test, the_child_of_a_main_thread_yet_to_use_the_library_keeps_what_it_was_given)
{
    int ran = 0;
    on_another_thread([&ran]() {
        std::ignore = dross::runloop::main().perform([&ran]() {
            ++ran;
        });
    });
    const int failures = failures_in_child([&ran](findings& found) {
        dross::runloop::main().run_pending();
        found.check(ran == 1, "running what the main thread was given before the fork");
    });
    EXPECT_EQ(failures, 0);
    dross::runloop::main().run_pending();
    EXPECT_EQ(ran, 1);
}
