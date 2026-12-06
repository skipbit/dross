#include "dross/thread/operation_queue.h"
#include "dross/thread/runloop.h"
#include "dross/thread/thread.h"
#include "test_support.h"
#include "thread/operation_queue_access.h"
#include "thread/time_source.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <thread>

namespace {

using dross_test::event;
using dross_test::reset_main_loop;

constexpr std::chrono::milliseconds kShortIdle{ 20 };

// Long enough for a quiet worker with kShortIdle to have left.
constexpr std::chrono::milliseconds kWorkerGone{ 200 };

// What a callback saw, written on the thread it ran on and read once its
// event is set.
struct seen final {
    event called;
    std::thread::id on;
    int value{ 0 };
    std::optional<dross::operation_queue> queue;
};

}  // namespace

TEST(thread_callback_test, the_callback_gets_what_the_body_returned_on_the_creating_threads_loop)
{
    auto creator = dross::thread::create().value();
    auto saw = std::make_shared<seen>();
    std::thread::id creator_id;
    event created;

    ASSERT_TRUE(creator.perform([saw, &creator_id, &created]() {
        creator_id = std::this_thread::get_id();
        (void)dross::thread::create([]() {
            return 42;
        }, [saw](int value) {
            saw->value = value;
            saw->on = std::this_thread::get_id();
            saw->called.set();
        });
        created.set();
    }));

    ASSERT_TRUE(created.wait());
    ASSERT_TRUE(saw->called.wait());
    EXPECT_EQ(saw->value, 42);
    EXPECT_EQ(saw->on, creator_id);
    creator.quit();
    creator.join();
}

TEST(thread_callback_test, the_callback_of_a_body_returning_nothing_takes_nothing)
{
    auto creator = dross::thread::create().value();
    auto saw = std::make_shared<seen>();

    ASSERT_TRUE(creator.perform([saw]() {
        (void)dross::thread::create([]() {
        }, [saw]() {
            saw->called.set();
        });
    }));

    EXPECT_TRUE(saw->called.wait());
    creator.quit();
    creator.join();
}

TEST(thread_callback_test, the_callback_comes_once_the_threads_loop_has_ended)
{
    auto creator = dross::thread::create().value();
    auto saw = std::make_shared<seen>();
    auto task_ran = std::make_shared<std::atomic<bool>>(false);
    auto ran_before_callback = std::make_shared<std::atomic<bool>>(false);

    ASSERT_TRUE(creator.perform([saw, task_ran, ran_before_callback]() {
        (void)dross::thread::create([task_ran]() {
            // Runs on the new thread's loop after body has returned, slowly
            // enough that a callback handed on before the loop ends runs
            // first.
            (void)dross::thread::current().perform([task_ran]() {
                std::this_thread::sleep_for(std::chrono::milliseconds{ 50 });
                *task_ran = true;
            });
        }, [saw, task_ran, ran_before_callback]() {
            *ran_before_callback = task_ran->load();
            saw->called.set();
        });
    }));

    ASSERT_TRUE(saw->called.wait());
    EXPECT_TRUE(*ran_before_callback);
    creator.quit();
    creator.join();
}

TEST(thread_callback_test, the_callback_of_a_thread_created_on_the_main_thread_runs_on_the_main_loop)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();
    int got = 0;

    auto worker = dross::thread::create([]() {
        return 7;
    }, [&got](int value) {
        got = value;
    });
    ASSERT_TRUE(worker.has_value());
    worker->join();
    EXPECT_EQ(got, 0);

    loop.run_pending();
    EXPECT_EQ(got, 7);
}

TEST(thread_callback_test, the_callback_runs_on_a_given_queue)
{
    auto queue = dross::operation_queue::create(1).value();
    auto saw = std::make_shared<seen>();

    auto worker = dross::thread::create([]() {
        return 3;
    }, [saw](int value) {
        saw->value = value;
        saw->queue = dross::operation_queue::current();
        saw->called.set();
    }, queue);
    ASSERT_TRUE(worker.has_value());

    ASSERT_TRUE(saw->called.wait());
    EXPECT_EQ(saw->value, 3);
    ASSERT_TRUE(saw->queue.has_value());
    EXPECT_TRUE(*saw->queue == queue);
}

TEST(thread_callback_test, a_given_queue_is_kept_until_the_callback_is_queued_there)
{
    auto saw = std::make_shared<seen>();
    auto release = std::make_shared<event>();
    {
        auto queue = dross::operation_queue::create(1).value();
        auto worker = dross::thread::create([release]() {
            (void)release->wait();
        }, [saw]() {
            saw->called.set();
        }, queue);
        ASSERT_TRUE(worker.has_value());
    }

    release->set();
    EXPECT_TRUE(saw->called.wait());
}

TEST(thread_callback_test, created_on_a_worker_the_callback_runs_on_its_queue_after_the_worker_has_left)
{
    auto queue = dross::operation_queue_access::make(1, dross::time_source::steady(), kShortIdle).value();
    auto saw = std::make_shared<seen>();

    ASSERT_TRUE(queue.enqueue([saw]() {
        (void)dross::thread::create([]() {
            std::this_thread::sleep_for(kWorkerGone);
        }, [saw]() {
            saw->queue = dross::operation_queue::current();
            saw->called.set();
        });
    }));

    ASSERT_TRUE(saw->called.wait());
    ASSERT_TRUE(saw->queue.has_value());
    EXPECT_TRUE(*saw->queue == queue);
}

TEST(thread_callback_test, the_callback_is_dropped_once_the_creating_thread_has_ended)
{
    auto creator = dross::thread::create().value();
    auto called = std::make_shared<std::atomic<bool>>(false);
    auto release = std::make_shared<event>();
    std::optional<dross::thread> worker;
    event created;

    ASSERT_TRUE(creator.perform([&worker, &created, called, release]() {
        worker = dross::thread::create([release]() {
            (void)release->wait();
        }, [called]() {
            *called = true;
        }).value();
        created.set();
    }));
    ASSERT_TRUE(created.wait());
    creator.quit();
    creator.join();

    release->set();
    worker->join();
    EXPECT_FALSE(*called);
}

TEST(thread_callback_test, an_empty_callback_is_not_called_and_the_body_still_runs)
{
    reset_main_loop();
    auto ran = std::make_shared<std::atomic<bool>>(false);

    auto worker = dross::thread::create([ran]() {
        *ran = true;
        return 1;
    }, std::function<void(int)>{});
    ASSERT_TRUE(worker.has_value());
    worker->join();
    dross::runloop::main().run_pending();

    EXPECT_TRUE(*ran);
}

TEST(thread_callback_test, an_empty_body_runs_nothing_and_the_callback_is_not_called)
{
    reset_main_loop();
    bool called = false;

    auto worker = dross::thread::create(std::function<int()>{}, [&called](int) {
        called = true;
    });
    ASSERT_TRUE(worker.has_value());
    worker->join();
    dross::runloop::main().run_pending();

    EXPECT_FALSE(called);
}
