#include "dross/thread/runloop.h"
#include "dross/thread/thread.h"
#include "dross/thread/timer.h"
#include "manual_time_source.h"
#include "observed_time_source.h"
#include "test_support.h"
#include "thread/runloop_access.h"
#include "thread/time_source.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using dross_test::call_on_destroy;
using dross_test::event;
using dross_test::kTimeout;
using dross_test::lock_check;
using dross_test::lock_probe;
using dross_test::reset_main_loop;

template <typename F>
concept runloop_task_type = requires(dross::runloop& loop, F task) { loop.perform(task); };

static_assert(runloop_task_type<void (*)()>);
static_assert(! runloop_task_type<std::nullptr_t>);

// Posts a task to its loop each time it is destroyed. Kept small and copied
// without throwing, for the same reason as lock_check.
struct post_on_destroy final {  // NOLINT(cppcoreguidelines-special-member-functions): moving has to copy
    std::shared_ptr<dross::runloop> loop;

    ~post_on_destroy()
    {
        std::ignore = loop->perform([]() {
        });
    }
};
static_assert(std::is_nothrow_copy_constructible_v<post_on_destroy>);

}  // namespace

TEST(runloop_test, two_handles_from_one_thread_name_the_same_loop)
{
    EXPECT_TRUE(dross::runloop::current() == dross::runloop::current());
}

TEST(runloop_test, the_main_threads_current_loop_is_the_main_loop)
{
    EXPECT_TRUE(dross::runloop::current() == dross::runloop::main());
}

TEST(runloop_test, a_copied_handle_names_the_same_loop)
{
    const dross::runloop original = dross::runloop::current();
    const dross::runloop copy = original;

    EXPECT_TRUE(copy == original);
}

TEST(runloop_test, another_thread_has_its_own_loop)
{
    const dross::runloop mine = dross::runloop::current();

    std::optional<dross::runloop> theirs;
    std::thread worker{ [&theirs]() {
        theirs = dross::runloop::current();
    } };
    worker.join();

    ASSERT_TRUE(theirs.has_value());
    EXPECT_FALSE(*theirs == mine);
}

TEST(runloop_test, a_worker_reaches_the_same_main_loop)
{
    const dross::runloop here = dross::runloop::main();

    std::optional<dross::runloop> there;
    std::thread worker{ [&there]() {
        there = dross::runloop::main();
    } };
    worker.join();

    ASSERT_TRUE(there.has_value());
    EXPECT_TRUE(*there == here);
}

TEST(runloop_test, perform_queues_without_running)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    EXPECT_TRUE(loop.empty());
    EXPECT_TRUE(loop.perform([]() {
    }));
    EXPECT_EQ(loop.pending_count(), 1U);
    EXPECT_FALSE(loop.empty());

    loop.clear();
    EXPECT_TRUE(loop.empty());
}

TEST(runloop_test, performing_an_empty_task_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    dross::runloop loop = dross::runloop::current();

    EXPECT_DEATH(std::ignore = loop.perform(std::function<void()>{}), "dross: runloop::perform: the task is empty");
}

TEST(runloop_test, perform_returns_no_id_after_the_thread_ended)
{
    std::optional<dross::runloop> theirs;
    std::thread worker{ [&theirs]() {
        theirs = dross::runloop::current();
    } };
    worker.join();

    ASSERT_TRUE(theirs.has_value());
    EXPECT_FALSE(theirs->perform([]() {
    }));
}

TEST(runloop_test, run_pending_runs_what_is_queued_in_order)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    std::vector<int> order;
    std::ignore = loop.perform([&order]() {
        order.push_back(1);
    });
    std::ignore = loop.perform([&order]() {
        order.push_back(2);
    });

    EXPECT_EQ(loop.run_pending(), 2U);
    EXPECT_EQ(order, (std::vector<int>{ 1, 2 }));
    EXPECT_TRUE(loop.empty());
}

TEST(runloop_test, run_pending_leaves_a_task_that_a_task_added)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    std::ignore = loop.perform([loop]() mutable {
        std::ignore = loop.perform([]() {
        });
    });

    EXPECT_EQ(loop.run_pending(), 1U);
    EXPECT_EQ(loop.pending_count(), 1U);

    loop.clear();
}

TEST(runloop_test, run_pending_does_not_run_a_task_added_by_a_task_that_cleared)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    bool c_ran = false;
    std::ignore = loop.perform([loop, &c_ran]() mutable {
        loop.clear();
        std::ignore = loop.perform([&c_ran]() {
            c_ran = true;
        });
    });
    std::ignore = loop.perform([]() {
    });

    EXPECT_EQ(loop.run_pending(), 1U);
    EXPECT_FALSE(c_ran);
    EXPECT_EQ(loop.pending_count(), 1U);

    loop.clear();
}

TEST(runloop_test, clear_discards_the_queue)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    bool ran = false;
    std::ignore = loop.perform([&ran]() {
        ran = true;
    });
    loop.clear();

    EXPECT_EQ(loop.run_pending(), 0U);
    EXPECT_FALSE(ran);
}

TEST(runloop_test, perform_returns_a_later_id_for_a_later_task)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    const auto first = loop.perform([]() {
    });
    const auto second = loop.perform([]() {
    });

    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(second.has_value());
    EXPECT_NE(*first, *second);
    EXPECT_LT(*first, *second);

    loop.clear();
}

TEST(runloop_test, tasks_posted_from_several_threads_run_in_the_order_of_their_ids)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;
    constexpr std::size_t kPosters = 4;
    constexpr std::size_t kTasksPerPoster = 2000;

    // ids[p][n] is the id of poster p's task n; ran is filled by the tasks
    // themselves, on this thread, as run_pending() runs them.
    std::vector<std::vector<std::optional<dross::runloop::task_id>>> ids(
        kPosters, std::vector<std::optional<dross::runloop::task_id>>(kTasksPerPoster));
    std::vector<std::pair<std::size_t, std::size_t>> ran;
    ran.reserve(kPosters * kTasksPerPoster);

    std::vector<std::thread> posters;
    for (std::size_t p = 0; p < kPosters; ++p) {
        posters.emplace_back([&loop, &ids, &ran, p]() {
            for (std::size_t n = 0; n < kTasksPerPoster; ++n) {
                ids[p][n] = loop.perform([&ran, p, n]() {
                    ran.emplace_back(p, n);
                });
            }
        });
    }
    for (auto& each : posters) {
        each.join();
    }

    EXPECT_EQ(loop.run_pending(), kPosters * kTasksPerPoster);
    ASSERT_EQ(ran.size(), kPosters * kTasksPerPoster);
    std::vector<dross::runloop::task_id> in_run_order;
    for (const auto& [p, n] : ran) {
        ASSERT_TRUE(ids[p][n].has_value());
        in_run_order.push_back(*ids[p][n]);
    }
    EXPECT_TRUE(std::is_sorted(in_run_order.begin(), in_run_order.end()));
}

TEST(runloop_test, cancel_takes_a_queued_task_off_and_leaves_the_others)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    std::vector<int> order;
    std::ignore = loop.perform([&order]() {
        order.push_back(1);
    });
    const auto second = loop.perform([&order]() {
        order.push_back(2);
    });
    std::ignore = loop.perform([&order]() {
        order.push_back(3);
    });
    ASSERT_TRUE(second.has_value());

    EXPECT_TRUE(loop.cancel(*second));
    EXPECT_EQ(loop.pending_count(), 2U);
    EXPECT_EQ(loop.run_pending(), 2U);
    EXPECT_EQ(order, (std::vector<int>{ 1, 3 }));
}

TEST(runloop_test, cancel_releases_what_the_task_captured)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    auto captured = std::make_shared<int>(0);
    const auto id = loop.perform([captured]() {
    });
    ASSERT_TRUE(id.has_value());
    EXPECT_EQ(captured.use_count(), 2);

    EXPECT_TRUE(loop.cancel(*id));
    EXPECT_EQ(captured.use_count(), 1);
}

TEST(runloop_test, cancel_reports_false_for_a_task_already_taken_off)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    const auto id = loop.perform([]() {
    });
    ASSERT_TRUE(id.has_value());

    EXPECT_TRUE(loop.cancel(*id));
    EXPECT_FALSE(loop.cancel(*id));
}

TEST(runloop_test, cancel_reports_false_once_the_task_has_run)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    const auto id = loop.perform([]() {
    });
    ASSERT_TRUE(id.has_value());
    EXPECT_EQ(loop.run_pending(), 1U);

    EXPECT_FALSE(loop.cancel(*id));
}

TEST(runloop_test, cancel_reports_false_for_the_task_that_is_running)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    std::optional<dross::runloop::task_id> self;
    std::optional<bool> cancelled;
    self = loop.perform([loop, &self, &cancelled]() mutable {
        cancelled = loop.cancel(*self);
    });
    ASSERT_TRUE(self.has_value());

    EXPECT_EQ(loop.run_pending(), 1U);
    EXPECT_EQ(cancelled, false);
}

TEST(runloop_test, cancel_reports_false_for_a_task_clear_discarded)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    const auto id = loop.perform([]() {
    });
    ASSERT_TRUE(id.has_value());
    loop.clear();

    EXPECT_FALSE(loop.cancel(*id));
}

TEST(runloop_test, cancel_reports_false_for_an_id_from_another_loop)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();
    dross::runloop other = dross::runloop_access::standalone(dross::time_source::steady());

    const auto theirs = other.perform([]() {
    });
    ASSERT_TRUE(theirs.has_value());

    EXPECT_FALSE(loop.cancel(*theirs));
    EXPECT_EQ(other.pending_count(), 1U);
}

TEST(runloop_test, cancel_reports_false_for_a_task_dropped_as_the_thread_ended)
{
    std::optional<dross::runloop> theirs;
    std::optional<dross::runloop::task_id> id;
    std::thread worker{ [&theirs, &id]() {
        theirs = dross::runloop::current();
        id = theirs->perform([]() {
        });
    } };
    worker.join();

    ASSERT_TRUE(theirs.has_value());
    ASSERT_TRUE(id.has_value());
    EXPECT_FALSE(theirs->cancel(*id));
}

TEST(runloop_test, quit_ends_run_and_keeps_the_queue)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    std::ignore = loop.perform([]() {
    });
    loop.quit();

    EXPECT_EQ(loop.run(), 0U);
    EXPECT_EQ(loop.pending_count(), 1U);

    loop.clear();
}

TEST(runloop_test, run_pending_does_not_consume_a_pending_quit)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    loop.quit();

    EXPECT_EQ(loop.run_pending(), 0U);

    // A surviving quit makes run_for return at once; a consumed one makes it
    // wait out the full timeout, which would move this clock.
    const auto started = manual.clock->now();
    EXPECT_EQ(loop.run_for(std::chrono::milliseconds{ 200 }), 0U);
    EXPECT_EQ(manual.clock->now(), started);
}

TEST(runloop_test, quit_requested_holds_from_quit_until_the_outermost_run_sees_it)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    EXPECT_FALSE(loop.quit_requested());
    loop.quit();
    EXPECT_TRUE(loop.quit_requested());

    EXPECT_EQ(loop.run_pending(), 0U);
    EXPECT_TRUE(loop.quit_requested());

    EXPECT_EQ(loop.run_for(kTimeout), 0U);
    EXPECT_FALSE(loop.quit_requested());
}

TEST(runloop_test, a_running_task_sees_quit_requested)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;
    bool before = true;
    bool after = false;
    bool after_nested_run = false;

    std::ignore = loop.perform([loop, &before, &after, &after_nested_run]() mutable {
        before = loop.quit_requested();
        loop.quit();
        after = loop.quit_requested();
        loop.run_one();
        after_nested_run = loop.quit_requested();
    });

    EXPECT_EQ(loop.run_for(kTimeout), 1U);
    EXPECT_FALSE(before);
    EXPECT_TRUE(after);
    EXPECT_TRUE(after_nested_run);
    EXPECT_FALSE(loop.quit_requested());
}

TEST(runloop_test, a_quit_from_another_thread_ends_a_waiting_run)
{
    const auto source = std::make_shared<dross_test::observed_time_source>();
    dross::runloop loop = dross::runloop_access::standalone(source);

    // Quits only once run() below is waiting, so the quit is what wakes it.
    std::atomic<bool> saw_wait{ false };
    std::thread worker{ [loop, source, &saw_wait]() mutable {
        saw_wait.store(source->await_untimed_waits(1));
        loop.quit();
    } };

    EXPECT_EQ(loop.run(), 0U);
    worker.join();
    EXPECT_TRUE(saw_wait.load());
}

TEST(runloop_test, run_returns_the_number_of_tasks_it_ran)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    std::ignore = loop.perform([]() {
    });
    std::ignore = loop.perform([]() {
    });
    std::ignore = loop.perform([loop]() mutable {
        loop.quit();
    });

    EXPECT_EQ(loop.run(), 3U);
}

TEST(runloop_test, run_one_returns_false_when_quit_is_pending)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    std::ignore = loop.perform([]() {
    });
    loop.quit();

    EXPECT_FALSE(loop.run_one());

    loop.clear();
}

TEST(runloop_test, a_nested_run_one_does_not_consume_the_outer_quit)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    std::ignore = loop.perform([loop]() mutable {
        loop.quit();
        // Queued so that a nested run_one() ignoring the quit runs this and
        // returns, instead of waiting with nothing to run.
        std::ignore = loop.perform([]() {
        });
        loop.run_one();
    });

    // The quit left for the outer run ends it as soon as the task returns. Had
    // the nested run_one() consumed it, the outer run would wait out the full
    // timeout, which would move this clock.
    const auto started = manual.clock->now();
    EXPECT_EQ(loop.run_for(kTimeout), 1U);
    EXPECT_EQ(manual.clock->now(), started);
    EXPECT_EQ(loop.pending_count(), 1U);
}

TEST(runloop_test, a_worker_hands_work_back_to_the_main_thread)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    std::atomic<std::thread::id> ran_on{};
    std::atomic<bool> queued{ false };
    std::thread worker{ [loop, &ran_on, &queued]() mutable {
        const auto id = loop.perform([loop, &ran_on]() mutable {
            ran_on.store(std::this_thread::get_id());
            loop.quit();
        });
        queued.store(id.has_value());
    } };

    EXPECT_EQ(loop.run_for(std::chrono::seconds{ 5 }), 1U);
    EXPECT_EQ(ran_on.load(), std::this_thread::get_id());

    worker.join();
    EXPECT_TRUE(queued.load());
}

TEST(runloop_test, tasks_from_many_threads_all_arrive)
{
    const auto source = std::make_shared<dross_test::observed_time_source>();
    dross::runloop loop = dross::runloop_access::standalone(source);

    constexpr int kPosters = 4;
    constexpr int kPerPoster = 50;
    constexpr int kTotal = kPosters * kPerPoster;

    std::atomic<int> ran{ 0 };
    std::atomic<int> queued{ 0 };
    std::atomic<int> saw_wait{ 0 };
    std::vector<std::thread> posters;
    posters.reserve(kPosters);
    for (int poster = 0; poster < kPosters; ++poster) {
        posters.emplace_back([loop, source, &ran, &queued, &saw_wait]() mutable {
            // Posts only once the loop is waiting, so the first task to
            // arrive wakes it from another thread.
            if (source->await_waits(1)) {
                saw_wait.fetch_add(1);
            }
            for (int n = 0; n < kPerPoster; ++n) {
                if (loop.perform([loop, &ran]() mutable {
                    // The last task to run ends the run below, however the
                    // posters' tasks interleave.
                    if (ran.fetch_add(1) + 1 == kTotal) {
                        loop.quit();
                    }
                })) {
                    queued.fetch_add(1);
                }
            }
        });
    }

    const std::size_t seen = loop.run_for(kTimeout);

    for (auto& poster : posters) {
        poster.join();
    }

    EXPECT_EQ(saw_wait.load(), kPosters);
    EXPECT_EQ(seen, static_cast<std::size_t>(kTotal));
    EXPECT_EQ(queued.load(), kTotal);
    EXPECT_EQ(ran.load(), kTotal);
    EXPECT_TRUE(loop.empty());
}

TEST(runloop_test, run_for_returns_when_the_timeout_passes)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    const auto started = manual.clock->now();
    EXPECT_EQ(loop.run_for(std::chrono::milliseconds{ 20 }), 0U);
    EXPECT_EQ(manual.clock->now() - started, std::chrono::milliseconds{ 20 });
}

TEST(runloop_test, run_for_runs_what_is_queued)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    std::ignore = loop.perform([]() {
    });
    std::ignore = loop.perform([]() {
    });

    EXPECT_EQ(loop.run_for(std::chrono::milliseconds{ 20 }), 2U);
}

TEST(runloop_test, run_for_zero_runs_nothing)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    std::ignore = loop.perform([]() {
    });

    EXPECT_EQ(loop.run_for(std::chrono::milliseconds{ 0 }), 0U);
    EXPECT_EQ(loop.pending_count(), 1U);

    loop.clear();
}

TEST(runloop_test, run_for_with_a_huge_timeout_does_not_overflow)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    std::ignore = loop.perform([loop]() mutable {
        loop.quit();
    });

    // An overflowed deadline is already past, so run_for would run nothing.
    const auto started = manual.clock->now();
    EXPECT_EQ(loop.run_for(std::chrono::milliseconds::max()), 1U);
    EXPECT_EQ(manual.clock->now(), started);
}

TEST(runloop_test, is_current_names_the_calling_threads_loop_only)
{
    const dross::runloop main_loop = dross::runloop::main();
    EXPECT_TRUE(dross::runloop_access::is_current(main_loop));
    EXPECT_FALSE(dross::runloop_access::is_current(dross::runloop_access::standalone(dross::time_source::steady())));

    bool main_on_other = true;
    bool own_on_other = false;
    std::thread{ [&main_loop, &main_on_other, &own_on_other]() {
        main_on_other = dross::runloop_access::is_current(main_loop);
        own_on_other = dross::runloop_access::is_current(dross::runloop::current());
    } }.join();

    EXPECT_FALSE(main_on_other);
    EXPECT_TRUE(own_on_other);
}

TEST(runloop_test, is_current_names_the_main_loop_on_a_main_thread_that_has_not_asked_for_a_loop)
{
    // A fresh process, whose main thread has not asked for a loop yet.
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(
        {
            std::optional<dross::runloop> main_loop;
            std::thread{ [&main_loop]() {
                main_loop = dross::runloop::main();
            } }.join();
            std::exit(dross::runloop_access::is_current(*main_loop) ? 0 : 1);
        },
        testing::ExitedWithCode(0),
        "");
}

TEST(runloop_test, running_work_is_true_only_while_a_task_runs)
{
    dross::runloop loop = dross::runloop_access::standalone(dross::time_source::steady());

    bool seen = false;
    std::ignore = loop.perform([loop, &seen]() {
        seen = dross::runloop_access::running_work(loop);
    });

    EXPECT_FALSE(dross::runloop_access::running_work(loop));
    loop.run_pending();

    EXPECT_TRUE(seen);
    EXPECT_FALSE(dross::runloop_access::running_work(loop));
}

TEST(runloop_test, is_running_is_true_inside_a_task)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    bool seen = false;
    std::ignore = loop.perform([loop, &seen]() mutable {
        seen = loop.is_running();
    });

    EXPECT_FALSE(loop.is_running());
    loop.run_pending();

    EXPECT_TRUE(seen);
    EXPECT_FALSE(loop.is_running());
}

TEST(runloop_test, run_pending_from_inside_a_task_restores_the_outer_running_state)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    bool seen_inside_inner_task = false;
    bool seen_after_inner_run = false;
    std::ignore = loop.perform([loop, &seen_inside_inner_task, &seen_after_inner_run]() mutable {
        std::ignore = loop.perform([loop, &seen_inside_inner_task]() mutable {
            seen_inside_inner_task = loop.is_running();
        });
        loop.run_pending();
        seen_after_inner_run = loop.is_running();
    });

    loop.run_pending();

    EXPECT_TRUE(seen_inside_inner_task);
    EXPECT_TRUE(seen_after_inner_run);
    EXPECT_FALSE(loop.is_running());
}

TEST(runloop_test, a_task_that_lets_an_exception_out_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH(
        {
            dross::runloop loop = dross::runloop_access::standalone(dross::time_source::steady());
            std::ignore = loop.perform([]() {
                throw std::runtime_error{ "from a task" };
            });
            loop.run_pending();
        },
        "dross: runloop: a task or a timer's callback let an exception out: from a task");
}

TEST(runloop_test, a_task_that_lets_out_what_is_not_a_std_exception_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH(
        {
            dross::runloop loop = dross::runloop_access::standalone(dross::time_source::steady());
            std::ignore = loop.perform([]() {
                throw 1;
            });
            loop.run();
        },
        "dross: runloop: a task or a timer's callback let an exception out");
}

TEST(runloop_test, a_due_timer_fires_before_a_queued_task)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    std::vector<int> order;
    std::ignore = loop.perform([&order]() {
        order.push_back(2);
    });
    const dross::timer t = dross::timer::once(std::chrono::milliseconds{ 0 }, [&order](const dross::timer&) {
        order.push_back(1);
    }, loop);

    EXPECT_EQ(loop.run_pending(), 2U);
    EXPECT_EQ(order, (std::vector<int>{ 1, 2 }));
    EXPECT_FALSE(t.valid());
}

TEST(runloop_test, run_pending_does_not_run_a_task_a_timer_posts_in_the_same_call)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    int timer_fired = 0;
    int task_ran = 0;
    const dross::timer t = dross::timer::once(std::chrono::milliseconds{ 0 }, [&loop, &timer_fired, &task_ran](const dross::timer&) {
        ++timer_fired;
        std::ignore = loop.perform([&task_ran]() {
            ++task_ran;
        });
    }, loop);

    // The cutoff for this call's own task drain must be read before the
    // timer above runs, not after: otherwise the task it posts falls inside
    // this call's own cutoff and runs in the same call that queued it.
    EXPECT_EQ(loop.run_pending(), 1U);
    EXPECT_EQ(timer_fired, 1);
    EXPECT_EQ(task_ran, 0);
    EXPECT_EQ(loop.pending_count(), 1U);

    loop.clear();
    EXPECT_FALSE(t.valid());
}

TEST(runloop_test, run_for_with_the_most_negative_timeout_does_not_overflow)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    // Exercises deadline::after() with the most negative value a caller can
    // give; this is what the address-and-undefined sanitizer job installs
    // to catch a regression of the signed-overflow bug on this conversion.
    EXPECT_EQ(loop.run_for(std::chrono::milliseconds::min()), 0U);
}

TEST(runloop_test, ending_a_loop_releases_its_queued_tasks_and_timers_on_that_thread)
{
    // A shared_ptr with a custom deleter, rather than a counting member with
    // its own destructor, so incidental copies made while the task or timer
    // travels through std::function and this loop's own containers do not
    // themselves count as a release: only the very last reference does.
    auto released = std::make_shared<std::atomic<int>>(0);
    auto released_on_owner = std::make_shared<std::atomic<int>>(0);
    // Outlives the thread, so the timer is still running when the loop ends.
    std::optional<dross::timer> kept;

    std::thread worker{ [released, released_on_owner, &kept]() {
        const auto owner = std::this_thread::get_id();
        dross::runloop loop = dross::runloop::current();

        const auto make_resource = [released, released_on_owner, owner]() {
            return std::shared_ptr<int>(new int{ 0 }, [released, released_on_owner, owner](const int* p) {
                delete p;
                released->fetch_add(1);
                if (std::this_thread::get_id() == owner) {
                    released_on_owner->fetch_add(1);
                }
            });
        };

        std::ignore = loop.perform([resource = make_resource()]() {
        });
        kept = dross::timer::once(std::chrono::hours{ 1 }, [resource = make_resource()](const dross::timer&) {
        }, loop);

        // The thread ends here without ever calling run(): neither the task
        // nor the timer above ever fires.
    } };
    worker.join();

    EXPECT_EQ(released->load(), 2);
    EXPECT_EQ(released_on_owner->load(), 2);
    EXPECT_FALSE(kept->valid());
}

TEST(runloop_test, current_is_defined_from_a_thread_local_destructor_that_outlives_the_holder)
{
    std::optional<bool> performed;

    std::thread worker{ [&performed]() {
        // Constructed before this thread ever touches its own run loop, so
        // it is destroyed after that loop's own holder, the same ordering
        // that makes a user's own thread-local destructor run after this
        // library's when the user's was constructed first. See
        // current_is_defined_from_a_thread_local_destructor_that_outlives_the_holder
        // in test_thread.cpp for the equivalent covering thread::current().
        thread_local const call_on_destroy kProbe{ [&performed]() {
            dross::runloop loop = dross::runloop::current();
            const auto id = loop.perform([]() {
            });
            performed = id.has_value();
        } };
        static_cast<void>(kProbe);

        static_cast<void>(dross::runloop::current());
    } };
    worker.join();

    ASSERT_TRUE(performed.has_value());
    EXPECT_FALSE(*performed);
}

TEST(runloop_test, a_task_is_copied_and_destroyed_only_outside_the_loops_lock)
{
    dross::runloop loop = dross::runloop_access::standalone(dross::time_source::steady());
    const lock_check check{ std::make_shared<lock_probe>([loop]() {
        static_cast<void>(loop.pending_count());
    }) };

    const auto post_from_another_thread = [&loop, &check](int count) {
        std::atomic<int> queued{ 0 };
        std::thread poster{ [loop, check, count, &queued]() mutable {
            for (int n = 0; n < count; ++n) {
                if (loop.perform([check]() {
                })) {
                    queued.fetch_add(1);
                }
            }
        } };
        poster.join();
        return queued.load();
    };

    // Through each way a task leaves the queue: taken by run_one(), which
    // shares its path with run() and run_for(), taken by run_pending(), and
    // discarded by clear().
    ASSERT_EQ(post_from_another_thread(3), 3);
    EXPECT_TRUE(loop.run_one());
    EXPECT_EQ(loop.run_pending(), 2U);
    ASSERT_EQ(post_from_another_thread(1), 1);
    loop.clear();

    EXPECT_GT(check.state->checked.load(), 0);
    EXPECT_EQ(check.state->blocked.load(), 0);
}

TEST(runloop_test, a_task_whose_capture_posts_to_the_loop_as_it_is_destroyed_does_not_deadlock)
{
    auto loop = std::make_shared<dross::runloop>(dross::runloop_access::standalone(dross::time_source::steady()));
    auto posted = std::make_shared<event>();
    auto ran = std::make_shared<event>();

    // On a thread of its own, so a deadlock fails the test instead of
    // hanging it.
    std::thread{ [loop, posted, ran]() {
        if (loop->perform([capture = post_on_destroy{ loop }]() {
        })) {
            posted->set();
        }
        loop->run_pending();
        ran->set();
    } }.detach();

    EXPECT_TRUE(posted->wait());
    EXPECT_TRUE(ran->wait());
}

TEST(runloop_test, a_suspended_loop_runs_nothing_until_resumed)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;
    int ran = 0;

    loop.suspend();
    std::ignore = loop.perform([&ran]() {
        ++ran;
    });

    EXPECT_EQ(loop.run_pending(), 0U);
    EXPECT_EQ(loop.pending_count(), 1U);

    EXPECT_TRUE(loop.resume());
    EXPECT_EQ(loop.run_pending(), 1U);
    EXPECT_EQ(ran, 1);
}

TEST(runloop_test, suspensions_are_counted)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    EXPECT_FALSE(loop.is_suspended());
    loop.suspend();
    loop.suspend();
    EXPECT_TRUE(loop.is_suspended());

    EXPECT_TRUE(loop.resume());
    EXPECT_TRUE(loop.is_suspended());
    EXPECT_TRUE(loop.resume());
    EXPECT_FALSE(loop.is_suspended());
}

TEST(runloop_test, resume_reports_false_with_no_suspend_left)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    EXPECT_FALSE(loop.resume());

    loop.suspend();
    EXPECT_TRUE(loop.resume());
    EXPECT_FALSE(loop.resume());
    EXPECT_FALSE(loop.is_suspended());
}

TEST(runloop_test, a_task_that_suspends_its_loop_finishes_and_the_next_waits)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;
    std::vector<int> order;

    std::ignore = loop.perform([loop, &order]() mutable {
        loop.suspend();
        order.push_back(1);
    });
    std::ignore = loop.perform([&order]() {
        order.push_back(2);
    });

    EXPECT_EQ(loop.run_pending(), 1U);
    EXPECT_EQ(order, (std::vector<int>{ 1 }));
    EXPECT_EQ(loop.pending_count(), 1U);

    EXPECT_TRUE(loop.resume());
    EXPECT_EQ(loop.run_pending(), 1U);
    EXPECT_EQ(order, (std::vector<int>{ 1, 2 }));
}

TEST(runloop_test, a_suspended_run_for_waits_out_its_timeout)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    loop.suspend();
    std::ignore = loop.perform([]() {
    });

    const auto started = manual.clock->now();
    EXPECT_EQ(loop.run_for(std::chrono::milliseconds{ 200 }), 0U);
    EXPECT_EQ(manual.clock->now(), started + std::chrono::milliseconds{ 200 });
    EXPECT_EQ(loop.pending_count(), 1U);

    loop.clear();
}

TEST(runloop_test, a_timer_due_while_suspended_fires_once_after_resume)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;
    int fired = 0;

    dross::timer t = dross::timer::repeating(std::chrono::milliseconds{ 10 }, [&fired](const dross::timer&) {
        ++fired;
    }, loop);

    loop.suspend();
    EXPECT_EQ(loop.run_for(std::chrono::milliseconds{ 100 }), 0U);
    EXPECT_EQ(fired, 0);

    EXPECT_TRUE(loop.resume());
    EXPECT_EQ(loop.run_pending(), 1U);
    EXPECT_EQ(fired, 1);

    t.invalidate();
}

TEST(runloop_test, resume_wakes_a_suspended_run)
{
    const auto source = std::make_shared<dross_test::observed_time_source>();
    dross::runloop loop = dross::runloop_access::standalone(source);
    bool ran = false;

    loop.suspend();
    std::ignore = loop.perform([&ran]() {
        ran = true;
    });

    // Resumes only once run_one() below is waiting, so the resume is what
    // wakes it.
    std::atomic<bool> saw_wait{ false };
    std::thread resumer{ [loop, source, &saw_wait]() mutable {
        saw_wait.store(source->await_untimed_waits(1));
        std::ignore = loop.resume();
    } };

    EXPECT_TRUE(loop.run_one());
    resumer.join();
    EXPECT_TRUE(saw_wait.load());
    EXPECT_TRUE(ran);
}

TEST(runloop_test, quit_ends_a_suspended_run_and_leaves_it_suspended)
{
    const auto source = std::make_shared<dross_test::observed_time_source>();
    dross::runloop loop = dross::runloop_access::standalone(source);

    loop.suspend();
    std::ignore = loop.perform([]() {
    });

    std::atomic<bool> saw_wait{ false };
    std::thread quitter{ [loop, source, &saw_wait]() mutable {
        saw_wait.store(source->await_untimed_waits(1));
        loop.quit();
    } };

    EXPECT_EQ(loop.run(), 0U);
    quitter.join();
    EXPECT_TRUE(saw_wait.load());
    EXPECT_TRUE(loop.is_suspended());
    EXPECT_EQ(loop.pending_count(), 1U);

    loop.clear();
}

TEST(runloop_test, wait_while_suspended_returns_at_once_when_not_suspended)
{
    const auto source = std::make_shared<dross_test::observed_time_source>();
    dross::runloop loop = dross::runloop_access::standalone(source);

    loop.wait_while_suspended();

    EXPECT_EQ(source->waits(), 0U);
}

TEST(runloop_test, wait_while_suspended_sleeps_until_resume)
{
    auto suspended = std::make_shared<event>();
    auto returned = std::make_shared<event>();
    auto worker = dross::thread::create([suspended, returned]() {
        dross::runloop loop = dross::runloop::current();
        loop.suspend();
        suspended->set();
        loop.wait_while_suspended();
        returned->set();
    }).value();

    ASSERT_TRUE(suspended->wait());
    // Long enough for a call that did not sleep to have returned.
    EXPECT_FALSE(returned->wait(std::chrono::milliseconds{ 50 }));
    EXPECT_TRUE(worker.resume());

    EXPECT_TRUE(returned->wait());
    EXPECT_TRUE(worker.join_for(kTimeout));
}

TEST(runloop_test, wait_while_suspended_returns_on_quit)
{
    auto suspended = std::make_shared<event>();
    auto quit_seen = std::make_shared<std::atomic<bool>>(false);
    auto worker = dross::thread::create([suspended, quit_seen]() {
        dross::runloop loop = dross::runloop::current();
        loop.suspend();
        suspended->set();
        loop.wait_while_suspended();
        quit_seen->store(loop.quit_requested());
    }).value();

    ASSERT_TRUE(suspended->wait());
    worker.quit();

    EXPECT_TRUE(worker.join_for(kTimeout));
    EXPECT_TRUE(quit_seen->load());
    EXPECT_TRUE(worker.is_suspended());
}

TEST(runloop_test, wait_while_suspended_returns_at_once_on_a_loop_of_another_thread)
{
    dross::runloop loop = dross::runloop_access::standalone(dross::time_source::steady());
    loop.suspend();
    auto returned = std::make_shared<event>();

    std::thread caller{ [loop, returned]() mutable {
        loop.wait_while_suspended();
        returned->set();
    } };

    EXPECT_TRUE(returned->wait());
    EXPECT_TRUE(loop.resume());
    caller.join();
}
