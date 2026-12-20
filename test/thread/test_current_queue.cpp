#include "dross/thread/operation_queue.h"
#include "dross/thread/runloop.h"
#include "dross/thread/thread.h"
#include "dross/thread/timer.h"
#include "test_support.h"

#include <gtest/gtest.h>

#include <chrono>
#include <memory>
#include <optional>
#include <thread>
#include <tuple>

namespace {

using dross_test::event;
using dross_test::kTimeout;
using dross_test::reset_main_loop;

// Whether the queue current() gives on the calling thread is queue.
bool current_is(const dross::operation_queue& queue)
{
    const auto current = dross::operation_queue::current();
    return (current.has_value() && (*current == queue));
}

}  // namespace

TEST(current_queue_test, a_task_gets_the_queue_it_runs_on)
{
    auto queue = dross::operation_queue::create(2);
    ASSERT_TRUE(queue.has_value());
    auto other = dross::operation_queue::create(1);
    ASSERT_TRUE(other.has_value());

    const auto result = queue->enqueue([mine = *queue]() {
        return current_is(mine);
    });
    ASSERT_TRUE(result.has_value());
    ASSERT_TRUE(result->wait_for(kTimeout));

    EXPECT_EQ(result->get_as<bool>(), true);
    const auto on_other = other->enqueue([mine = *queue]() {
        return current_is(mine);
    });
    ASSERT_TRUE(on_other.has_value());
    ASSERT_TRUE(on_other->wait_for(kTimeout));
    EXPECT_EQ(on_other->get_as<bool>(), false);
}

TEST(current_queue_test, work_performed_on_a_worker_gets_its_queue)
{
    auto queue = dross::operation_queue::create(1);
    ASSERT_TRUE(queue.has_value());
    auto seen = std::make_shared<bool>(false);
    auto done = std::make_shared<event>();

    ASSERT_TRUE(queue->enqueue([mine = *queue, seen, done]() {
        std::ignore = dross::thread::current().perform([mine, seen, done]() {
            *seen = current_is(mine);
            done->set();
        });
    }));

    ASSERT_TRUE(done->wait());
    EXPECT_TRUE(*seen);
}

TEST(current_queue_test, a_timer_on_a_worker_gets_its_queue)
{
    auto queue = dross::operation_queue::create(1);
    ASSERT_TRUE(queue.has_value());
    const auto loop = queue->enqueue([]() {
        return dross::runloop::current();
    });
    ASSERT_TRUE(loop.has_value());
    ASSERT_TRUE(loop->wait_for(kTimeout));
    auto seen = std::make_shared<bool>(false);
    auto done = std::make_shared<event>();

    const auto fired = dross::timer::once(std::chrono::milliseconds{ 1 }, [mine = *queue, seen, done](const dross::timer&) {
        *seen = current_is(mine);
        done->set();
    }, *loop->get_as<dross::runloop>());

    ASSERT_TRUE(done->wait());
    EXPECT_TRUE(*seen);
}

TEST(current_queue_test, the_main_thread_gets_the_main_queue)
{
    EXPECT_TRUE(current_is(dross::operation_queue::main()));
}

TEST(current_queue_test, a_task_of_the_main_queue_gets_the_main_queue)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();
    const auto result = dross::operation_queue::main().enqueue([]() {
        return current_is(dross::operation_queue::main());
    });
    ASSERT_TRUE(result.has_value());

    for (int n = 0; (n < 100) && (! result->is_finished()); ++n) {
        loop.run_pending();
    }

    EXPECT_EQ(result->get_as<bool>(), true);
}

TEST(current_queue_test, a_thread_of_no_queue_gets_none)
{
    bool none_on_std_thread = false;
    std::thread{ [&none_on_std_thread]() {
        none_on_std_thread = (! dross::operation_queue::current().has_value());
    } }.join();
    EXPECT_TRUE(none_on_std_thread);

    auto started = dross::thread::create();
    ASSERT_TRUE(started.has_value());
    auto none_on_dross_thread = std::make_shared<bool>(false);
    auto done = std::make_shared<event>();
    ASSERT_TRUE(started->perform([none_on_dross_thread, done]() {
        *none_on_dross_thread = (! dross::operation_queue::current().has_value());
        done->set();
    }));
    ASSERT_TRUE(done->wait());
    ASSERT_TRUE(started->perform([]() {
        dross::thread::current().quit();
    }));
    ASSERT_TRUE(started->join_for(kTimeout));
    EXPECT_TRUE(*none_on_dross_thread);
}

TEST(current_queue_test, a_task_left_after_the_last_handle_has_gone_gets_none)
{
    auto dropped = std::make_shared<event>();
    auto done = std::make_shared<event>();
    auto none = std::make_shared<bool>(false);
    {
        auto queue = dross::operation_queue::create(1);
        ASSERT_TRUE(queue.has_value());
        ASSERT_TRUE(queue->enqueue([dropped, done, none]() {
            dropped->wait();
            *none = (! dross::operation_queue::current().has_value());
            done->set();
        }));
    }
    dropped->set();

    ASSERT_TRUE(done->wait());
    EXPECT_TRUE(*none);
}
