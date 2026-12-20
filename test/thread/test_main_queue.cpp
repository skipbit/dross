#include "dross/thread/operation.h"
#include "dross/thread/operation_queue.h"
#include "dross/thread/runloop.h"
#include "dross/type/error.h"
#include "test_support.h"
#include "thread/operation_queue_access.h"
#include "thread/runloop_access.h"
#include "thread/time_source.h"

#include <gtest/gtest.h>

#include <chrono>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

namespace {

using dross_test::kTimeout;
using dross_test::reset_main_loop;

dross::runloop make_loop()
{
    return dross::runloop_access::standalone(dross::time_source::steady());
}

dross::operation_queue queue_on(const dross::runloop& loop)
{
    return dross::operation_queue_access::make_on(loop, dross::time_source::steady());
}

// Runs what loop has until nothing is left on it.
void drain(dross::runloop& loop)
{
    for (int n = 0; (n < 100) && (! loop.empty()); ++n) {
        loop.run_pending();
    }
}

}  // namespace

TEST(main_queue_test, main_is_the_same_queue_on_every_call)
{
    EXPECT_TRUE(dross::operation_queue::main() == dross::operation_queue::main());
    EXPECT_EQ(dross::operation_queue::main().max_concurrency(), 1U);
}

TEST(main_queue_test, a_task_runs_on_the_main_thread)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();
    std::optional<std::expected<dross::operation_result, dross::error>> result;
    std::thread{ [&result]() {
        result = dross::operation_queue::main().enqueue([]() {
            return std::this_thread::get_id();
        });
    } }.join();

    drain(loop);

    ASSERT_TRUE(result->has_value());
    EXPECT_EQ((*result)->get_as<std::thread::id>(), std::this_thread::get_id());
}

TEST(main_queue_test, the_main_queue_runs_tasks_with_no_handle_kept)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();
    {
        const auto dropped = dross::operation_queue::main();
    }

    const auto result = dross::operation_queue::main().enqueue([]() {
        return 1;
    });
    drain(loop);

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->get_as<int>(), 1);
}

TEST(main_queue_test, wait_for_on_the_main_thread_returns_at_once)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();
    auto queue = dross::operation_queue::main();
    ASSERT_TRUE(queue.enqueue([]() {
    }));

    const auto started = std::chrono::steady_clock::now();
    const bool finished = queue.wait_for(kTimeout);
    const auto took = std::chrono::steady_clock::now() - started;
    drain(loop);

    EXPECT_FALSE(finished);
    EXPECT_LT(took, kTimeout);
    EXPECT_TRUE(queue.wait_for(std::chrono::milliseconds::zero()));
}

TEST(main_queue_test, waiting_on_the_main_thread_for_a_result_waits_out_the_timeout)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();
    const auto result = dross::operation_queue::main().enqueue([]() {
        return 4;
    });
    ASSERT_TRUE(result.has_value());

    const auto bound = std::chrono::milliseconds{ 50 };
    const auto started = std::chrono::steady_clock::now();
    const bool finished = result->wait_for(bound);
    const auto took = std::chrono::steady_clock::now() - started;
    drain(loop);

    EXPECT_FALSE(finished);
    EXPECT_GE(took, bound);
    EXPECT_EQ(result->get_as<int>(), 4);
}

TEST(main_queue_test, other_work_on_the_loop_runs_between_tasks)
{
    dross::runloop loop = make_loop();
    auto queue = queue_on(loop);
    auto order = std::make_shared<std::vector<std::string>>();

    ASSERT_TRUE(queue.enqueue([order]() {
        order->emplace_back("first");
    }));
    ASSERT_TRUE(queue.enqueue([order]() {
        order->emplace_back("second");
    }));
    ASSERT_TRUE(loop.perform([order]() {
        order->emplace_back("other");
    }));
    drain(loop);

    EXPECT_EQ(*order, (std::vector<std::string>{ "first", "other", "second" }));
}

TEST(main_queue_test, a_higher_priority_task_runs_first)
{
    dross::runloop loop = make_loop();
    auto queue = queue_on(loop);
    auto order = std::make_shared<std::vector<std::string>>();

    ASSERT_TRUE(queue.enqueue([order]() {
        order->emplace_back("low");
    }, { .priority = dross::operation_priority::low }));
    ASSERT_TRUE(queue.enqueue([order]() {
        order->emplace_back("high");
    }, { .priority = dross::operation_priority::high }));
    drain(loop);

    EXPECT_EQ(*order, (std::vector<std::string>{ "high", "low" }));
}

TEST(main_queue_test, a_run_of_the_loop_inside_a_task_does_not_start_the_next)
{
    dross::runloop loop = make_loop();
    auto queue = queue_on(loop);
    auto order = std::make_shared<std::vector<std::string>>();

    ASSERT_TRUE(queue.enqueue([loop, queue, order]() mutable {
        order->emplace_back("first starts");
        const auto second = queue.enqueue([order]() {
            order->emplace_back("second");
        });
        order->emplace_back(second.has_value() ? "second queued" : "second refused");
        loop.run_pending();
        order->emplace_back("first ends");
    }));
    drain(loop);

    EXPECT_EQ(*order, (std::vector<std::string>{ "first starts", "second queued", "first ends", "second" }));
}

TEST(main_queue_test, a_task_that_lets_an_exception_out_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH(
        {
            dross::runloop loop = make_loop();
            auto queue = queue_on(loop);
            std::ignore = queue.enqueue([]() {
                throw std::runtime_error{ "from a task" };
            });
            loop.run_pending();
        },
        "dross: operation_queue: a task let an exception out: from a task");
}

TEST(main_queue_test, a_task_that_lets_out_what_is_not_a_std_exception_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH(
        {
            dross::runloop loop = make_loop();
            auto queue = queue_on(loop);
            std::ignore = queue.enqueue([]() {
                throw 1;
            });
            loop.run_pending();
        },
        "dross: operation_queue: a task let an exception out");
}

TEST(main_queue_test, a_clear_of_the_loop_leaves_the_tasks_of_the_queue_to_run)
{
    dross::runloop loop = make_loop();
    auto queue = queue_on(loop);
    const auto before = queue.enqueue([]() {
        return 1;
    });
    ASSERT_TRUE(before.has_value());

    loop.clear();
    EXPECT_EQ(loop.pending_count(), 1U);
    const auto after = queue.enqueue([]() {
        return 2;
    });
    ASSERT_TRUE(after.has_value());
    drain(loop);

    EXPECT_EQ(before->get_as<int>(), 1);
    EXPECT_EQ(after->get_as<int>(), 2);
}

TEST(main_queue_test, a_loop_that_ends_with_a_task_waiting_is_left_with_nothing_queued)
{
    dross::runloop loop = make_loop();
    auto queue = queue_on(loop);
    ASSERT_TRUE(queue.enqueue([]() {
    }));
    ASSERT_EQ(loop.pending_count(), 1U);

    loop.quit();
    dross::runloop_access::run_to_end(loop);

    EXPECT_TRUE(dross::runloop_access::finished(loop));
    EXPECT_EQ(loop.pending_count(), 0U);
}

TEST(main_queue_test, a_cancelled_task_never_runs)
{
    dross::runloop loop = make_loop();
    auto queue = queue_on(loop);
    auto ran = std::make_shared<bool>(false);
    const auto result = queue.enqueue([ran]() {
        *ran = true;
    });
    ASSERT_TRUE(result.has_value());

    EXPECT_TRUE(queue.cancel(result->id()));
    drain(loop);

    EXPECT_FALSE(*ran);
    EXPECT_TRUE(result->get_as<void>().error() == dross::operation_errc::cancelled);
}

TEST(main_queue_test, a_queue_on_a_loop_that_has_finished_refuses_a_task_as_stopped)
{
    dross::runloop loop = make_loop();
    loop.quit();
    dross::runloop_access::run_to_end(loop);
    auto queue = queue_on(loop);

    const auto result = queue.enqueue([]() {
    });

    ASSERT_FALSE(result.has_value());
    EXPECT_TRUE(result.error() == dross::operation_errc::queue_stopped);
}

TEST(main_queue_test, a_suspended_queue_on_a_loop_starts_a_task_only_after_resume)
{
    dross::runloop loop = make_loop();
    auto queue = queue_on(loop);
    int ran = 0;
    bool loop_task_ran = false;

    queue.suspend();
    ASSERT_TRUE(queue.enqueue([&ran]() {
        ++ran;
    }));
    ASSERT_TRUE(loop.perform([&loop_task_ran]() {
        loop_task_ran = true;
    }));

    drain(loop);
    EXPECT_EQ(ran, 0);
    EXPECT_TRUE(loop_task_ran);

    EXPECT_TRUE(queue.resume());
    drain(loop);
    EXPECT_EQ(ran, 1);
}

TEST(main_queue_test, a_task_that_suspends_its_queue_leaves_nothing_on_the_loop_for_the_next)
{
    dross::runloop loop = make_loop();
    auto queue = queue_on(loop);
    int ran = 0;

    ASSERT_TRUE(queue.enqueue([&queue]() {
        queue.suspend();
    }));
    ASSERT_TRUE(queue.enqueue([&ran]() {
        ++ran;
    }));
    ASSERT_TRUE(loop.run_one());
    EXPECT_EQ(loop.pending_count(), 0U);

    EXPECT_TRUE(queue.resume());
    drain(loop);
    EXPECT_EQ(ran, 1);
}

TEST(main_queue_test, the_main_queue_can_be_suspended_and_resumed)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();
    auto queue = dross::operation_queue::main();
    int ran = 0;

    queue.suspend();
    ASSERT_TRUE(queue.enqueue([&ran]() {
        ++ran;
    }));
    drain(loop);
    EXPECT_EQ(ran, 0);

    EXPECT_TRUE(queue.resume());
    EXPECT_FALSE(queue.is_suspended());
    drain(loop);
    EXPECT_EQ(ran, 1);
}
