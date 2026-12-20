#include "dross/thread/runloop.h"
#include "dross/thread/thread.h"
#include "dross/thread/timer.h"
#include "dross/type/error.h"
#include "observed_time_source.h"
#include "test_support.h"
#include "thread/thread_access.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <pthread.h>
#include <system_error>
#include <thread>
#include <tuple>
#include <vector>

namespace {

using dross_test::call_on_destroy;
using dross_test::kTimeout;

template <typename F>
concept thread_task_type = requires(dross::thread& worker, F task) { worker.perform(task); };

template <typename F>
concept creates_thread_type = requires(F body) { dross::thread::create(body); };

static_assert(thread_task_type<void (*)()>);
static_assert(! thread_task_type<std::nullptr_t>);
static_assert(creates_thread_type<void (*)()>);
static_assert(! creates_thread_type<std::nullptr_t>);

// A value the system destroys as the OS thread ends, after the C++
// thread-local destructors on that thread have run, slowly enough that a
// join that does not wait for the thread itself returns first.
class os_thread_end_probe final {
public:
    os_thread_end_probe()
        : _created{ pthread_key_create(&_key, &os_thread_end_probe::on_destroy) == 0 }
    {
    }

    ~os_thread_end_probe()
    {
        if (_created) {
            pthread_key_delete(_key);
        }
    }

    os_thread_end_probe(const os_thread_end_probe& other) = delete;
    os_thread_end_probe(os_thread_end_probe&& other) = delete;
    os_thread_end_probe& operator=(const os_thread_end_probe& other) = delete;
    os_thread_end_probe& operator=(os_thread_end_probe&& other) = delete;

    bool created() const
    {
        return _created;
    }

    // Called on the thread to watch.
    void arm()
    {
        pthread_setspecific(_key, &_destroyed);
    }

    bool destroyed() const
    {
        return _destroyed.load();
    }

private:
    static void on_destroy(void* value)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds{ 100 });
        static_cast<std::atomic<bool>*>(value)->store(true);
    }

    pthread_key_t _key{};
    bool _created;
    std::atomic<bool> _destroyed{ false };
};

}  // namespace

TEST(thread_test, two_handles_from_the_main_thread_name_the_same_thread)
{
    EXPECT_TRUE(dross::thread::current() == dross::thread::current());
}

TEST(thread_test, a_copied_handle_names_the_same_thread)
{
    const dross::thread original = dross::thread::current();
    const dross::thread copy = original;

    EXPECT_TRUE(copy == original);
}

TEST(thread_test, the_main_threads_current_thread_is_the_main_thread)
{
    EXPECT_TRUE(dross::thread::current() == dross::thread::main());
}

TEST(thread_test, two_different_threads_are_not_equal)
{
    auto first = dross::thread::create().value();
    auto second = dross::thread::create().value();

    EXPECT_FALSE(first == second);

    ASSERT_TRUE(first.perform([]() {
        dross::thread::current().quit();
    }));
    ASSERT_TRUE(second.perform([]() {
        dross::thread::current().quit();
    }));
    ASSERT_TRUE(first.join_for(kTimeout));
    ASSERT_TRUE(second.join_for(kTimeout));
}

TEST(thread_test, a_worker_is_not_the_main_thread)
{
    // A handle to the main thread, captured here and compared against below.
    const dross::thread main_handle = dross::thread::main();

    auto worker = dross::thread::create().value();
    std::atomic<bool> equal_to_main{ true };

    ASSERT_TRUE(worker.perform([main_handle, &equal_to_main]() {
        equal_to_main.store(dross::thread::current() == main_handle);
    }));

    ASSERT_TRUE(worker.perform([]() {
        dross::thread::current().quit();
    }));
    ASSERT_TRUE(worker.join_for(kTimeout));

    EXPECT_FALSE(equal_to_main.load());
}

TEST(thread_test, is_current_is_true_only_on_the_thread_it_names)
{
    auto worker = dross::thread::create().value();
    std::atomic<bool> true_on_worker{ false };

    ASSERT_TRUE(worker.perform([&worker, &true_on_worker]() {
        true_on_worker.store(worker.is_current());
    }));
    ASSERT_TRUE(worker.perform([]() {
        dross::thread::current().quit();
    }));
    ASSERT_TRUE(worker.join_for(kTimeout));

    EXPECT_TRUE(true_on_worker.load());
    EXPECT_FALSE(worker.is_current());
}

TEST(thread_test, native_id_differs_between_two_live_threads_and_is_always_engaged)
{
    // The test target only sees public headers, so dross::native::thread_id()
    // is not reachable here to compare against directly.
    auto first = dross::thread::create().value();
    auto second = dross::thread::create().value();

    ASSERT_TRUE(first.native_id().has_value());
    ASSERT_TRUE(second.native_id().has_value());
    EXPECT_NE(*first.native_id(), *second.native_id());

    ASSERT_TRUE(first.perform([]() {
        dross::thread::current().quit();
    }));
    ASSERT_TRUE(second.perform([]() {
        dross::thread::current().quit();
    }));
    ASSERT_TRUE(first.join_for(kTimeout));
    ASSERT_TRUE(second.join_for(kTimeout));
}

TEST(thread_test, main_threads_native_id_is_known_once_the_main_thread_has_used_the_module)
{
#if defined(__linux__)
    // native::main_thread_id() reads this from any thread on Linux, so it is
    // known even before the main thread has touched the module itself.
    EXPECT_TRUE(dross::thread::main().native_id().has_value());
#else
    // Elsewhere it can only be read on the main thread itself; adopting it
    // is what fills the id in.
    static_cast<void>(dross::thread::current());
    EXPECT_TRUE(dross::thread::main().native_id().has_value());
#endif
}

TEST(thread_test, a_handle_to_an_ended_thread_still_reports_its_id)
{
    auto worker = dross::thread::create().value();
    ASSERT_TRUE(worker.native_id().has_value());
    const std::uint64_t id_while_running = *worker.native_id();

    ASSERT_TRUE(worker.perform([]() {
        dross::thread::current().quit();
    }));
    ASSERT_TRUE(worker.join_for(kTimeout));

    ASSERT_TRUE(worker.native_id().has_value());
    EXPECT_EQ(*worker.native_id(), id_while_running);
}

TEST(thread_test, a_loop_thread_runs_a_task_on_its_own_thread)
{
    auto worker = dross::thread::create().value();
    std::atomic<std::uint64_t> ran_on{ 0 };

    ASSERT_TRUE(worker.perform([&ran_on]() {
        ran_on.store(dross::thread::current().native_id().value());
        dross::thread::current().quit();
    }));

    ASSERT_TRUE(worker.join_for(kTimeout));
    ASSERT_TRUE(worker.native_id().has_value());
    EXPECT_EQ(ran_on.load(), *worker.native_id());
}

TEST(thread_test, a_one_shot_thread_runs_its_body_and_ends)
{
    std::atomic<bool> ran{ false };
    auto worker = dross::thread::create([&ran]() {
        ran.store(true);
    }).value();

    ASSERT_TRUE(worker.join_for(kTimeout));
    EXPECT_TRUE(ran.load());
    EXPECT_FALSE(worker.perform([]() {
    }));
}

TEST(thread_test, a_one_shot_thread_runs_a_task_performed_while_its_body_runs)
{
    dross_test::event performed;
    std::atomic<bool> body_done{ false };
    std::atomic<bool> ran_after_body{ false };
    std::atomic<std::uint64_t> ran_on{ 0 };
    auto worker = dross::thread::create([&performed, &body_done]() {
        ASSERT_TRUE(performed.wait());
        body_done.store(true);
    }).value();

    ASSERT_TRUE(worker.perform([&body_done, &ran_after_body, &ran_on]() {
        ran_after_body.store(body_done.load());
        ran_on.store(dross::thread::current().native_id().value());
    }));
    performed.set();

    ASSERT_TRUE(worker.join_for(kTimeout));
    EXPECT_TRUE(ran_after_body.load());
    ASSERT_TRUE(worker.native_id().has_value());
    EXPECT_EQ(ran_on.load(), *worker.native_id());
}

TEST(thread_test, a_one_shot_threads_body_runs_before_a_task_performed_at_once)
{
    std::atomic<bool> body_ran{ false };
    std::atomic<bool> task_saw_body{ false };
    auto worker = dross::thread::create([&body_ran]() {
        body_ran.store(true);
    }).value();

    // Accepted or refused depending on whether the thread has already ended;
    // either way the body has run first.
    const auto id = worker.perform([&body_ran, &task_saw_body]() {
        task_saw_body.store(body_ran.load());
    });
    const bool accepted = id.has_value();

    ASSERT_TRUE(worker.join_for(kTimeout));
    EXPECT_EQ(task_saw_body.load(), accepted);
}

TEST(thread_test, a_one_shot_thread_stays_until_its_timer_fires)
{
    std::atomic<bool> fired{ false };
    std::optional<dross::timer> kept;
    auto worker = dross::thread::create([&fired, &kept]() {
        kept = dross::timer::once(std::chrono::milliseconds{ 50 }, [&fired](const dross::timer&) {
            fired.store(true);
        });
    }).value();

    ASSERT_TRUE(worker.join_for(kTimeout));
    EXPECT_TRUE(fired.load());
}

TEST(thread_test, a_one_shot_thread_ends_without_a_timer_whose_handles_are_gone)
{
    std::atomic<bool> fired{ false };
    auto worker = dross::thread::create([&fired]() {
        const dross::timer dropped = dross::timer::repeating(std::chrono::milliseconds{ 0 }, [&fired](const dross::timer&) {
            fired.store(true);
        });
    }).value();

    ASSERT_TRUE(worker.join_for(kTimeout));
    EXPECT_FALSE(fired.load());
}

TEST(thread_test, a_one_shot_threads_body_runs_to_its_end_after_quit)
{
    dross_test::event quit_sent;
    std::atomic<bool> body_done{ false };
    std::atomic<bool> task_ran{ false };
    auto worker = dross::thread::create([&quit_sent, &body_done]() {
        ASSERT_TRUE(quit_sent.wait());
        body_done.store(true);
    }).value();

    ASSERT_TRUE(worker.perform([&task_ran]() {
        task_ran.store(true);
    }));
    worker.quit();
    quit_sent.set();

    ASSERT_TRUE(worker.join_for(kTimeout));
    EXPECT_TRUE(body_done.load());
    EXPECT_FALSE(task_ran.load());
}

TEST(thread_test, a_run_inside_a_one_shot_threads_body_takes_its_quit)
{
    std::atomic<bool> second_run_ran{ false };
    auto worker = dross::thread::create([&second_run_ran]() {
        auto loop = dross::runloop::current();
        std::ignore = loop.perform([loop]() mutable {
            loop.quit();
        });
        loop.run();

        std::ignore = loop.perform([&second_run_ran]() {
            second_run_ran.store(true);
        });
        std::ignore = loop.perform([loop]() mutable {
            loop.quit();
        });
        loop.run();
    }).value();

    ASSERT_TRUE(worker.join_for(kTimeout));
    EXPECT_TRUE(second_run_ran.load());
}

TEST(thread_test, starting_a_thread_with_an_empty_body_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH(std::ignore = dross::thread::create(std::function<void()>{}), "dross: thread::create: the body is empty");
}

TEST(thread_test, performing_an_empty_task_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    dross::thread self = dross::thread::current();

    EXPECT_DEATH(std::ignore = self.perform(std::function<void()>{}), "dross: thread::perform: the task is empty");
}

TEST(thread_test, a_loop_thread_the_system_will_not_start_is_reported)
{
    const std::vector<dross::thread> before = dross::thread::all();
    const dross_test::failing_thread_starts failing{ 1 };

    const auto worker = dross::thread::create();
    ASSERT_FALSE(worker);
    EXPECT_EQ(worker.error(), dross::error(std::errc::resource_unavailable_try_again));
    EXPECT_EQ(dross_test::threads_not_in(before), 0U);
}

TEST(thread_test, a_one_shot_thread_the_system_will_not_start_does_not_run_its_body)
{
    std::atomic<bool> ran{ false };
    const dross_test::failing_thread_starts failing{ 1 };

    const auto worker = dross::thread::create([&ran]() {
        ran.store(true);
    });
    ASSERT_FALSE(worker);
    EXPECT_EQ(worker.error(), dross::error(std::errc::resource_unavailable_try_again));
    EXPECT_FALSE(ran.load());
}

TEST(thread_test, a_task_polling_quit_requested_sees_quit)
{
    auto worker = dross::thread::create().value();
    std::atomic<bool> started{ false };
    std::atomic<bool> saw_quit{ false };

    ASSERT_TRUE(worker.perform([&started, &saw_quit]() {
        started.store(true);
        while (! dross::thread::current().quit_requested()) {
            std::this_thread::sleep_for(std::chrono::milliseconds{ 1 });
        }
        saw_quit.store(true);
    }));
    // A quit() that comes before the task starts stops the loop without
    // running it.
    const auto deadline = std::chrono::steady_clock::now() + kTimeout;
    while (! started.load() && (std::chrono::steady_clock::now() < deadline)) {
        std::this_thread::sleep_for(std::chrono::milliseconds{ 1 });
    }
    ASSERT_TRUE(started.load());

    EXPECT_FALSE(worker.quit_requested());
    worker.quit();

    ASSERT_TRUE(worker.join_for(kTimeout));
    EXPECT_TRUE(saw_quit.load());
}

TEST(thread_test, a_body_polling_quit_requested_sees_quit)
{
    std::atomic<bool> started{ false };
    std::atomic<bool> saw_quit{ false };
    auto worker = dross::thread::create([&started, &saw_quit]() {
        started.store(true);
        while (! dross::thread::current().quit_requested()) {
            std::this_thread::sleep_for(std::chrono::milliseconds{ 1 });
        }
        saw_quit.store(true);
    }).value();

    const auto deadline = std::chrono::steady_clock::now() + kTimeout;
    while (! started.load() && (std::chrono::steady_clock::now() < deadline)) {
        std::this_thread::sleep_for(std::chrono::milliseconds{ 1 });
    }
    ASSERT_TRUE(started.load());

    worker.quit();

    ASSERT_TRUE(worker.join_for(kTimeout));
    EXPECT_TRUE(saw_quit.load());
}

TEST(thread_test, cancel_takes_a_queued_task_off_the_thread)
{
    auto worker = dross::thread::create().value();
    std::atomic<bool> release{ false };
    std::atomic<bool> cancelled_ran{ false };
    std::atomic<bool> later_ran{ false };

    ASSERT_TRUE(worker.perform([&release]() {
        while (! release.load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds{ 1 });
        }
    }));
    const auto id = worker.perform([&cancelled_ran]() {
        cancelled_ran.store(true);
    });
    ASSERT_TRUE(id.has_value());
    ASSERT_TRUE(worker.perform([&later_ran]() {
        later_ran.store(true);
        dross::thread::current().quit();
    }));

    EXPECT_TRUE(worker.cancel(*id));
    release.store(true);

    ASSERT_TRUE(worker.join_for(kTimeout));
    EXPECT_FALSE(cancelled_ran.load());
    EXPECT_TRUE(later_ran.load());
}

TEST(thread_test, cancel_reports_false_for_a_task_dropped_as_the_thread_ended)
{
    auto worker = dross::thread::create().value();
    std::atomic<bool> release{ false };

    ASSERT_TRUE(worker.perform([&release]() {
        while (! release.load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds{ 1 });
        }
        dross::thread::current().quit();
    }));
    const auto id = worker.perform([]() {
    });
    ASSERT_TRUE(id.has_value());

    release.store(true);
    ASSERT_TRUE(worker.join_for(kTimeout));

    EXPECT_FALSE(worker.cancel(*id));
}

TEST(thread_test, finished_and_running_reflect_the_threads_lifetime)
{
    auto worker = dross::thread::create().value();

    EXPECT_TRUE(worker.running());
    EXPECT_FALSE(worker.finished());

    ASSERT_TRUE(worker.perform([]() {
        dross::thread::current().quit();
    }));
    ASSERT_TRUE(worker.join_for(kTimeout));

    EXPECT_FALSE(worker.running());
    EXPECT_TRUE(worker.finished());
}

TEST(thread_test, join_for_zero_does_not_wait_and_reports_the_current_state)
{
    const auto source = std::make_shared<dross_test::observed_time_source>();
    auto worker = dross::thread_access::start(source).value();

    EXPECT_FALSE(worker.join_for(std::chrono::milliseconds{ 0 }));
    EXPECT_EQ(source->waits(), 0U);

    // A join_for() that does wait is seen as one, so the zero above means no
    // wait began rather than that none could be seen.
    std::thread quitter{ [worker, source]() mutable {
        static_cast<void>(source->await_waits(1));
        worker.quit();
    } };
    const bool joined = worker.join_for(kTimeout);
    quitter.join();
    ASSERT_TRUE(joined);
    EXPECT_GE(source->waits(), 1U);

    const std::size_t waits_before = source->waits();
    EXPECT_TRUE(worker.join_for(std::chrono::milliseconds{ 0 }));
    EXPECT_EQ(source->waits(), waits_before);
}

TEST(thread_test, all_includes_the_main_thread)
{
    // Registration happens when a thread is first named; ask for the main
    // thread before snapshotting the registry, not after.
    const dross::thread main_handle = dross::thread::main();
    const std::vector<dross::thread> threads = dross::thread::all();

    EXPECT_NE(std::find(threads.begin(), threads.end(), main_handle), threads.end());
}

TEST(thread_test, all_gains_and_loses_a_started_thread)
{
    auto worker = dross::thread::create().value();

    {
        const std::vector<dross::thread> threads = dross::thread::all();
        EXPECT_NE(std::find(threads.begin(), threads.end(), worker), threads.end());
    }

    ASSERT_TRUE(worker.perform([]() {
        dross::thread::current().quit();
    }));
    ASSERT_TRUE(worker.join_for(kTimeout));

    const std::vector<dross::thread> threads = dross::thread::all();
    EXPECT_EQ(std::find(threads.begin(), threads.end(), worker), threads.end());
}

TEST(thread_test, a_handle_outliving_the_thread_is_still_usable)
{
    auto worker = dross::thread::create().value();

    ASSERT_TRUE(worker.perform([]() {
        dross::thread::current().quit();
    }));
    ASSERT_TRUE(worker.join_for(kTimeout));

    EXPECT_TRUE(worker.finished());
    EXPECT_FALSE(worker.perform([]() {
    }));
}

TEST(thread_test, many_threads_drive_the_registry_and_the_loop_concurrently)
{
    constexpr int kWorkers = 8;
    constexpr int kTasksPerWorker = 25;

    std::vector<dross::thread> workers;
    workers.reserve(kWorkers);
    for (int n = 0; n < kWorkers; ++n) {
        workers.push_back(dross::thread::create().value());
    }
    std::atomic<int> ran{ 0 };

    std::vector<std::thread> posters;
    posters.reserve(kWorkers);
    for (auto& worker : workers) {
        posters.emplace_back([&worker, &ran]() {
            for (int n = 0; n < kTasksPerWorker; ++n) {
                std::ignore = worker.perform([&ran]() {
                    ran.fetch_add(1);
                });
            }
            // Exercised concurrently with the perform() calls above, on a
            // thread of its own: adopts this poster and reads the registry
            // while other posters and worker loops are doing the same.
            static_cast<void>(dross::thread::all());
            static_cast<void>(dross::thread::current());
        });
    }
    for (auto& poster : posters) {
        poster.join();
    }

    for (auto& worker : workers) {
        ASSERT_TRUE(worker.perform([]() {
            dross::thread::current().quit();
        }));
    }
    for (auto& worker : workers) {
        ASSERT_TRUE(worker.join_for(kTimeout));
    }

    EXPECT_EQ(ran.load(), kWorkers * kTasksPerWorker);
}

TEST(thread_test, join_blocks_until_another_thread_ends)
{
    const auto source = std::make_shared<dross_test::observed_time_source>();
    auto worker = dross::thread_access::start(source).value();
    std::atomic<bool> join_returned{ false };

    // The watcher's own join_for() below is what keeps this bounded even if
    // worker.join() itself never returns: a bare join() has no timeout by
    // design, so it is only ever called from a thread we can separately
    // bound our wait on.
    auto watcher = dross::thread::create([worker, &join_returned]() mutable {
        worker.join();
        join_returned.store(true);
    }).value();

    // Read once the watcher is inside join() and waiting, not after a guess
    // at how long it takes to get there.
    EXPECT_TRUE(source->await_untimed_waits(1));
    EXPECT_FALSE(join_returned.load());

    ASSERT_TRUE(worker.perform([]() {
        dross::thread::current().quit();
    }));

    ASSERT_TRUE(watcher.join_for(kTimeout));
    EXPECT_TRUE(join_returned.load());
}

TEST(thread_test, join_waits_for_the_os_thread_to_end)
{
    os_thread_end_probe probe;
    ASSERT_TRUE(probe.created());
    auto worker = dross::thread::create([&probe]() {
        probe.arm();
    }).value();

    worker.join();
    EXPECT_TRUE(probe.destroyed());
}

TEST(thread_test, join_for_waits_for_the_os_thread_to_end)
{
    os_thread_end_probe probe;
    ASSERT_TRUE(probe.created());
    auto worker = dross::thread::create([&probe]() {
        probe.arm();
    }).value();

    ASSERT_TRUE(worker.join_for(kTimeout));
    EXPECT_TRUE(probe.destroyed());
}

TEST(thread_test, two_handles_joining_at_once_both_wait_for_the_os_thread_to_end)
{
    os_thread_end_probe probe;
    ASSERT_TRUE(probe.created());
    dross_test::event go;
    auto worker = dross::thread::create([&probe, &go]() {
        probe.arm();
        ASSERT_TRUE(go.wait());
    }).value();

    std::atomic<bool> first_saw{ false };
    std::atomic<bool> second_saw{ false };
    std::thread first{ [worker, &probe, &first_saw]() mutable {
        worker.join();
        first_saw.store(probe.destroyed());
    } };
    std::thread second{ [worker, &probe, &second_saw]() mutable {
        worker.join();
        second_saw.store(probe.destroyed());
    } };
    go.set();
    first.join();
    second.join();

    EXPECT_TRUE(first_saw.load());
    EXPECT_TRUE(second_saw.load());
}

TEST(thread_test, join_on_the_calling_threads_own_handle_returns_at_once)
{
    auto worker = dross::thread::create().value();
    std::atomic<bool> returned_before_quit{ false };

    ASSERT_TRUE(worker.perform([&returned_before_quit]() {
        dross::thread::current().join();
        returned_before_quit.store(true);
        dross::thread::current().quit();
    }));

    ASSERT_TRUE(worker.join_for(kTimeout));
    EXPECT_TRUE(returned_before_quit.load());
}

TEST(thread_test, is_current_and_join_work_on_a_record_reached_via_all_without_adoption)
{
    // A worker asks about the main thread first, so the main thread's own
    // record gets registered without the main thread itself ever going
    // through current_thread_storage(). This is exactly how defect 1 arose:
    // a thread reaching its own record through thread::all() without ever
    // having been adopted.
    auto finder = dross::thread::create([]() {
        static_cast<void>(dross::thread::main());
    }).value();
    ASSERT_TRUE(finder.join_for(kTimeout));

    std::vector<dross::thread> threads = dross::thread::all();
    const auto it = std::find_if(threads.begin(), threads.end(), [](const dross::thread& candidate) {
        return candidate.is_current();
    });

    // Gated behind this assertion rather than calling join() unconditionally
    // below: before the fix, is_current() returned false here, and
    // join() would then have waited forever instead of returning at once.
    ASSERT_NE(it, threads.end());

    it->join();
}

TEST(thread_test, quit_can_be_called_from_a_different_thread)
{
    auto worker = dross::thread::create().value();

    worker.quit();

    ASSERT_TRUE(worker.join_for(kTimeout));
}

TEST(thread_test, copy_assignment_names_the_same_thread)
{
    auto first = dross::thread::create().value();
    auto second = dross::thread::create().value();
    ASSERT_FALSE(first == second);

    second = first;
    EXPECT_TRUE(second == first);

    ASSERT_TRUE(first.perform([]() {
        dross::thread::current().quit();
    }));
    ASSERT_TRUE(first.join_for(kTimeout));
}

TEST(thread_test, an_adopted_thread_that_touched_the_loop_first_reports_perform_false_once_finished)
{
    std::optional<dross::thread> adopted;

    auto worker = dross::thread::create([&adopted]() {
        // Touches the run loop module before this one, so the run loop's
        // own thread-local holder is constructed first and destroyed last
        // on this thread. This is exactly how defect 2 arose.
        static_cast<void>(dross::runloop::current());
        adopted = dross::thread::current();
    }).value();

    ASSERT_TRUE(worker.join_for(kTimeout));
    ASSERT_TRUE(adopted.has_value());

    EXPECT_TRUE(adopted->finished());
    EXPECT_FALSE(adopted->perform([]() {
    }));
}

TEST(thread_test, current_is_defined_from_a_thread_local_destructor_that_outlives_the_holder)
{
    std::optional<bool> performed;
    std::optional<bool> was_finished;

    // A plain std::thread, not dross::thread: starting one of those installs
    // this module's own thread-local holder before the body ever runs,
    // which would construct it before kProbe below rather than after.
    std::thread worker{ [&performed, &was_finished]() {
        // Constructed before this thread ever calls thread::current(), so it
        // is destroyed after that thread's own holder: the same ordering
        // that makes a user's own thread-local destructor run after this
        // library's when the user's was constructed first.
        thread_local const call_on_destroy kProbe{ [&performed, &was_finished]() {
            dross::thread self = dross::thread::current();
            const auto id = self.perform([]() {
            });
            performed = id.has_value();
            was_finished = self.finished();
        } };
        static_cast<void>(kProbe);

        static_cast<void>(dross::thread::current());
    } };
    worker.join();

    ASSERT_TRUE(performed.has_value());
    ASSERT_TRUE(was_finished.has_value());
    EXPECT_FALSE(*performed);
    EXPECT_TRUE(*was_finished);
}

TEST(thread_test, a_worker_asking_for_the_main_thread_first_still_reaches_the_real_main_loop)
{
    // The main thread has not used the module yet in this process; a worker
    // is the first to ask for thread::main(). native::main_thread_id() and
    // runloop::main() are both defined to answer correctly regardless of
    // which thread asks, so the task below must still land on the real main
    // thread's loop, not on whichever thread happens to build the record.
    std::atomic<bool> queued{ false };
    auto finder = dross::thread::create([&queued]() {
        dross::thread main_handle = dross::thread::main();
        const auto id = main_handle.perform([]() {
            dross::runloop::main().quit();
        });
        queued.store(id.has_value());
    }).value();
    ASSERT_TRUE(finder.join_for(kTimeout));
    ASSERT_TRUE(queued.load());

    // Run on the real main thread. If the task above had landed on the
    // wrong loop, nothing would ever call quit() here, and this would run
    // out its whole timeout instead of returning early with one task run.
    EXPECT_EQ(dross::runloop::main().run_for(kTimeout), 1U);
}

TEST(thread_test, join_for_with_a_huge_timeout_does_not_overflow)
{
    const auto source = std::make_shared<dross_test::observed_time_source>();
    auto worker = dross::thread_access::start(source).value();

    // Quits only once join_for() below is waiting, so the worker is still
    // running when it is called: an overflowed deadline would make it return
    // false at once, without ever waiting.
    std::atomic<bool> saw_wait{ false };
    std::thread delayed_quit{ [worker, source, &saw_wait]() mutable {
        saw_wait.store(source->await_waits(1));
        worker.quit();
    } };

    EXPECT_TRUE(worker.join_for(std::chrono::milliseconds::max()));

    delayed_quit.join();
    EXPECT_TRUE(saw_wait.load());
}

// Long enough that work a suspended thread wrongly runs shows up within it.
constexpr std::chrono::milliseconds kSettle{ 50 };

TEST(thread_test, suspensions_of_a_thread_are_counted)
{
    auto worker = dross::thread::create().value();

    worker.suspend();
    worker.suspend();
    EXPECT_TRUE(worker.is_suspended());
    EXPECT_TRUE(worker.resume());
    EXPECT_TRUE(worker.is_suspended());
    EXPECT_TRUE(worker.resume());
    EXPECT_FALSE(worker.is_suspended());
    EXPECT_FALSE(worker.resume());

    worker.quit();
    EXPECT_TRUE(worker.join_for(kTimeout));
}

TEST(thread_test, a_suspended_thread_runs_a_task_only_after_resume)
{
    auto worker = dross::thread::create().value();
    dross_test::event ran;

    worker.suspend();
    ASSERT_TRUE(worker.perform([&ran]() {
        ran.set();
    }));

    EXPECT_FALSE(ran.wait(kSettle));
    EXPECT_TRUE(worker.resume());
    EXPECT_TRUE(ran.wait());

    worker.quit();
    EXPECT_TRUE(worker.join_for(kTimeout));
}

TEST(thread_test, a_body_stops_where_it_calls_wait_while_suspended)
{
    dross_test::event go;
    dross_test::event passed;
    auto worker = dross::thread::create([&go, &passed]() {
        go.wait();
        dross::thread::current().wait_while_suspended();
        passed.set();
    }).value();

    worker.suspend();
    go.set();
    EXPECT_FALSE(passed.wait(kSettle));

    EXPECT_TRUE(worker.resume());
    EXPECT_TRUE(passed.wait());
    EXPECT_TRUE(worker.join_for(kTimeout));
}

TEST(thread_test, quit_wakes_a_body_waiting_while_suspended)
{
    dross_test::event go;
    std::atomic<bool> saw_quit{ false };
    auto worker = dross::thread::create([&go, &saw_quit]() {
        go.wait();
        dross::thread::current().wait_while_suspended();
        saw_quit.store(dross::thread::current().quit_requested());
    }).value();

    worker.suspend();
    go.set();
    worker.quit();

    EXPECT_TRUE(worker.join_for(kTimeout));
    EXPECT_TRUE(saw_quit.load());
}

TEST(thread_test, wait_while_suspended_on_a_thread_that_has_ended_returns_at_once)
{
    auto worker = dross::thread::create([]() {
    }).value();
    ASSERT_TRUE(worker.join_for(kTimeout));
    worker.suspend();
    auto returned = std::make_shared<dross_test::event>();

    std::thread caller{ [worker, returned]() mutable {
        worker.wait_while_suspended();
        returned->set();
    } };

    EXPECT_TRUE(returned->wait());
    EXPECT_TRUE(worker.resume());
    caller.join();
}

TEST(thread_test, a_suspended_one_shot_thread_ends_once_nothing_is_left)
{
    dross_test::event go;
    auto worker = dross::thread::create([&go]() {
        go.wait();
    }).value();

    worker.suspend();
    go.set();

    EXPECT_TRUE(worker.join_for(kTimeout));
}

TEST(thread_test, a_suspended_one_shot_thread_waits_for_resume_to_run_what_is_queued)
{
    dross_test::event go;
    std::atomic<bool> ran{ false };
    auto worker = dross::thread::create([&go]() {
        go.wait();
    }).value();

    worker.suspend();
    ASSERT_TRUE(worker.perform([&ran]() {
        ran.store(true);
    }));
    go.set();

    EXPECT_FALSE(worker.join_for(kSettle));
    EXPECT_FALSE(ran.load());

    EXPECT_TRUE(worker.resume());
    EXPECT_TRUE(worker.join_for(kTimeout));
    EXPECT_TRUE(ran.load());
}

TEST(thread_test, quit_ends_a_suspended_thread_and_drops_its_tasks)
{
    auto worker = dross::thread::create().value();
    std::atomic<bool> ran{ false };

    worker.suspend();
    ASSERT_TRUE(worker.perform([&ran]() {
        ran.store(true);
    }));
    worker.quit();

    EXPECT_TRUE(worker.join_for(kTimeout));
    EXPECT_FALSE(ran.load());
}
