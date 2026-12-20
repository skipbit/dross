#include "dross/thread/runloop.h"
#include "dross/thread/thread.h"
#include "dross/thread/timer.h"
#include "manual_time_source.h"
#include "observed_time_source.h"
#include "test_support.h"
#include "thread/runloop_access.h"
#include "thread/time_source.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace {

using dross_test::kTimeout;
using dross_test::reset_main_loop;

template <typename F>
concept repeating_callback_type = requires(std::chrono::milliseconds interval, F callback) { dross::timer::repeating(interval, callback); };

template <typename F>
concept repeating_callback_on_a_loop_type = requires(std::chrono::milliseconds interval, F callback, const dross::runloop& loop) { dross::timer::repeating(interval, callback, loop); };

template <typename F>
concept once_callback_type = requires(std::chrono::milliseconds delay, F callback) { dross::timer::once(delay, callback); };

template <typename F>
concept once_callback_on_a_loop_type = requires(std::chrono::milliseconds delay, F callback, const dross::runloop& loop) { dross::timer::once(delay, callback, loop); };

static_assert(repeating_callback_type<void (*)(dross::timer)>);
static_assert(! repeating_callback_type<std::nullptr_t>);
static_assert(repeating_callback_on_a_loop_type<void (*)(dross::timer)>);
static_assert(! repeating_callback_on_a_loop_type<std::nullptr_t>);
static_assert(once_callback_type<void (*)(dross::timer)>);
static_assert(! once_callback_type<std::nullptr_t>);
static_assert(once_callback_on_a_loop_type<void (*)(dross::timer)>);
static_assert(! once_callback_on_a_loop_type<std::nullptr_t>);

// Runs loop in short slices until predicate() is true or bound passes.
// Short slices, rather than one run_for(bound), keep a test fast once its
// predicate is satisfied instead of waiting out the whole bound regardless.
template <typename Predicate>
void spin_until(dross::runloop& loop, const Predicate& predicate, std::chrono::milliseconds bound = kTimeout)
{
    const auto deadline = std::chrono::steady_clock::now() + bound;
    while ((! predicate()) && std::chrono::steady_clock::now() < deadline) {
        loop.run_for(std::chrono::milliseconds{ 10 });
    }
}

}  // namespace

TEST(timer_test, a_one_shot_fires_once_and_then_invalidates_itself)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    int fire_count = 0;
    const dross::timer t = dross::timer::once(std::chrono::milliseconds{ 0 }, [&fire_count](const dross::timer&) {
        ++fire_count;
    }, loop);

    EXPECT_EQ(loop.run_pending(), 1U);
    EXPECT_EQ(fire_count, 1);
    EXPECT_FALSE(t.valid());
    EXPECT_EQ(loop.timer_count(), 0U);

    EXPECT_EQ(loop.run_for(std::chrono::hours{ 1 }), 0U);
    EXPECT_EQ(fire_count, 1);
}

TEST(timer_test, a_repeating_timer_fires_more_than_once_and_stays_valid)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    int fire_count = 0;
    dross::timer t = dross::timer::repeating(std::chrono::milliseconds{ 10 }, [&fire_count](const dross::timer&) {
        ++fire_count;
    }, loop);

    for (int expected = 1; expected <= 3; ++expected) {
        manual.clock->advance(std::chrono::milliseconds{ 10 });
        EXPECT_EQ(loop.run_pending(), 1U);
        EXPECT_EQ(fire_count, expected);
        EXPECT_TRUE(t.valid());
    }

    t.invalidate();
    EXPECT_EQ(loop.timer_count(), 0U);
}

TEST(timer_test, the_callback_receives_the_timer_and_can_invalidate_itself_from_inside)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    int fire_count = 0;
    dross::timer t = dross::timer::repeating(std::chrono::milliseconds{ 0 }, [&fire_count](dross::timer self) {
        ++fire_count;
        if (fire_count >= 3) {
            self.invalidate();
        }
    }, loop);
    const dross_test::invalidate_on_exit cleanup{ t };

    spin_until(loop, [&t]() {
        return (! t.valid());
    });

    EXPECT_EQ(fire_count, 3);
    EXPECT_FALSE(t.valid());
    EXPECT_EQ(loop.timer_count(), 0U);
}

TEST(timer_test, invalidate_before_the_first_fire_means_it_never_fires)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    int fire_count = 0;
    dross::timer t = dross::timer::once(std::chrono::milliseconds{ 50 }, [&fire_count](const dross::timer&) {
        ++fire_count;
    }, loop);

    t.invalidate();
    EXPECT_FALSE(t.valid());
    EXPECT_EQ(loop.timer_count(), 0U);

    EXPECT_EQ(loop.run_for(std::chrono::milliseconds{ 100 }), 0U);
    EXPECT_EQ(fire_count, 0);
}

TEST(timer_test, invalidate_is_idempotent_and_safe_after_the_timer_has_ended)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    int fire_count = 0;
    dross::timer t = dross::timer::once(std::chrono::milliseconds{ 0 }, [&fire_count](const dross::timer&) {
        ++fire_count;
    }, loop);
    const dross_test::invalidate_on_exit cleanup{ t };

    spin_until(loop, [&fire_count]() {
        return (fire_count > 0);
    });
    ASSERT_FALSE(t.valid());

    // Safe and a no-op after the timer has already ended on its own.
    t.invalidate();
    t.invalidate();
    EXPECT_FALSE(t.valid());
    EXPECT_EQ(fire_count, 1);

    // Also idempotent before any fire at all.
    dross::timer t2 = dross::timer::once(std::chrono::milliseconds{ 50 }, [](const dross::timer&) {
    }, loop);
    const dross_test::invalidate_on_exit cleanup2{ t2 };
    t2.invalidate();
    t2.invalidate();
    EXPECT_FALSE(t2.valid());
}

TEST(timer_test, dropping_the_last_handle_stops_the_timer)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    int fire_count = 0;
    {
        const dross::timer t = dross::timer::repeating(std::chrono::milliseconds{ 10 }, [&fire_count](const dross::timer&) {
            ++fire_count;
        }, loop);
        EXPECT_EQ(loop.timer_count(), 1U);
    }
    EXPECT_EQ(loop.timer_count(), 0U);

    manual.clock->advance(std::chrono::milliseconds{ 10 });
    EXPECT_EQ(loop.run_pending(), 0U);
    EXPECT_EQ(fire_count, 0);
}

TEST(timer_test, a_copy_keeps_the_timer_going_after_the_original_goes)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    int fire_count = 0;
    std::optional<dross::timer> kept;
    {
        const dross::timer t = dross::timer::repeating(std::chrono::milliseconds{ 10 }, [&fire_count](const dross::timer&) {
            ++fire_count;
        }, loop);
        kept = t;
    }

    manual.clock->advance(std::chrono::milliseconds{ 10 });
    EXPECT_EQ(loop.run_pending(), 1U);
    EXPECT_EQ(fire_count, 1);
    EXPECT_TRUE(kept->valid());

    kept.reset();
    EXPECT_EQ(loop.timer_count(), 0U);
}

TEST(timer_test, a_copy_the_callback_keeps_keeps_the_timer_going)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    int fire_count = 0;
    std::optional<dross::timer> kept;
    {
        const dross::timer t = dross::timer::repeating(std::chrono::milliseconds{ 10 }, [&fire_count, &kept](const dross::timer& self) {
            ++fire_count;
            kept = self;
        }, loop);
        manual.clock->advance(std::chrono::milliseconds{ 10 });
        EXPECT_EQ(loop.run_pending(), 1U);
    }

    manual.clock->advance(std::chrono::milliseconds{ 10 });
    EXPECT_EQ(loop.run_pending(), 1U);
    EXPECT_EQ(fire_count, 2);

    kept.reset();
    EXPECT_EQ(loop.timer_count(), 0U);
}

TEST(timer_test, invalidate_releases_the_callback_while_a_handle_remains)
{
    const dross_test::manual_loop manual;
    const dross::runloop& loop = manual.loop;

    auto resource = std::make_shared<int>(0);
    const std::weak_ptr<int> observed = resource;
    dross::timer t = dross::timer::repeating(std::chrono::milliseconds{ 10 }, [held = std::move(resource)](const dross::timer&) {
    }, loop);
    EXPECT_FALSE(observed.expired());

    t.invalidate();
    EXPECT_TRUE(observed.expired());
}

TEST(timer_test, a_callback_holding_its_own_handle_is_released_once_the_timer_stops)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    auto resource = std::make_shared<int>(0);
    const std::weak_ptr<int> observed = resource;
    auto slot = std::make_shared<std::optional<dross::timer>>();
    *slot = dross::timer::repeating(std::chrono::milliseconds{ 10 }, [slot, held = std::move(resource)](const dross::timer&) {
    }, loop);
    const std::weak_ptr<std::optional<dross::timer>> observed_slot = slot;
    dross::timer t = slot->value();

    manual.clock->advance(std::chrono::milliseconds{ 10 });
    EXPECT_EQ(loop.run_pending(), 1U);
    EXPECT_FALSE(observed.expired());

    t.invalidate();
    slot.reset();
    EXPECT_TRUE(observed.expired());
    EXPECT_TRUE(observed_slot.expired());
}

TEST(timer_test, invalidate_from_inside_the_callback_releases_it_once_the_callback_returns)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    auto resource = std::make_shared<int>(0);
    const std::weak_ptr<int> observed = resource;
    bool held_after_invalidate = false;
    const dross::timer t = dross::timer::repeating(std::chrono::milliseconds{ 10 }, [held = std::move(resource), &observed, &held_after_invalidate](dross::timer self) {
        self.invalidate();
        held_after_invalidate = ! observed.expired();
    }, loop);

    manual.clock->advance(std::chrono::milliseconds{ 10 });
    EXPECT_EQ(loop.run_pending(), 1U);
    EXPECT_TRUE(held_after_invalidate);
    EXPECT_TRUE(observed.expired());
    EXPECT_FALSE(t.valid());
}

TEST(timer_test, a_one_shot_releases_its_callback_once_it_has_fired)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    auto resource = std::make_shared<int>(0);
    const std::weak_ptr<int> observed = resource;
    const dross::timer t = dross::timer::once(std::chrono::milliseconds{ 10 }, [held = std::move(resource)](const dross::timer&) {
    }, loop);

    manual.clock->advance(std::chrono::milliseconds{ 10 });
    EXPECT_EQ(loop.run_pending(), 1U);
    EXPECT_TRUE(observed.expired());
    EXPECT_FALSE(t.valid());
}

TEST(timer_test, dropping_the_last_handle_from_another_thread_while_the_loop_is_running)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    std::atomic<int> fire_count{ 0 };
    std::optional<dross::timer> t{ dross::timer::repeating(std::chrono::milliseconds{ 0 }, [&fire_count](const dross::timer&) {
        fire_count.fetch_add(1);
    }, loop) };

    std::thread dropper{ [&t, &fire_count]() {
        while (fire_count.load() < 3) {
            std::this_thread::yield();
        }
        t.reset();
    } };
    spin_until(loop, [&loop]() {
        return (loop.timer_count() == 0U);
    });
    dropper.join();

    EXPECT_EQ(loop.timer_count(), 0U);
    const int after_drop = fire_count.load();
    loop.run_pending();
    EXPECT_EQ(fire_count.load(), after_drop);
}

TEST(timer_test, a_copied_handle_names_the_same_timer)
{
    reset_main_loop();
    const dross::runloop loop = dross::runloop::main();

    dross::timer t = dross::timer::once(std::chrono::milliseconds{ 1000 }, [](const dross::timer&) {
    }, loop);
    const dross_test::invalidate_on_exit cleanup{ t };
    dross::timer copy = t;

    EXPECT_TRUE(copy == t);

    t.invalidate();
    EXPECT_FALSE(copy.valid());

    copy.invalidate();
}

TEST(timer_test, installing_on_an_explicit_loop_runs_on_that_loops_thread)
{
    auto worker = dross::thread::create().value();
    std::optional<dross::runloop> worker_loop;
    dross_test::event captured;

    ASSERT_TRUE(worker.perform([&worker_loop, &captured]() {
        worker_loop = dross::runloop::current();
        captured.set();
    }));

    ASSERT_TRUE(captured.wait());
    ASSERT_TRUE(worker_loop.has_value());

    std::atomic<std::uint64_t> ran_on{ 0 };
    dross_test::event fired;
    const dross::timer t = dross::timer::once(std::chrono::milliseconds{ 0 }, [&ran_on, &fired](const dross::timer&) {
        ran_on.store(dross::thread::current().native_id().value());
        fired.set();
    }, *worker_loop);
    static_cast<void>(t);

    ASSERT_TRUE(fired.wait());

    ASSERT_TRUE(worker.native_id().has_value());
    EXPECT_EQ(ran_on.load(), *worker.native_id());
    EXPECT_NE(ran_on.load(), dross::thread::current().native_id().value_or(0));

    ASSERT_TRUE(worker.perform([]() {
        dross::thread::current().quit();
    }));
    ASSERT_TRUE(worker.join_for(kTimeout));
}

TEST(timer_test, timer_count_rises_on_install_and_falls_on_invalidate_and_after_a_one_shot_fires)
{
    reset_main_loop();
    dross::runloop loop = dross::runloop::main();

    EXPECT_EQ(loop.timer_count(), 0U);

    dross::timer repeating = dross::timer::repeating(std::chrono::milliseconds{ 1000 }, [](const dross::timer&) {
    }, loop);
    const dross_test::invalidate_on_exit cleanup_repeating{ repeating };
    EXPECT_EQ(loop.timer_count(), 1U);

    dross::timer one_shot = dross::timer::once(std::chrono::milliseconds{ 0 }, [](const dross::timer&) {
    }, loop);
    const dross_test::invalidate_on_exit cleanup_one_shot{ one_shot };
    EXPECT_EQ(loop.timer_count(), 2U);

    spin_until(loop, [&one_shot]() {
        return (! one_shot.valid());
    });
    EXPECT_EQ(loop.timer_count(), 1U);

    repeating.invalidate();
    EXPECT_EQ(loop.timer_count(), 0U);
}

TEST(timer_test, run_pending_fires_a_timer_already_due_and_not_one_that_is_not)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    int due_fired = 0;
    int later_fired = 0;
    const dross::timer due = dross::timer::once(std::chrono::milliseconds{ 0 }, [&due_fired](const dross::timer&) {
        ++due_fired;
    }, loop);
    const dross::timer later = dross::timer::once(std::chrono::milliseconds{ 1000 }, [&later_fired](const dross::timer&) {
        ++later_fired;
    }, loop);

    // run_pending() does not wait for later: waiting would move this clock.
    const auto started = manual.clock->now();
    EXPECT_EQ(loop.run_pending(), 1U);
    EXPECT_EQ(manual.clock->now(), started);

    EXPECT_EQ(due_fired, 1);
    EXPECT_EQ(later_fired, 0);
    EXPECT_FALSE(due.valid());
    EXPECT_TRUE(later.valid());
}

TEST(timer_test, a_late_fire_is_not_made_up)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;

    int fire_count = 0;
    dross::timer t = dross::timer::repeating(std::chrono::milliseconds{ 50 }, [&fire_count](const dross::timer&) {
        ++fire_count;
    }, loop);

    // Eight intervals overdue by the time the loop runs. A catch-up
    // implementation, one that reschedules from the deadline that was due
    // rather than from the moment the fire was claimed, works through all
    // eight at once; this one fires once and looks an interval ahead.
    manual.clock->advance(std::chrono::milliseconds{ 400 });
    EXPECT_EQ(loop.run_pending(), 1U);
    EXPECT_EQ(fire_count, 1);

    manual.clock->advance(std::chrono::milliseconds{ 49 });
    EXPECT_EQ(loop.run_pending(), 0U);

    manual.clock->advance(std::chrono::milliseconds{ 1 });
    EXPECT_EQ(loop.run_pending(), 1U);
    EXPECT_EQ(fire_count, 2);

    t.invalidate();
}

TEST(timer_test, a_slow_fire_does_not_shorten_another_timers_next_interval)
{
    dross_test::manual_loop manual;
    dross::runloop& loop = manual.loop;
    const auto started = manual.clock->now();

    // Both overdue by the time the loop is ever run, so the pass that opens
    // below claims both: slow first (its delay is shorter), then fast,
    // which is where a reschedule keyed to the pass boundary rather than to
    // the moment fast is claimed would land its next deadline in the past,
    // since slow's callback has by then run long past that boundary.
    auto clock = manual.clock;
    const dross::timer slow = dross::timer::once(std::chrono::milliseconds{ 0 }, [clock](const dross::timer&) {
        clock->advance(std::chrono::milliseconds{ 200 });
    }, loop);

    std::vector<std::chrono::steady_clock::time_point> fires;
    dross::timer fast = dross::timer::repeating(std::chrono::milliseconds{ 50 }, [clock, &fires](const dross::timer&) {
        fires.push_back(clock->now());
    }, loop);

    manual.clock->advance(std::chrono::milliseconds{ 60 });
    loop.run_for(std::chrono::milliseconds{ 300 });
    fast.invalidate();

    // The first fire is claimed once slow's callback has returned, and
    // every one after it a full interval later.
    ASSERT_GE(fires.size(), 2U);
    EXPECT_EQ(fires[0] - started, std::chrono::milliseconds{ 260 });
    for (std::size_t i = 1; i < fires.size(); ++i) {
        EXPECT_EQ(fires[i] - fires[i - 1], std::chrono::milliseconds{ 50 }) << "gap before fire " << i;
    }
}

// A timer may come due at any point of the loop's own work, such as between
// looking for a due timer and starting to wait. Each step of the clock puts
// that moment somewhere else.
TEST(timer_test, a_timer_coming_due_as_the_loop_starts_to_wait_does_not_end_a_run)
{
    for (std::chrono::microseconds step{ 50 }; step < std::chrono::microseconds{ 1000 }; step += std::chrono::microseconds{ 50 }) {
        SCOPED_TRACE(step.count());
        dross::runloop loop = dross::runloop_access::standalone(std::make_shared<dross_test::ticking_time_source>(step));

        int fire_count = 0;
        const dross::timer t = dross::timer::repeating(std::chrono::milliseconds{ 1 }, [&fire_count, &loop](const dross::timer&) {
            ++fire_count;
            if (fire_count == 5) {
                loop.quit();
            }
        }, loop);

        EXPECT_EQ(loop.run(), 5U);
        EXPECT_EQ(fire_count, 5);
    }
}

TEST(timer_test, a_timer_coming_due_as_the_loop_starts_to_wait_does_not_end_run_one)
{
    for (std::chrono::microseconds step{ 50 }; step < std::chrono::microseconds{ 1000 }; step += std::chrono::microseconds{ 50 }) {
        SCOPED_TRACE(step.count());
        dross::runloop loop = dross::runloop_access::standalone(std::make_shared<dross_test::ticking_time_source>(step));

        int fire_count = 0;
        const dross::timer t = dross::timer::once(std::chrono::milliseconds{ 1 }, [&fire_count](const dross::timer&) {
            ++fire_count;
        }, loop);

        EXPECT_TRUE(loop.run_one());
        EXPECT_EQ(fire_count, 1);
    }
}

TEST(timer_test, a_timer_coming_due_as_the_loop_starts_to_wait_does_not_end_run_for_early)
{
    for (std::chrono::microseconds step{ 50 }; step < std::chrono::microseconds{ 1000 }; step += std::chrono::microseconds{ 50 }) {
        SCOPED_TRACE(step.count());
        const auto clock = std::make_shared<dross_test::ticking_time_source>(step);
        dross::runloop loop = dross::runloop_access::standalone(clock);

        const dross::timer t = dross::timer::repeating(std::chrono::milliseconds{ 1 }, [](const dross::timer&) {
        }, loop);

        const auto started = clock->now();
        loop.run_for(std::chrono::milliseconds{ 20 });
        EXPECT_GE(clock->now() - started, std::chrono::milliseconds{ 20 });
    }
}

TEST(timer_test, a_callback_that_lets_an_exception_out_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH(
        {
            dross::runloop loop = dross::runloop_access::standalone(dross::time_source::steady());
            const dross::timer t = dross::timer::repeating(std::chrono::milliseconds{ 0 }, [](const dross::timer&) {
                throw std::runtime_error{ "from a timer" };
            }, loop);
            loop.run_pending();
        },
        "dross: runloop: a task or a timer's callback let an exception out: from a timer");
}

TEST(timer_test, a_one_shot_callback_that_lets_an_exception_out_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH(
        {
            dross::runloop loop = dross::runloop_access::standalone(dross::time_source::steady());
            const dross::timer t = dross::timer::once(std::chrono::milliseconds{ 0 }, [](const dross::timer&) {
                throw std::runtime_error{ "from a timer" };
            }, loop);
            loop.run_pending();
        },
        "dross: runloop: a task or a timer's callback let an exception out: from a timer");
}

TEST(timer_test, an_empty_callback_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    const std::function<void(dross::timer)> empty;

    EXPECT_DEATH(std::ignore = dross::timer::once(std::chrono::milliseconds{ 0 }, empty), "dross: timer::once: the callback is empty");
    EXPECT_DEATH(std::ignore = dross::timer::repeating(std::chrono::milliseconds{ 0 }, empty), "dross: timer::repeating: the callback is empty");
}

TEST(timer_test, installing_on_a_finished_loop_returns_an_invalid_handle)
{
    std::optional<dross::runloop> ended_loop;
    std::thread worker{ [&ended_loop]() {
        ended_loop = dross::runloop::current();
    } };
    worker.join();
    // The worker thread has ended; its loop is finished.

    ASSERT_TRUE(ended_loop.has_value());
    const dross::timer t = dross::timer::once(std::chrono::milliseconds{ 0 }, [](const dross::timer&) {
    }, *ended_loop);

    EXPECT_FALSE(t.valid());
    EXPECT_EQ(ended_loop->timer_count(), 0U);
}

TEST(timer_test, a_huge_delay_does_not_overflow)
{
    reset_main_loop();
    const dross::runloop loop = dross::runloop::main();

    // Exercises deadline::after() with the largest value a caller can give;
    // this is what the address-and-undefined sanitizer job installs to
    // catch a regression of the signed-overflow bug on this addition.
    const dross::timer t = dross::timer::once(std::chrono::milliseconds::max(), [](const dross::timer&) {
    }, loop);
    const dross_test::invalidate_on_exit cleanup{ t };

    EXPECT_TRUE(t.valid());
    EXPECT_EQ(loop.timer_count(), 1U);
}

TEST(timer_test, installing_a_sooner_timer_cuts_short_a_wait_on_a_later_one)
{
    const auto source = std::make_shared<dross_test::observed_time_source>();
    dross::runloop loop = dross::runloop_access::standalone(source);
    std::thread runner{ [loop]() mutable {
        loop.run();
    } };

    // Far enough out that it never comes due while this test runs. With
    // nothing else installed or queued, the loop's only wait with a deadline
    // is parked on this one.
    dross::timer far = dross::timer::once(std::chrono::hours{ 1 }, [](const dross::timer&) {
    }, loop);
    EXPECT_TRUE(source->await_timed_waits(1));

    // install_timer() notifies the condition variable the parked wait is
    // blocked on. A black-box test cannot isolate that one call by itself,
    // the way it isolates most behaviour here: a notify from anywhere on
    // this loop wakes the same wait regardless of which deadline it was
    // given, so the only way to observe a wake at all is by way of its
    // effect, which is what this checks: a sooner deadline installed while
    // parked on a later one is not missed until the later one's own stale
    // timeout.
    dross_test::event soon_fired;
    const dross::timer soon = dross::timer::once(std::chrono::milliseconds{ 0 }, [&soon_fired](const dross::timer&) {
        soon_fired.set();
    }, loop);

    // If installing soon had not woken the parked loop, it would sleep on
    // until far's deadline, an hour away, and this would reach its bound.
    EXPECT_TRUE(soon_fired.wait());

    far.invalidate();
    loop.quit();
    runner.join();
}

TEST(timer_test, invalidate_from_another_thread_while_the_loop_is_running_it)
{
    const auto source = std::make_shared<dross_test::observed_time_source>();
    dross::runloop loop = dross::runloop_access::standalone(source);
    std::thread runner{ [loop]() mutable {
        loop.run();
    } };

    std::atomic<int> fire_count{ 0 };
    dross_test::event fired;
    dross::timer t = dross::timer::repeating(std::chrono::milliseconds{ 1 }, [&fire_count, &fired](const dross::timer&) {
        fire_count.fetch_add(1);
        fired.set();
    }, loop);
    EXPECT_TRUE(fired.wait());

    // While the timer is installed, every wait the loop begins has a
    // deadline, so this count holds still until invalidate() below.
    const std::size_t untimed_before = source->untimed_waits();

    // Racing this against the runner actively firing the same timer is what
    // exercises the thread sanitizer; see invalidate()'s own doc comment on
    // being callable from any thread.
    t.invalidate();
    EXPECT_FALSE(t.valid());

    // A fire the loop had already taken when invalidate() ran still finishes.
    // The loop begins a wait with no deadline only after that, once no timer
    // is left to wait for, and from then on nothing can fire.
    EXPECT_TRUE(source->await_untimed_waits(untimed_before + 1));
    const int settled = fire_count.load();

    loop.quit();
    runner.join();
    EXPECT_EQ(fire_count.load(), settled);
}
