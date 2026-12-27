#include "dross/platform/file_descriptor.h"
#include "dross/thread/io_source.h"
#include "dross/thread/runloop.h"
#include "dross/thread/thread.h"
#include "dross/type/error.h"
#include "manual_time_source.h"
#include "socket_pair.h"
#include "test_support.h"
#include "thread/runloop_access.h"
#include "thread/time_source.h"

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <fcntl.h>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <tuple>
#include <type_traits>
#include <unistd.h>
#include <utility>

namespace {

using dross::file_descriptor;
using dross::io_source;
using dross_test::call_on_destroy;
using dross_test::manual_loop;
using dross_test::send_byte;
using dross_test::socket_pair;
using dross_test::take_byte;
using interest = io_source::interest;
using readiness = io_source::readiness;

template <typename F>
concept watch_callback_type = requires(F callback) { io_source::watch(0, interest::read, callback); };

template <typename F>
concept watch_callback_on_a_loop_type = requires(F callback, const dross::runloop& loop) { io_source::watch(0, interest::read, callback, loop); };

template <typename F>
concept owning_watch_callback_type = requires(F callback) { io_source::watch(file_descriptor{}, interest::read, callback); };

template <typename F>
concept owning_watch_callback_on_a_loop_type = requires(F callback, const dross::runloop& loop) { io_source::watch(file_descriptor{}, interest::read, callback, loop); };

static_assert(watch_callback_type<void (*)(io_source, readiness)>);
static_assert(! watch_callback_type<std::nullptr_t>);
static_assert(watch_callback_on_a_loop_type<void (*)(io_source, readiness)>);
static_assert(! watch_callback_on_a_loop_type<std::nullptr_t>);
static_assert(owning_watch_callback_type<void (*)(io_source, readiness)>);
static_assert(! owning_watch_callback_type<std::nullptr_t>);
static_assert(owning_watch_callback_on_a_loop_type<void (*)(io_source, readiness)>);
static_assert(! owning_watch_callback_on_a_loop_type<std::nullptr_t>);
static_assert(! std::is_default_constructible_v<io_source>);

void ignore_call(const io_source& /*self*/, const readiness /*ready*/)
{
}

// Watches a descriptor the test expects to be accepted.
io_source watch(const int fd, const interest wanted, std::function<void(io_source, readiness)> callback, const dross::runloop& loop)
{
    return io_source::watch(fd, wanted, std::move(callback), loop).value();
}

// Another descriptor for the same socket, which the test gives away.
int duplicate_of(const int fd)
{
    const int made = ::dup(fd);
    EXPECT_GE(made, 0);
    return made;
}

bool is_open(const int fd)
{
    return ::fcntl(fd, F_GETFD) != -1;
}

// The loop of a thread that has ended.
dross::runloop ended_loop()
{
    std::optional<dross::runloop> ended;
    std::thread owner{ [&ended]() {
        ended = dross::runloop::current();
    } };
    owner.join();
    return *ended;
}

}  // namespace

TEST(io_source_test, the_callback_receives_the_source_and_what_is_ready)
{
    manual_loop on;
    const socket_pair pair;
    std::optional<readiness> told;
    std::optional<io_source> itself;
    const io_source source = watch(pair.one(), interest::read, [&](const io_source& self, const readiness ready) {
        told = ready;
        take_byte(self.fd());
        itself = self;
    }, on.loop);
    EXPECT_TRUE(source.valid());
    EXPECT_EQ(source.fd(), pair.one());
    EXPECT_EQ(on.loop.run_pending(), 0U);

    send_byte(pair.other());
    EXPECT_EQ(on.loop.run_pending(), 1U);
    ASSERT_TRUE(told.has_value());
    EXPECT_TRUE(told->readable);
    EXPECT_FALSE(told->writable);
    EXPECT_FALSE(told->hangup);
    EXPECT_EQ(itself, source);
}

TEST(io_source_test, each_interest_waits_for_what_it_names)
{
    manual_loop on;
    const socket_pair pair;
    send_byte(pair.other());

    const auto told = [&](const interest wanted) {
        readiness seen{};
        const io_source source = watch(pair.one(), wanted, [&seen](const io_source& /*self*/, const readiness ready) {
            seen.readable = seen.readable || ready.readable;
            seen.writable = seen.writable || ready.writable;
        }, on.loop);
        on.loop.run_pending();
        return std::pair{ seen.readable, seen.writable };
    };
    EXPECT_EQ(told(interest::read), std::pair(true, false));
    EXPECT_EQ(told(interest::write), std::pair(false, true));
    EXPECT_EQ(told(interest::read_write), std::pair(true, true));
}

TEST(io_source_test, a_hangup_is_told_until_the_source_is_invalidated)
{
    manual_loop on;
    socket_pair pair;
    int hangups = 0;
    io_source source = watch(pair.one(), interest::read, [&hangups](const io_source& /*self*/, const readiness ready) {
        hangups += ready.hangup ? 1 : 0;
    }, on.loop);

    pair.close_other();
    EXPECT_EQ(on.loop.run_pending(), 1U);
    EXPECT_EQ(on.loop.run_pending(), 1U);
    EXPECT_EQ(hangups, 2);

    source.invalidate();
    EXPECT_EQ(on.loop.run_pending(), 0U);
}

TEST(io_source_test, watch_without_a_loop_uses_the_calling_threads)
{
    const socket_pair pair;
    std::thread owner{ [&pair]() {
        int calls = 0;
        const auto source = io_source::watch(pair.one(), interest::write, [&calls](const io_source& /*self*/, const readiness /*ready*/) {
            ++calls;
        });
        ASSERT_TRUE(source.has_value());
        EXPECT_EQ(dross::runloop::current().run_pending(), 1U);
        EXPECT_EQ(calls, 1);
    } };
    owner.join();
}

TEST(io_source_test, a_source_watched_from_another_thread_is_called_on_the_loops)
{
    const socket_pair pair;
    dross::thread owner = dross::thread::create().value();
    std::optional<dross::runloop> loop;
    dross_test::event ready;
    ASSERT_TRUE(owner.perform([&]() {
        loop = dross::runloop::current();
        ready.set();
    }));
    ASSERT_TRUE(ready.wait());
    dross_test::event called;
    std::atomic<bool> on_owner{ false };
    const io_source source = watch(pair.one(), interest::read, [&](const io_source& self, const readiness /*ready*/) {
        take_byte(self.fd());
        on_owner.store(owner.is_current());
        called.set();
    }, *loop);

    send_byte(pair.other());
    EXPECT_TRUE(called.wait());
    EXPECT_TRUE(on_owner.load());
    owner.quit();
    owner.join();
}

TEST(io_source_test, a_descriptor_already_watched_on_the_loop_is_refused)
{
    manual_loop on;
    const socket_pair pair;
    int calls = 0;
    io_source first = watch(pair.one(), interest::write, [&calls](const io_source& /*self*/, const readiness /*ready*/) {
        ++calls;
    }, on.loop);

    const auto again = io_source::watch(pair.one(), interest::read, ignore_call, on.loop);
    ASSERT_FALSE(again.has_value());
    EXPECT_EQ(again.error(), dross::error(std::errc::file_exists));
    EXPECT_TRUE(first.valid());
    EXPECT_EQ(on.loop.run_pending(), 1U);
    EXPECT_EQ(calls, 1);

    first.invalidate();
    EXPECT_TRUE(io_source::watch(pair.one(), interest::write, ignore_call, on.loop).has_value());
}

TEST(io_source_test, a_descriptor_the_system_refuses_is_an_error_and_releases_the_callback)
{
    const manual_loop on;
    const auto held = std::make_shared<int>(0);
    const int never_open = std::numeric_limits<int>::max();
    const auto refused = io_source::watch(never_open, interest::read, [held](const io_source& /*self*/, const readiness /*ready*/) {
    }, on.loop);
    ASSERT_FALSE(refused.has_value());
    EXPECT_EQ(refused.error(), dross::error(std::errc::bad_file_descriptor));
    EXPECT_EQ(held.use_count(), 1);
}

TEST(io_source_test, a_finished_loop_is_an_error)
{
    const socket_pair pair;
    const auto late = io_source::watch(pair.one(), interest::read, ignore_call, ended_loop());
    ASSERT_FALSE(late.has_value());
    EXPECT_EQ(late.error(), dross::error(std::errc::invalid_argument));
}

TEST(io_source_test, a_negative_descriptor_is_refused_before_the_loop_is_asked)
{
    const auto ended = ended_loop();
    const auto number = io_source::watch(-1, interest::read, ignore_call, ended);
    ASSERT_FALSE(number.has_value());
    EXPECT_EQ(number.error(), dross::error(std::errc::bad_file_descriptor));

    const auto empty = io_source::watch(file_descriptor{}, interest::read, ignore_call, ended);
    ASSERT_FALSE(empty.has_value());
    EXPECT_EQ(empty.error(), dross::error(std::errc::bad_file_descriptor));
}

TEST(io_source_test, set_interest_replaces_what_the_source_waits_for)
{
    manual_loop on;
    const socket_pair pair;
    io_source source = watch(pair.one(), interest::read, ignore_call, on.loop);
    EXPECT_EQ(on.loop.run_pending(), 0U);

    ASSERT_TRUE(source.set_interest(interest::read_write).has_value());
    EXPECT_EQ(on.loop.run_pending(), 1U);

    ASSERT_TRUE(source.set_interest(interest::read).has_value());
    EXPECT_EQ(on.loop.run_pending(), 0U);
}

TEST(io_source_test, the_callback_can_stop_waiting_to_write)
{
    manual_loop on;
    const socket_pair pair;
    int calls = 0;
    const io_source source = watch(pair.one(), interest::read_write, [&calls](io_source self, const readiness /*ready*/) {
        ++calls;
        EXPECT_TRUE(self.set_interest(interest::read).has_value());
    }, on.loop);

    EXPECT_EQ(on.loop.run_pending(), 1U);
    EXPECT_EQ(on.loop.run_pending(), 0U);
    EXPECT_EQ(calls, 1);
    EXPECT_TRUE(source.valid());
}

TEST(io_source_test, set_interest_on_a_stopped_source_is_an_error)
{
    const socket_pair pair;
    {
        const manual_loop on;
        io_source source = watch(pair.one(), interest::read, ignore_call, on.loop);
        source.invalidate();
        const auto changed = source.set_interest(interest::write);
        ASSERT_FALSE(changed.has_value());
        EXPECT_EQ(changed.error(), dross::error(std::errc::invalid_argument));
    }
    std::optional<io_source> gone;
    {
        const manual_loop on;
        gone = watch(pair.one(), interest::read, ignore_call, on.loop);
    }
    const auto changed = gone->set_interest(interest::write);
    ASSERT_FALSE(changed.has_value());
    EXPECT_EQ(changed.error(), dross::error(std::errc::invalid_argument));
}

TEST(io_source_test, invalidate_is_idempotent_and_keeps_the_descriptor_open)
{
    manual_loop on;
    const socket_pair pair;
    io_source source = watch(pair.one(), interest::write, ignore_call, on.loop);
    source.invalidate();
    source.invalidate();

    EXPECT_FALSE(source.valid());
    EXPECT_EQ(on.loop.run_pending(), 0U);
    EXPECT_EQ(source.fd(), pair.one());
    send_byte(source.fd());
    take_byte(pair.other());
}

TEST(io_source_test, a_source_lasts_until_its_last_handle_goes)
{
    manual_loop on;
    const socket_pair pair;
    std::optional<io_source> first = watch(pair.one(), interest::write, ignore_call, on.loop);
    std::optional<io_source> second = first;
    EXPECT_EQ(first, second);

    first.reset();
    EXPECT_TRUE(second->valid());
    EXPECT_EQ(on.loop.run_pending(), 1U);

    second.reset();
    EXPECT_EQ(on.loop.run_pending(), 0U);
}

TEST(io_source_test, an_owned_descriptor_is_closed_when_the_source_stops)
{
    const manual_loop on;
    const socket_pair pair;
    const int fd = duplicate_of(pair.one());
    auto source = io_source::watch(file_descriptor{ fd }, interest::read, ignore_call, on.loop).value();
    EXPECT_EQ(source.fd(), fd);
    EXPECT_TRUE(is_open(fd));

    source.invalidate();
    EXPECT_FALSE(is_open(fd));
    EXPECT_EQ(source.fd(), -1);

    // The number is another file's from here on, and stays open.
    const file_descriptor next{ duplicate_of(pair.one()) };
    EXPECT_EQ(next.get(), fd);
    source.invalidate();
    EXPECT_TRUE(is_open(fd));
}

TEST(io_source_test, an_owned_descriptor_is_closed_when_the_last_handle_goes)
{
    const manual_loop on;
    const socket_pair pair;
    const int fd = duplicate_of(pair.one());
    std::optional<io_source> first = io_source::watch(file_descriptor{ fd }, interest::read, ignore_call, on.loop).value();
    std::optional<io_source> second = first;
    first.reset();
    EXPECT_TRUE(is_open(fd));
    second.reset();
    EXPECT_FALSE(is_open(fd));
}

TEST(io_source_test, an_owned_descriptor_stays_open_until_the_callback_returns)
{
    manual_loop on;
    const socket_pair pair;
    const int fd = duplicate_of(pair.one());
    const auto source = io_source::watch(file_descriptor{ fd }, interest::write, [fd](io_source self, const readiness /*ready*/) {
        self.invalidate();
        EXPECT_EQ(self.fd(), fd);
        send_byte(self.fd());
    }, on.loop)
                            .value();

    EXPECT_EQ(on.loop.run_pending(), 1U);
    take_byte(pair.other());
    EXPECT_FALSE(is_open(fd));
    EXPECT_EQ(source.fd(), -1);
}

TEST(io_source_test, an_owned_descriptor_is_open_while_the_captures_are_released)
{
    const manual_loop on;
    const socket_pair pair;
    const int fd = duplicate_of(pair.one());
    std::optional<io_source> source;
    int released = 0;
    auto last = std::make_shared<call_on_destroy>([&]() {
        ++released;
        EXPECT_EQ(source->fd(), fd);
        send_byte(fd);
    });
    source = io_source::watch(file_descriptor{ fd }, interest::read, [last = std::move(last)](const io_source& /*self*/, const readiness /*ready*/) {
    }, on.loop)
                 .value();

    source->invalidate();
    EXPECT_EQ(released, 1);
    take_byte(pair.other());
    EXPECT_FALSE(is_open(fd));
}

TEST(io_source_test, an_owned_descriptor_is_closed_when_the_captures_hold_the_last_handle)
{
    const socket_pair pair;
    const int fd = duplicate_of(pair.one());
    std::thread owner{ [&]() {
        const auto mine = std::make_shared<std::optional<io_source>>();
        *mine = io_source::watch(file_descriptor{ fd }, interest::read, [mine](const io_source& /*self*/, const readiness /*ready*/) {
        }).value();
    } };
    owner.join();
    EXPECT_FALSE(is_open(fd));
}

TEST(io_source_test, invalidate_through_a_handle_the_captures_hold_closes_the_owned_descriptor)
{
    const manual_loop on;
    const socket_pair pair;
    const int fd = duplicate_of(pair.one());
    auto mine = std::make_shared<std::optional<io_source>>();
    *mine = io_source::watch(file_descriptor{ fd }, interest::read, [mine](const io_source& /*self*/, const readiness /*ready*/) {
    }, on.loop)
                .value();

    // The only handle left goes with the captures during this call.
    io_source& last = **mine;
    mine.reset();
    last.invalidate();
    EXPECT_FALSE(is_open(fd));
}

TEST(io_source_test, an_owned_descriptor_is_closed_when_the_loop_ends)
{
    const socket_pair pair;
    const int fd = duplicate_of(pair.one());
    std::optional<io_source> source;
    std::thread owner{ [&]() {
        source = io_source::watch(file_descriptor{ fd }, interest::read, ignore_call).value();
        EXPECT_TRUE(is_open(fd));
    } };
    owner.join();
    EXPECT_FALSE(is_open(fd));
    EXPECT_EQ(source->fd(), -1);
}

TEST(io_source_test, an_owned_descriptor_is_closed_when_it_is_not_watched)
{
    const manual_loop on;
    const socket_pair pair;
    const int late = duplicate_of(pair.one());
    const auto finished = io_source::watch(file_descriptor{ late }, interest::read, ignore_call, ended_loop());
    ASSERT_FALSE(finished.has_value());
    EXPECT_EQ(finished.error(), dross::error(std::errc::invalid_argument));
    EXPECT_FALSE(is_open(late));

    const auto empty = io_source::watch(file_descriptor{}, interest::read, ignore_call, on.loop);
    ASSERT_FALSE(empty.has_value());
    EXPECT_EQ(empty.error(), dross::error(std::errc::bad_file_descriptor));
}

TEST(io_source_test, an_owned_descriptor_is_closed_once_when_another_thread_stops_the_source)
{
    manual_loop on;
    const socket_pair pair;
    for (int round = 0; round < 500; ++round) {
        const int fd = duplicate_of(pair.one());
        std::atomic<bool> running{ false };
        auto source = io_source::watch(file_descriptor{ fd }, interest::write, [&running, fd](const io_source& self, const readiness /*ready*/) {
            running = true;
            while (self.valid()) {
                std::this_thread::yield();
            }
            EXPECT_EQ(self.fd(), fd);
            EXPECT_TRUE(is_open(fd));
        }, on.loop)
                          .value();
        std::thread stopper{ [&]() {
            while (! running.load()) {
                std::this_thread::yield();
            }
            source.invalidate();
        } };
        EXPECT_EQ(on.loop.run_pending(), 1U);
        // Taken before the stopper is done, so a second close would hit it.
        const file_descriptor next{ duplicate_of(pair.one()) };
        stopper.join();
        EXPECT_EQ(source.fd(), -1);
        EXPECT_TRUE(is_open(next.get()));
    }
}

TEST(io_source_test, handles_to_different_sources_are_not_equal)
{
    const manual_loop on;
    const socket_pair pair;
    const io_source one = watch(pair.one(), interest::read, ignore_call, on.loop);
    const io_source other = watch(pair.other(), interest::read, ignore_call, on.loop);
    EXPECT_FALSE(one == other);
}

TEST(io_source_test, a_handle_the_callback_keeps_keeps_the_source_going)
{
    manual_loop on;
    const socket_pair pair;
    std::optional<io_source> kept;
    std::optional<io_source> first = watch(pair.one(), interest::write, [&kept](const io_source& self, const readiness /*ready*/) {
        kept = self;
    }, on.loop);
    EXPECT_EQ(on.loop.run_pending(), 1U);

    first.reset();
    EXPECT_EQ(on.loop.run_pending(), 1U);
    EXPECT_TRUE(kept->valid());
}

TEST(io_source_test, a_callback_holding_its_own_handle_is_released_by_invalidate)
{
    const manual_loop on;
    const socket_pair pair;
    const auto held = std::make_shared<std::optional<io_source>>();
    *held = watch(pair.one(), interest::read, [held](const io_source& /*self*/, const readiness /*ready*/) {
    }, on.loop);
    EXPECT_EQ(held.use_count(), 2);

    io_source source = **held;
    held->reset();
    EXPECT_TRUE(source.valid());
    source.invalidate();
    EXPECT_EQ(held.use_count(), 1);
}

TEST(io_source_test, invalidate_from_inside_the_callback_releases_it_once_it_returns)
{
    manual_loop on;
    const socket_pair pair;
    const auto held = std::make_shared<int>(0);
    const io_source source = watch(pair.one(), interest::write, [held](io_source self, const readiness /*ready*/) {
        self.invalidate();
        EXPECT_FALSE(self.valid());
        EXPECT_GE(held.use_count(), 2);
    }, on.loop);

    EXPECT_EQ(on.loop.run_pending(), 1U);
    EXPECT_EQ(on.loop.run_pending(), 0U);
    EXPECT_EQ(held.use_count(), 1);
    EXPECT_FALSE(source.valid());
}

TEST(io_source_test, the_captures_are_released_with_no_lock_held)
{
    manual_loop on;
    const socket_pair pair;
    const auto probe = std::make_shared<dross_test::lock_probe>([loop = on.loop]() {
        std::ignore = loop.pending_count();
    });
    io_source source = watch(pair.one(), interest::write, [check = dross_test::lock_check{ probe }](io_source self, const readiness /*ready*/) {
        self.invalidate();
    }, on.loop);
    EXPECT_EQ(on.loop.run_pending(), 1U);
    source = watch(pair.one(), interest::write, [check = dross_test::lock_check{ probe }](const io_source& /*self*/, const readiness /*ready*/) {
    }, on.loop);
    source.invalidate();

    EXPECT_GT(probe->checked.load(), 0);
    EXPECT_EQ(probe->blocked.load(), 0);
}

TEST(io_source_test, the_captures_are_released_once_the_loop_has_let_go_of_the_descriptor)
{
    const manual_loop on;
    const socket_pair pair;
    int released = 0;
    // Watching the descriptor again works only when nothing watches it.
    const auto callback = [&]() {
        return [last = std::make_shared<call_on_destroy>([&]() {
            ++released;
            EXPECT_TRUE(io_source::watch(pair.one(), interest::read, ignore_call, on.loop).has_value());
        })](const io_source& /*self*/, const readiness /*ready*/) {
        };
    };

    io_source source = watch(pair.one(), interest::read, callback(), on.loop);
    source.invalidate();
    EXPECT_EQ(released, 1);

    std::optional<io_source> dropped = watch(pair.one(), interest::read, callback(), on.loop);
    dropped.reset();
    EXPECT_EQ(released, 2);
}

TEST(io_source_test, a_callback_stopped_by_another_thread_is_released_once_the_loop_has_let_go)
{
    manual_loop on;
    const socket_pair pair;
    std::atomic<int> refused{ 0 };

    // The two threads have to meet in a short window. Others taking the
    // loop's lock widen it, and it is tried many times.
    std::atomic<bool> done{ false };
    std::array<std::thread, 2> contenders;
    for (auto& each : contenders) {
        each = std::thread{ [&]() {
            while (! done.load()) {
                std::ignore = on.loop.pending_count();
            }
        } };
    }
    for (int round = 0; round < 500; ++round) {
        std::atomic<bool> running{ false };
        auto last = std::make_shared<call_on_destroy>([&]() {
            if (! io_source::watch(pair.one(), interest::read, ignore_call, on.loop)) {
                ++refused;
            }
        });
        io_source source = watch(pair.one(), interest::write, [&running, last = std::move(last)](const io_source& self, const readiness /*ready*/) {
            running = true;
            while (self.valid()) {
                std::this_thread::yield();
            }
        }, on.loop);
        std::thread stopper{ [&]() {
            while (! running.load()) {
                std::this_thread::yield();
            }
            source.invalidate();
        } };
        EXPECT_EQ(on.loop.run_pending(), 1U);
        stopper.join();
    }
    done = true;
    for (auto& each : contenders) {
        each.join();
    }
    EXPECT_EQ(refused.load(), 0);
}

TEST(io_source_test, a_loop_whose_thread_ends_stops_its_sources_there)
{
    const socket_pair pair;
    std::optional<io_source> source;
    std::atomic<bool> released_on_owner{ false };
    std::thread owner{ [&]() {
        const auto held = std::make_shared<dross_test::call_on_destroy>([&released_on_owner, id = std::this_thread::get_id()]() {
            released_on_owner.store(std::this_thread::get_id() == id);
        });
        source = watch(pair.one(), interest::read, [held](const io_source& /*self*/, const readiness /*ready*/) {
        }, dross::runloop::current());
        EXPECT_TRUE(source->valid());
    } };
    owner.join();

    EXPECT_FALSE(source->valid());
    EXPECT_TRUE(released_on_owner.load());
}

TEST(io_source_test, a_loop_that_ends_releases_a_callback_holding_the_last_handle)
{
    const socket_pair pair;
    std::weak_ptr<std::optional<io_source>> watched;
    std::thread owner{ [&]() {
        auto mine = std::make_shared<std::optional<io_source>>();
        watched = mine;
        *mine = watch(pair.one(), interest::read, [mine](const io_source& /*self*/, const readiness /*ready*/) {
        }, dross::runloop::current());
        mine.reset();
        EXPECT_FALSE(watched.expired());
    } };
    owner.join();
    EXPECT_TRUE(watched.expired());
}

TEST(io_source_test, a_thread_made_with_a_body_lasts_until_its_source_stops)
{
    const socket_pair pair;
    std::optional<io_source> source;
    std::atomic<int> calls{ 0 };
    dross::thread worker = dross::thread::create([&]() {
        source = watch(pair.one(), interest::read, [&calls](io_source self, const readiness /*ready*/) {
            ++calls;
            take_byte(self.fd());
            if (calls.load() == 2) {
                self.invalidate();
            }
        }, dross::runloop::current());
    }).value();

    send_byte(pair.other());
    send_byte(pair.other());
    worker.join();
    EXPECT_EQ(calls.load(), 2);
}

TEST(io_source_test, a_run_the_callback_starts_does_not_call_it_again)
{
    manual_loop on;
    const socket_pair pair;
    int calls = 0;
    const io_source source = watch(pair.one(), interest::write, [&](const io_source& /*self*/, const readiness /*ready*/) {
        ++calls;
        EXPECT_EQ(on.loop.run_pending(), 0U);
    }, on.loop);

    EXPECT_EQ(on.loop.run_pending(), 1U);
    EXPECT_EQ(calls, 1);
}

TEST(io_source_test, a_ready_source_does_not_keep_tasks_from_running)
{
    manual_loop on;
    const socket_pair pair;
    int calls = 0;
    int tasks = 0;
    const io_source source = watch(pair.one(), interest::write, [&calls](const io_source& /*self*/, const readiness /*ready*/) {
        ++calls;
    }, on.loop);
    for (int i = 0; i < 3; ++i) {
        std::ignore = on.loop.perform([&]() {
            if (++tasks == 3) {
                on.loop.quit();
            }
        });
    }

    on.loop.run();
    EXPECT_EQ(tasks, 3);
    EXPECT_EQ(calls, 3);
}

TEST(io_source_test, dropping_the_last_handle_from_another_thread_while_the_loop_is_running)
{
    dross::runloop loop = dross::runloop_access::standalone(dross::time_source::steady());
    const socket_pair pair;
    std::atomic<int> calls{ 0 };
    std::optional<io_source> source = watch(pair.one(), interest::write, [&calls](const io_source& /*self*/, const readiness /*ready*/) {
        ++calls;
    }, loop);

    std::thread dropper{ [&]() {
        while (calls.load() < 3) {
            std::this_thread::yield();
        }
        source.reset();
        loop.quit();
    } };
    loop.run();
    dropper.join();

    const int after_drop = calls.load();
    EXPECT_EQ(loop.run_pending(), 0U);
    EXPECT_EQ(calls.load(), after_drop);
}

TEST(io_source_test, a_callback_that_lets_an_exception_out_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH(
        {
            manual_loop on;
            const socket_pair pair;
            const io_source source = watch(pair.one(), interest::write, [](const io_source& /*self*/, const readiness /*ready*/) {
                throw std::runtime_error{ "from a source" };
            }, on.loop);
            on.loop.run_pending();
        },
        "dross: runloop: a task or a callback let an exception out: from a source");
}

TEST(io_source_test, a_misuse_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    const manual_loop on;
    const socket_pair pair;
    const std::function<void(io_source, readiness)> empty;
    constexpr auto kUnnamed = static_cast<interest>(9);
    EXPECT_DEATH(std::ignore = io_source::watch(pair.one(), interest::read, empty, on.loop), "dross: io_source::watch: the callback is empty");
    EXPECT_DEATH(std::ignore = io_source::watch(pair.one(), kUnnamed, ignore_call, on.loop),
                 "dross: io_source::watch: the interest is not one io_source::interest names");

    io_source source = watch(pair.one(), interest::read, ignore_call, on.loop);
    EXPECT_DEATH(std::ignore = source.set_interest(kUnnamed), "dross: io_source::set_interest: the interest is not one io_source::interest names");
}
