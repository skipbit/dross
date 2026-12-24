#include "dross/thread/runloop.h"
#include "dross/thread/timer.h"
#include "dross/type/error.h"
#include "manual_time_source.h"
#include "observed_time_source.h"
#include "platform/poller.h"
#include "socket_pair.h"
#include "thread/io_watch.h"
#include "thread/runloop_access.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <tuple>
#include <unistd.h>
#include <utility>

// How a run loop watches file descriptors and sleeps while it does.

namespace {

using namespace std::chrono_literals;

using dross_test::manual_loop;
using dross_test::observed_time_source;
using dross_test::socket_pair;
using interest = dross::poller::interest;

// Calls a function with what is ready, and takes itself off its loop when
// the test leaves the scope.
class watch final {
public:
    using function = std::function<void(const dross::poller::event&)>;

    watch(const dross::runloop& loop, const int fd, const interest wanted, function called)
        : _loop{ loop }
        , _fd{ fd }
        , _target{ std::make_shared<target>(std::move(called)) }
    {
        const auto installed = dross::runloop_access::install_io_watch(_loop, _target, _fd, wanted);
        EXPECT_TRUE(installed.has_value());
    }

    ~watch()
    {
        remove();
    }

    watch(const watch& other) = delete;
    watch(watch&& other) = delete;
    watch& operator=(const watch& other) = delete;
    watch& operator=(watch&& other) = delete;

    void remove() const
    {
        dross::runloop_access::remove_io_watch(_loop, _target.get(), _fd);
    }

    [[nodiscard]] bool change(const interest wanted) const
    {
        return dross::runloop_access::change_io_watch(_loop, _target.get(), _fd, wanted).has_value();
    }

    [[nodiscard]] bool dropped() const
    {
        return _target->dropped.load();
    }

private:
    struct target final : dross::io_watch {
        explicit target(function called)
            : on_ready{ std::move(called) }
        {
        }

        void ready(const dross::poller::event& what) override
        {
            on_ready(what);
        }

        void mark_invalid() override
        {
            dropped.store(true);
        }

        function on_ready;
        std::atomic<bool> dropped{ false };
    };

    dross::runloop _loop;
    int _fd;
    std::shared_ptr<target> _target;
};

void send_byte(const int fd)
{
    const char byte = 'x';
    EXPECT_EQ(::write(fd, &byte, 1), 1);
}

void take_byte(const int fd)
{
    char byte = 0;
    EXPECT_EQ(::read(fd, &byte, 1), 1);
}

void ignore_event(const dross::poller::event& /*what*/)
{
}

// A watch for an install that is to be refused.
struct unused_watch final : dross::io_watch {
    void ready(const dross::poller::event& /*what*/) override
    {
    }

    void mark_invalid() override
    {
    }
};

// A loop on the real clock that reports each wait it begins.
struct observed_loop final {
    std::shared_ptr<observed_time_source> source = std::make_shared<observed_time_source>();
    dross::runloop loop = dross::runloop_access::standalone(source);
};

// Runs a function on another thread once the loop sleeps on its poller.
class once_asleep final {
public:
    once_asleep(const observed_loop& asleep, std::function<void()> act)
        : _thread{ [this, source = asleep.source, act = std::move(act)]() {
            _saw.store(source->await_poller_waits(1));
            act();
        } }
    {
    }

    ~once_asleep()
    {
        _thread.join();
        EXPECT_TRUE(_saw.load());
    }

    once_asleep(const once_asleep& other) = delete;
    once_asleep(once_asleep&& other) = delete;
    once_asleep& operator=(const once_asleep& other) = delete;
    once_asleep& operator=(once_asleep&& other) = delete;

private:
    std::atomic<bool> _saw{ false };
    std::thread _thread;
};

}  // namespace

TEST(runloop_io_test, a_descriptor_that_becomes_ready_ends_the_sleep)
{
    observed_loop on;
    const socket_pair pair;
    int calls = 0;
    const watch reading{ on.loop, pair.one(), interest::read, [&](const dross::poller::event& what) {
        EXPECT_EQ(what.fd, pair.one());
        EXPECT_TRUE(what.readable);
        EXPECT_FALSE(what.writable);
        take_byte(pair.one());
        ++calls;
    } };

    const once_asleep then{ on, [&pair]() {
        send_byte(pair.other());
    } };
    EXPECT_TRUE(on.loop.run_one());
    EXPECT_EQ(calls, 1);
}

TEST(runloop_io_test, a_watch_is_called_again_until_the_descriptor_is_read)
{
    manual_loop on;
    const socket_pair pair;
    int calls = 0;
    const watch reading{ on.loop, pair.one(), interest::read, [&](const dross::poller::event& /*what*/) {
        if (++calls == 3) {
            take_byte(pair.one());
        }
    } };

    send_byte(pair.other());
    EXPECT_EQ(on.loop.run_for(100ms), 3U);
    EXPECT_EQ(calls, 3);
}

TEST(runloop_io_test, a_pass_takes_due_timers_then_ready_descriptors_then_one_task)
{
    manual_loop on;
    const socket_pair pair;
    std::string order;
    const watch writing{ on.loop, pair.one(), interest::write, [&order](const dross::poller::event& /*what*/) {
        order += 'd';
    } };
    const auto always_due = dross::timer::repeating(0ms, [&order](const dross::timer& /*self*/) {
        order += 't';
    }, on.loop);
    for (int i = 0; i < 2; ++i) {
        std::ignore = on.loop.perform([&order]() {
            order += 'q';
        });
    }
    std::ignore = on.loop.perform([loop = on.loop]() mutable {
        loop.quit();
    });

    on.loop.run();
    EXPECT_EQ(order, "tdqtdqtd");
}

TEST(runloop_io_test, ready_descriptors_take_turns_across_run_one)
{
    manual_loop on;
    const socket_pair first;
    const socket_pair second;
    std::string order;
    const watch one{ on.loop, first.one(), interest::write, [&order](const dross::poller::event& /*what*/) {
        order += 'a';
    } };
    const watch two{ on.loop, second.one(), interest::write, [&order](const dross::poller::event& /*what*/) {
        order += 'b';
    } };

    for (int i = 0; i < 4; ++i) {
        EXPECT_TRUE(on.loop.run_one());
    }
    EXPECT_TRUE((order == "abab") || (order == "baba")) << order;
}

TEST(runloop_io_test, run_pending_gives_each_ready_descriptor_one_turn)
{
    manual_loop on;
    const socket_pair first;
    const socket_pair second;
    int calls = 0;
    const auto count = [&calls](const dross::poller::event& /*what*/) {
        ++calls;
    };
    const watch one{ on.loop, first.one(), interest::write, count };
    const watch two{ on.loop, second.one(), interest::write, count };

    EXPECT_EQ(on.loop.run_pending(), 2U);
    EXPECT_EQ(calls, 2);
}

TEST(runloop_io_test, a_loop_asleep_without_a_poller_notices_the_first_watch)
{
    observed_loop on;
    const socket_pair pair;
    send_byte(pair.other());

    std::optional<watch> reading;
    std::atomic<bool> saw_wait{ false };
    std::thread installer{ [&]() {
        saw_wait.store(on.source->await_untimed_waits(1));
        EXPECT_EQ(on.source->poller_waits(), 0U);
        reading.emplace(on.loop, pair.one(), interest::read, [&](const dross::poller::event& /*what*/) {
            take_byte(pair.one());
        });
    } };

    EXPECT_TRUE(on.loop.run_one());
    installer.join();
    EXPECT_TRUE(saw_wait.load());
}

TEST(runloop_io_test, a_task_wakes_a_loop_asleep_on_the_poller)
{
    observed_loop on;
    const socket_pair pair;
    const watch reading{ on.loop, pair.one(), interest::read, ignore_event };
    bool ran = false;

    const once_asleep then{ on, [&]() {
        std::ignore = on.loop.perform([&ran]() {
            ran = true;
        });
    } };
    EXPECT_TRUE(on.loop.run_one());
    EXPECT_TRUE(ran);
}

TEST(runloop_io_test, quit_wakes_a_loop_asleep_on_the_poller)
{
    observed_loop on;
    const socket_pair pair;
    const watch reading{ on.loop, pair.one(), interest::read, ignore_event };

    const once_asleep then{ on, [&]() {
        on.loop.quit();
    } };
    EXPECT_EQ(on.loop.run(), 0U);
}

TEST(runloop_io_test, a_timer_installed_while_asleep_on_the_poller_fires)
{
    observed_loop on;
    const socket_pair pair;
    const watch reading{ on.loop, pair.one(), interest::read, ignore_event };

    std::optional<dross::timer> soon;
    const once_asleep then{ on, [&]() {
        soon = dross::timer::once(1ms, [](const dross::timer& /*self*/) {
        }, on.loop);
    } };
    EXPECT_TRUE(on.loop.run_one());
}

TEST(runloop_io_test, waiting_on_the_poller_for_a_timer_does_not_spin)
{
    observed_loop on;
    const socket_pair pair;
    const watch reading{ on.loop, pair.one(), interest::read, ignore_event };
    const auto started = std::chrono::steady_clock::now();
    const auto soon = dross::timer::once(30ms, [](const dross::timer& /*self*/) {
    }, on.loop);

    EXPECT_TRUE(on.loop.run_one());
    EXPECT_GE(std::chrono::steady_clock::now() - started, 30ms);
    EXPECT_LE(on.source->poller_waits(), 3U);
}

TEST(runloop_io_test, the_loop_keeps_working_after_its_last_watch_goes)
{
    observed_loop on;
    const socket_pair pair;
    {
        const watch reading{ on.loop, pair.one(), interest::read, ignore_event };
    }
    send_byte(pair.other());

    const once_asleep then{ on, [&]() {
        std::ignore = on.loop.perform([]() {
        });
    } };
    EXPECT_TRUE(on.loop.run_one());
}

TEST(runloop_io_test, a_suspended_loop_calls_no_watch_and_sleeps)
{
    observed_loop on;
    const socket_pair pair;
    int calls = 0;
    const watch writing{ on.loop, pair.one(), interest::write, [&calls](const dross::poller::event& /*what*/) {
        ++calls;
    } };

    on.loop.suspend();
    EXPECT_EQ(on.loop.run_for(30ms), 0U);
    EXPECT_EQ(on.loop.run_pending(), 0U);
    EXPECT_EQ(calls, 0);
    EXPECT_LE(on.source->waits(), 3U);

    EXPECT_TRUE(on.loop.resume());
    EXPECT_EQ(on.loop.run_pending(), 1U);
    EXPECT_EQ(calls, 1);
}

TEST(runloop_io_test, a_run_inside_a_turn_sleeps_and_does_not_call_that_watch)
{
    observed_loop on;
    const socket_pair pair;
    int calls = 0;
    const watch reading{ on.loop, pair.one(), interest::read, [&](const dross::poller::event& /*what*/) {
        ++calls;
        if (calls == 1) {
            // The byte is still there, so the descriptor stays ready.
            EXPECT_EQ(on.loop.run_for(30ms), 0U);
            EXPECT_EQ(calls, 1);
            EXPECT_LE(on.source->waits(), 3U);
        }
    } };

    send_byte(pair.other());
    EXPECT_TRUE(on.loop.run_one());
    // Watched again once its turn is over.
    EXPECT_TRUE(on.loop.run_one());
    EXPECT_EQ(calls, 2);
}

TEST(runloop_io_test, a_watch_called_by_a_run_inside_a_turn_is_not_called_again_for_the_same_find)
{
    manual_loop on;
    const socket_pair first;
    const socket_pair second;
    int calls = 0;
    bool nested = false;
    const auto run_the_other = [&](const dross::poller::event& what) {
        ++calls;
        take_byte(what.fd);
        if (! nested) {
            nested = true;
            EXPECT_EQ(on.loop.run_pending(), 1U);
        }
    };
    const watch one{ on.loop, first.one(), interest::read, run_the_other };
    const watch two{ on.loop, second.one(), interest::read, run_the_other };

    send_byte(first.other());
    send_byte(second.other());
    EXPECT_EQ(on.loop.run_pending(), 1U);
    EXPECT_EQ(calls, 2);
}

TEST(runloop_io_test, a_watch_whose_descriptor_is_closed_during_a_run_inside_its_turn_is_dropped)
{
    manual_loop on;
    const socket_pair pair;
    const int fd = ::dup(pair.one());
    ASSERT_GE(fd, 0);
    const watch writing{ on.loop, fd, interest::write, [&](const dross::poller::event& /*what*/) {
        on.loop.run_for(1ms);
        ::close(fd);
    } };

    EXPECT_TRUE(on.loop.run_one());
    EXPECT_TRUE(writing.dropped());
    EXPECT_EQ(on.loop.run_pending(), 0U);
}

TEST(runloop_io_test, what_was_ready_does_not_reach_a_later_watch_on_the_same_number)
{
    manual_loop on;
    const socket_pair first;
    const socket_pair second;
    const socket_pair quiet;
    int stale = 0;

    std::optional<watch> one;
    std::optional<watch> two;
    std::optional<watch> later;
    // Whichever comes first puts a quiet socket in the place of the other.
    const auto replace = [&](std::optional<watch>& other, const int fd) {
        other->remove();
        EXPECT_EQ(::dup2(quiet.one(), fd), fd);
        later.emplace(on.loop, fd, interest::read, [&stale](const dross::poller::event& /*what*/) {
            ++stale;
        });
    };
    one.emplace(on.loop, first.one(), interest::read, [&](const dross::poller::event& /*what*/) {
        replace(two, second.one());
    });
    two.emplace(on.loop, second.one(), interest::read, [&](const dross::poller::event& /*what*/) {
        replace(one, first.one());
    });

    send_byte(first.other());
    send_byte(second.other());
    EXPECT_EQ(on.loop.run_pending(), 1U);
    EXPECT_EQ(stale, 0);
}

TEST(runloop_io_test, change_replaces_what_a_watch_waits_for)
{
    manual_loop on;
    const socket_pair pair;
    int calls = 0;
    const watch changing{ on.loop, pair.one(), interest::write, [&calls](const dross::poller::event& what) {
        EXPECT_TRUE(what.readable);
        ++calls;
    } };

    EXPECT_TRUE(changing.change(interest::read));
    EXPECT_EQ(on.loop.run_pending(), 0U);
    send_byte(pair.other());
    EXPECT_EQ(on.loop.run_pending(), 1U);
    EXPECT_EQ(calls, 1);

    changing.remove();
    EXPECT_FALSE(changing.change(interest::write));
}

TEST(runloop_io_test, a_change_before_its_turn_keeps_a_watch_from_being_called_for_the_old_interest)
{
    manual_loop on;
    const socket_pair first;
    const socket_pair second;
    int calls = 0;
    std::optional<watch> one;
    std::optional<watch> two;
    // Whichever comes first has the other wait for reading, which it is not
    // ready for.
    one.emplace(on.loop, first.one(), interest::write, [&](const dross::poller::event& /*what*/) {
        ++calls;
        EXPECT_TRUE(two->change(interest::read));
    });
    two.emplace(on.loop, second.one(), interest::write, [&](const dross::poller::event& /*what*/) {
        ++calls;
        EXPECT_TRUE(one->change(interest::read));
    });

    EXPECT_EQ(on.loop.run_pending(), 1U);
    EXPECT_EQ(calls, 1);
}

TEST(runloop_io_test, a_change_during_a_run_inside_the_turn_is_kept)
{
    manual_loop on;
    const socket_pair pair;
    std::optional<watch> changing;
    changing.emplace(on.loop, pair.one(), interest::write, [&](const dross::poller::event& /*what*/) {
        on.loop.run_for(1ms);
        EXPECT_TRUE(changing->change(interest::read));
    });

    EXPECT_TRUE(on.loop.run_one());
    EXPECT_EQ(on.loop.run_pending(), 0U);
    send_byte(pair.other());
    EXPECT_EQ(on.loop.run_pending(), 1U);
}

TEST(runloop_io_test, watching_a_descriptor_twice_on_one_loop_fails)
{
    manual_loop on;
    const socket_pair pair;
    int calls = 0;
    const watch writing{ on.loop, pair.one(), interest::write, [&calls](const dross::poller::event& /*what*/) {
        ++calls;
    } };

    const auto again = dross::runloop_access::install_io_watch(on.loop, std::make_shared<unused_watch>(), pair.one(), interest::read);
    ASSERT_FALSE(again.has_value());
    EXPECT_EQ(again.error(), dross::error(std::errc::file_exists));

    // The first is as it was.
    EXPECT_EQ(on.loop.run_pending(), 1U);
    EXPECT_EQ(calls, 1);
}

TEST(runloop_io_test, a_refused_first_watch_leaves_the_loop_without_a_poller)
{
    observed_loop on;
    const auto refused = dross::runloop_access::install_io_watch(on.loop, std::make_shared<unused_watch>(), -1, interest::read);
    ASSERT_FALSE(refused.has_value());

    EXPECT_EQ(on.loop.run_for(30ms), 0U);
    EXPECT_GE(on.source->waits(), 1U);
    EXPECT_EQ(on.source->poller_waits(), 0U);
}

TEST(runloop_io_test, a_watch_that_removes_itself_in_its_turn_is_not_called_again)
{
    observed_loop on;
    const socket_pair pair;
    int calls = 0;
    std::optional<watch> reading;
    reading.emplace(on.loop, pair.one(), interest::read, [&](const dross::poller::event& /*what*/) {
        ++calls;
        reading->remove();
    });

    send_byte(pair.other());
    EXPECT_TRUE(on.loop.run_one());
    // The byte is still there, and the loop sleeps all the same.
    EXPECT_EQ(on.loop.run_for(30ms), 0U);
    EXPECT_EQ(calls, 1);
    EXPECT_LE(on.source->waits(), 3U);
}

TEST(runloop_io_test, a_watch_installed_in_place_of_the_one_having_its_turn_takes_the_next)
{
    observed_loop on;
    const socket_pair pair;
    int first_calls = 0;
    int second_calls = 0;
    std::optional<watch> first;
    std::optional<watch> second;
    first.emplace(on.loop, pair.one(), interest::read, [&](const dross::poller::event& /*what*/) {
        ++first_calls;
        first->remove();
        second.emplace(on.loop, pair.one(), interest::read, [&](const dross::poller::event& /*what*/) {
            ++second_calls;
            // The byte is still there, so the descriptor stays ready.
            EXPECT_EQ(on.loop.run_for(30ms), 0U);
            EXPECT_LE(on.source->waits(), 3U);
        });
    });

    send_byte(pair.other());
    EXPECT_TRUE(on.loop.run_one());
    EXPECT_TRUE(on.loop.run_one());
    EXPECT_EQ(first_calls, 1);
    EXPECT_EQ(second_calls, 1);
}

TEST(runloop_io_test, a_loop_that_ends_when_idle_lasts_until_its_watch_goes)
{
    observed_loop on;
    const socket_pair pair;
    const watch reading{ on.loop, pair.one(), interest::read, ignore_event };

    const once_asleep then{ on, [&reading]() {
        reading.remove();
    } };
    EXPECT_EQ(dross::runloop_access::run_to_end_when_idle(on.loop), 0U);
    EXPECT_TRUE(dross::runloop_access::finished(on.loop));
}

TEST(runloop_io_test, a_loop_that_ends_drops_its_watches_and_takes_no_more)
{
    const socket_pair pair;
    std::optional<watch> reading;
    std::optional<dross::runloop> ended;
    std::thread owner{ [&]() {
        ended = dross::runloop::current();
        reading.emplace(*ended, pair.one(), interest::read, ignore_event);
        EXPECT_FALSE(reading->dropped());
    } };
    owner.join();

    EXPECT_TRUE(reading->dropped());
    const auto late = dross::runloop_access::install_io_watch(*ended, nullptr, pair.one(), interest::read);
    ASSERT_FALSE(late.has_value());
    EXPECT_EQ(late.error(), dross::error(std::errc::invalid_argument));
}
