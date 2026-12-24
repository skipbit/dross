#include "dross/type/error.h"
#include "platform/poller.h"
#include "socket_pair.h"

#include <gtest/gtest.h>

#include <chrono>
#include <optional>
#include <system_error>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

#if defined(__APPLE__)
#include <sys/event.h>
#endif

namespace {

using namespace std::chrono_literals;

using dross_test::socket_pair;

dross::poller make_poller()
{
    auto made = dross::poller::create();
    EXPECT_TRUE(made.has_value());
    return std::move(made).value();
}

std::optional<dross::poller::event> find(const std::vector<dross::poller::event>& events, const int fd)
{
    for (const auto& each : events) {
        if (each.fd == fd) {
            return each;
        }
    }
    return std::nullopt;
}

#if defined(__APPLE__)
// kevent names both a type and a function, so the type needs the keyword.
using kernel_event = struct kevent;

// A kqueue with an event waiting. Another kqueue takes it for reading and
// refuses it for writing.
class read_only_queue final {
public:
    read_only_queue()
        : _queue{ ::kqueue() }
    {
        EXPECT_GE(_queue, 0);
        kernel_event event{};
        EV_SET(&event, 1, EVFILT_USER, EV_ADD, 0, 0, nullptr);
        EXPECT_EQ(::kevent(_queue, &event, 1, nullptr, 0, nullptr), 0);
        EV_SET(&event, 1, EVFILT_USER, 0, NOTE_TRIGGER, 0, nullptr);
        EXPECT_EQ(::kevent(_queue, &event, 1, nullptr, 0, nullptr), 0);
    }

    ~read_only_queue()
    {
        ::close(_queue);
    }

    read_only_queue(const read_only_queue& other) = delete;
    read_only_queue(read_only_queue&& other) = delete;
    read_only_queue& operator=(const read_only_queue& other) = delete;
    read_only_queue& operator=(read_only_queue&& other) = delete;

    [[nodiscard]] int fd() const noexcept
    {
        return _queue;
    }

private:
    const int _queue;
};
#endif

}  // namespace

TEST(poller_test, a_socket_with_room_is_writable)
{
    const socket_pair pair;
    auto watcher = make_poller();
    ASSERT_TRUE(watcher.add(pair.one(), dross::poller::interest::write).has_value());
    const auto ready = watcher.wait(1000ms);
    ASSERT_TRUE(ready.has_value());
    const auto found = find(*ready, pair.one());
    ASSERT_TRUE(found.has_value());
    EXPECT_TRUE(found->writable);
    EXPECT_FALSE(found->readable);
}

TEST(poller_test, a_socket_is_readable_once_the_peer_writes)
{
    const socket_pair pair;
    auto watcher = make_poller();
    ASSERT_TRUE(watcher.add(pair.one(), dross::poller::interest::read).has_value());

    const auto before = watcher.wait(0ms);
    ASSERT_TRUE(before.has_value());
    EXPECT_FALSE(find(*before, pair.one()).has_value());

    const char byte = 'x';
    ASSERT_EQ(::write(pair.other(), &byte, 1), 1);
    const auto after = watcher.wait(1000ms);
    ASSERT_TRUE(after.has_value());
    const auto found = find(*after, pair.one());
    ASSERT_TRUE(found.has_value());
    EXPECT_TRUE(found->readable);
    EXPECT_FALSE(found->writable);
}

TEST(poller_test, change_replaces_what_is_waited_for)
{
    const socket_pair pair;
    auto watcher = make_poller();
    ASSERT_TRUE(watcher.add(pair.one(), dross::poller::interest::write).has_value());
    ASSERT_TRUE(watcher.change(pair.one(), dross::poller::interest::read).has_value());

    const auto quiet = watcher.wait(0ms);
    ASSERT_TRUE(quiet.has_value());
    EXPECT_FALSE(find(*quiet, pair.one()).has_value());

    ASSERT_TRUE(watcher.change(pair.one(), dross::poller::interest::read_write).has_value());
    const auto both = watcher.wait(1000ms);
    ASSERT_TRUE(both.has_value());
    const auto found = find(*both, pair.one());
    ASSERT_TRUE(found.has_value());
    EXPECT_TRUE(found->writable);
}

TEST(poller_test, a_removed_socket_is_not_reported)
{
    const socket_pair pair;
    auto watcher = make_poller();
    ASSERT_TRUE(watcher.add(pair.one(), dross::poller::interest::read_write).has_value());
    watcher.remove(pair.one());
    const auto ready = watcher.wait(0ms);
    ASSERT_TRUE(ready.has_value());
    EXPECT_TRUE(ready->empty());
}

TEST(poller_test, a_peer_that_goes_is_seen_as_readable)
{
    socket_pair pair;
    auto watcher = make_poller();
    ASSERT_TRUE(watcher.add(pair.one(), dross::poller::interest::read).has_value());
    pair.close_other();
    const auto ready = watcher.wait(1000ms);
    ASSERT_TRUE(ready.has_value());
    const auto found = find(*ready, pair.one());
    ASSERT_TRUE(found.has_value());
    EXPECT_TRUE(found->readable);
    char byte = 0;
    EXPECT_EQ(::read(pair.one(), &byte, 1), 0);
}

TEST(poller_test, wait_returns_empty_when_the_timeout_passes)
{
    auto watcher = make_poller();
    const auto started = std::chrono::steady_clock::now();
    const auto ready = watcher.wait(50ms);
    ASSERT_TRUE(ready.has_value());
    EXPECT_TRUE(ready->empty());
    EXPECT_GE(std::chrono::steady_clock::now() - started, 40ms);
}

TEST(poller_test, wake_from_another_thread_ends_a_wait_without_a_timeout)
{
    auto watcher = make_poller();
    std::thread waker([&watcher] {
        std::this_thread::sleep_for(20ms);
        watcher.wake();
    });
    const auto ready = watcher.wait();
    waker.join();
    ASSERT_TRUE(ready.has_value());
    EXPECT_TRUE(ready->empty());
}

TEST(poller_test, a_wake_before_the_wait_ends_the_next_wait_once)
{
    auto watcher = make_poller();
    watcher.wake();
    const auto first = watcher.wait(1000ms);
    ASSERT_TRUE(first.has_value());
    EXPECT_TRUE(first->empty());

    const auto started = std::chrono::steady_clock::now();
    const auto second = watcher.wait(50ms);
    ASSERT_TRUE(second.has_value());
    EXPECT_GE(std::chrono::steady_clock::now() - started, 40ms);
}

TEST(poller_test, adding_a_descriptor_that_is_not_open_fails)
{
    auto watcher = make_poller();
    const auto added = watcher.add(-1, dross::poller::interest::read);
    ASSERT_FALSE(added.has_value());
    EXPECT_EQ(added.error(), dross::error(std::errc::bad_file_descriptor));
}

#if defined(__APPLE__)
TEST(poller_test, a_refused_add_leaves_nothing_behind)
{
    const read_only_queue queue;
    auto watcher = make_poller();
    ASSERT_FALSE(watcher.add(queue.fd(), dross::poller::interest::read_write).has_value());
    const auto ready = watcher.wait(0ms);
    ASSERT_TRUE(ready.has_value());
    EXPECT_TRUE(ready->empty());
}

TEST(poller_test, a_refused_change_keeps_what_was_waited_for)
{
    const read_only_queue queue;
    auto watcher = make_poller();
    ASSERT_TRUE(watcher.add(queue.fd(), dross::poller::interest::read).has_value());
    ASSERT_FALSE(watcher.change(queue.fd(), dross::poller::interest::write).has_value());
    const auto ready = watcher.wait(0ms);
    ASSERT_TRUE(ready.has_value());
    const auto found = find(*ready, queue.fd());
    ASSERT_TRUE(found.has_value());
    EXPECT_TRUE(found->readable);
}
#endif
