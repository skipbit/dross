#include "dross/thread/operation.h"
#include "dross/thread/operation_queue.h"
#include "dross/thread/runloop.h"
#include "dross/thread/thread.h"
#include "dross/type/error.h"
#include "test_support.h"
#include "thread/operation_queue_access.h"
#include "thread/time_source.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <thread>
#include <tuple>

namespace {

using dross_test::event;
using dross_test::kTimeout;
using dross_test::reset_main_loop;

template <typename Body, typename Callback>
concept thread_with_callback_type = requires(Body body, Callback callback) { dross::thread::create(body, callback); };

template <typename Task, typename Callback>
concept queued_with_callback_type = requires(dross::operation_queue& queue, Task task, Callback callback) { queue.enqueue(task, callback); };

static_assert(thread_with_callback_type<int (*)(), void (*)(int)>);
static_assert(! thread_with_callback_type<std::nullptr_t, void (*)(int)>);
static_assert(! thread_with_callback_type<int (*)(), std::nullptr_t>);
static_assert(queued_with_callback_type<int (*)(), void (*)(std::expected<int, dross::error>)>);
static_assert(! queued_with_callback_type<std::nullptr_t, void (*)(std::expected<int, dross::error>)>);
static_assert(! queued_with_callback_type<int (*)(), std::nullptr_t>);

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
        std::ignore = dross::thread::create([]() {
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
        std::ignore = dross::thread::create([]() {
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
        std::ignore = dross::thread::create([task_ran]() {
            // Runs on the new thread's loop after body has returned, slowly
            // enough that a callback handed on before the loop ends runs
            // first.
            std::ignore = dross::thread::current().perform([task_ran]() {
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

TEST(thread_callback_test, the_callback_runs_on_a_given_queue_after_its_last_handle_has_gone)
{
    auto saw = std::make_shared<seen>();
    auto release = std::make_shared<event>();
    {
        auto queue = dross::operation_queue::create(1).value();
        auto worker = dross::thread::create([release]() {
            std::ignore = release->wait();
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
        std::ignore = dross::thread::create([]() {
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
            std::ignore = release->wait();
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

TEST(thread_callback_test, an_empty_callback_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    const auto body = []() {
        return 1;
    };

    EXPECT_DEATH(std::ignore = dross::thread::create(body, std::function<void(int)>{}), "dross: thread::create: the callback is empty");
}

TEST(thread_callback_test, an_empty_body_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    const auto callback = [](int) {
    };

    EXPECT_DEATH(std::ignore = dross::thread::create(std::function<int()>{}, callback), "dross: thread::create: the body is empty");
}

namespace {

// What a queue's callback saw, written on the thread it ran on and read once
// its event is set.
template <typename T>
struct result_seen final {
    event called;
    std::optional<std::expected<T, dross::error>> got;
    std::thread::id on;
    std::optional<dross::operation_queue> queue;
};

template <typename T>
auto record(const std::shared_ptr<result_seen<T>>& saw)
{
    return [saw](std::expected<T, dross::error> got) {
        saw->got = std::move(got);
        saw->on = std::this_thread::get_id();
        saw->queue = dross::operation_queue::current();
        saw->called.set();
    };
}

}  // namespace

TEST(queue_callback_test, the_callback_gets_what_the_task_returned_on_the_calling_threads_loop)
{
    auto creator = dross::thread::create().value();
    auto queue = dross::operation_queue::create(1).value();
    auto saw = std::make_shared<result_seen<int>>();
    std::thread::id creator_id;
    event queued;

    ASSERT_TRUE(creator.perform([&]() {
        creator_id = std::this_thread::get_id();
        EXPECT_TRUE(queue.enqueue([]() {
            return 5;
        }, record(saw)));
        queued.set();
    }));

    ASSERT_TRUE(queued.wait());
    ASSERT_TRUE(saw->called.wait());
    ASSERT_TRUE(saw->got->has_value());
    EXPECT_EQ(**saw->got, 5);
    EXPECT_EQ(saw->on, creator_id);
    creator.quit();
    creator.join();
}

TEST(queue_callback_test, the_callback_of_a_task_returning_nothing_gets_an_empty_value)
{
    auto queue = dross::operation_queue::create(1).value();
    auto saw = std::make_shared<result_seen<void>>();

    ASSERT_TRUE(queue.enqueue([]() {
    }, record(saw), queue));

    ASSERT_TRUE(saw->called.wait());
    EXPECT_TRUE(saw->got->has_value());
}

TEST(queue_callback_test, the_callback_of_a_cancelled_task_gets_cancelled)
{
    auto queue = dross::operation_queue::create(1).value();
    auto saw = std::make_shared<result_seen<int>>();
    queue.suspend();

    // On the task's own queue, which cancel() hands the callback to with
    // none of the queue's locks held.
    const auto result = queue.enqueue([]() {
        return 1;
    }, record(saw), queue);
    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(queue.cancel(result->id()));
    EXPECT_TRUE(queue.resume());

    ASSERT_TRUE(saw->called.wait());
    EXPECT_TRUE(saw->got->error() == dross::operation_errc::cancelled);
}

TEST(queue_callback_test, the_callback_of_a_task_after_a_cancelled_one_gets_cancelled)
{
    auto queue = dross::operation_queue::create(1).value();
    auto saw = std::make_shared<result_seen<int>>();
    queue.suspend();

    const auto first = queue.enqueue([]() {
    });
    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(queue.enqueue([]() {
        return 1;
    }, record(saw), queue, { .after = { *first } }));
    EXPECT_TRUE(queue.cancel(first->id()));
    EXPECT_TRUE(queue.resume());

    ASSERT_TRUE(saw->called.wait());
    EXPECT_TRUE(saw->got->error() == dross::operation_errc::cancelled);
}

TEST(queue_callback_test, the_callback_of_a_task_cancelled_as_it_is_accepted_gets_cancelled)
{
    auto queue = dross::operation_queue::create(1).value();
    auto saw = std::make_shared<result_seen<int>>();
    queue.suspend();
    const auto first = queue.enqueue([]() {
    });
    ASSERT_TRUE(first.has_value());
    EXPECT_TRUE(queue.cancel(first->id()));
    EXPECT_TRUE(queue.resume());

    const auto result = queue.enqueue([]() {
        return 1;
    }, record(saw), queue, { .after = { *first } });
    ASSERT_TRUE(result.has_value());

    ASSERT_TRUE(saw->called.wait());
    EXPECT_TRUE(saw->got->error() == dross::operation_errc::cancelled);
}

TEST(queue_callback_test, the_callback_runs_on_a_given_queue)
{
    auto queue = dross::operation_queue::create(1).value();
    auto destination = dross::operation_queue::create(1).value();
    auto saw = std::make_shared<result_seen<int>>();

    ASSERT_TRUE(queue.enqueue([]() {
        return 2;
    }, record(saw), destination));

    ASSERT_TRUE(saw->called.wait());
    EXPECT_EQ(**saw->got, 2);
    ASSERT_TRUE(saw->queue.has_value());
    EXPECT_TRUE(*saw->queue == destination);
}

TEST(queue_callback_test, the_callback_runs_on_a_given_queue_after_its_last_handle_has_gone)
{
    auto queue = dross::operation_queue::create(1).value();
    auto saw = std::make_shared<result_seen<void>>();
    auto release = std::make_shared<event>();
    {
        auto destination = dross::operation_queue::create(1).value();
        ASSERT_TRUE(queue.enqueue([release]() {
            std::ignore = release->wait();
        }, record(saw), destination));
    }

    release->set();
    EXPECT_TRUE(saw->called.wait());
}

TEST(queue_callback_test, a_suspended_queue_whose_last_handle_goes_runs_a_task_with_a_callback_to_itself)
{
    auto ran = std::make_shared<event>();
    auto queued = std::make_shared<event>();
    {
        auto queue = dross::operation_queue::create(1).value();
        ASSERT_TRUE(queue.enqueue([ran, queued]() {
            // The callback goes to this same queue, as the caller is its
            // worker.
            auto self = dross::operation_queue::current().value();
            self.suspend();
            EXPECT_TRUE(self.enqueue([ran]() {
                ran->set();
            }, [](std::expected<void, dross::error>) {
            }));
            queued->set();
        }));
        ASSERT_TRUE(queued->wait());
    }

    EXPECT_TRUE(ran->wait());
}

TEST(queue_callback_test, queued_on_a_worker_the_callback_runs_on_its_queue_after_the_worker_has_left)
{
    auto outer = dross::operation_queue_access::make(1, dross::time_source::steady(), kShortIdle).value();
    auto inner = dross::operation_queue::create(1).value();
    auto saw = std::make_shared<result_seen<void>>();

    ASSERT_TRUE(outer.enqueue([inner, saw]() mutable {
        EXPECT_TRUE(inner.enqueue([]() {
            std::this_thread::sleep_for(kWorkerGone);
        }, record(saw)));
    }));

    ASSERT_TRUE(saw->called.wait());
    ASSERT_TRUE(saw->queue.has_value());
    EXPECT_TRUE(*saw->queue == outer);
}

TEST(queue_callback_test, queued_on_a_worker_after_its_queues_last_handle_the_callback_still_runs)
{
    auto other = dross::operation_queue::create(1).value();
    auto saw = std::make_shared<result_seen<void>>();
    auto dropped = std::make_shared<event>();
    {
        auto queue = dross::operation_queue::create(1).value();
        ASSERT_TRUE(queue.enqueue([other, saw, dropped]() mutable {
            std::ignore = dropped->wait();
            // The queue has stopped and runs what is left, so this worker
            // leaves as soon as its loop is empty.
            EXPECT_TRUE(other.enqueue([]() {
                std::this_thread::sleep_for(kWorkerGone);
            }, record(saw)));
        }));
    }

    dropped->set();
    EXPECT_TRUE(saw->called.wait());
}

TEST(queue_callback_test, the_callback_of_a_task_queued_on_the_main_thread_runs_on_the_main_loop)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();
    auto queue = dross::operation_queue::create(1).value();
    std::optional<std::expected<int, dross::error>> got;

    ASSERT_TRUE(queue.enqueue([]() {
        return 9;
    }, [&got](std::expected<int, dross::error> value) {
        got = value;
    }));
    ASSERT_TRUE(queue.wait_for(kTimeout));
    EXPECT_FALSE(got.has_value());

    // The callback may reach the loop just after the queue settles.
    for (int n = 0; (n < 100) && (! got.has_value()); ++n) {
        loop.run_for(std::chrono::milliseconds{ 10 });
    }
    ASSERT_TRUE(got.has_value());
    EXPECT_EQ(**got, 9);
}

TEST(queue_callback_test, a_refused_task_never_calls_its_callback)
{
    auto queue = dross::operation_queue::create(1).value();
    auto called = std::make_shared<std::atomic<bool>>(false);

    const auto result = [&queue, called]() {
        const dross_test::failing_thread_starts failing{ 1 };
        return queue.enqueue([]() {
        }, [called](std::expected<void, dross::error>) {
            *called = true;
        }, queue);
    }();

    ASSERT_FALSE(result.has_value());
    EXPECT_TRUE(result.error() == dross::operation_errc::queue_stopped);
    EXPECT_TRUE(queue.wait_for(kTimeout));
    EXPECT_FALSE(*called);
}

TEST(queue_callback_test, an_empty_task_or_callback_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    auto queue = dross::operation_queue::create(1).value();
    const auto task = []() {
    };
    const auto callback = [](const std::expected<void, dross::error>&) {
    };
    const std::function<void(std::expected<void, dross::error>)> empty;

    EXPECT_DEATH(std::ignore = queue.enqueue(std::function<void()>{}, callback), "dross: operation_queue::enqueue: the task is empty");
    EXPECT_DEATH(std::ignore = queue.enqueue(task, empty), "dross: operation_queue::enqueue: the callback is empty");
    EXPECT_DEATH(std::ignore = queue.enqueue(task, empty, queue), "dross: operation_queue::enqueue: the callback is empty");
}
