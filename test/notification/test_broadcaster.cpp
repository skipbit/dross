#include "../thread/test_support.h"
#include "dross/notification/broadcaster.h"
#include "dross/notification/delivery.h"
#include "dross/notification/error.h"
#include "dross/notification/listener.h"
#include "dross/notification/notification.h"
#include "dross/notification/subscription.h"
#include "dross/notification/topic.h"
#include "dross/thread/runloop.h"
#include "dross/thread/thread.h"
#include "file_local_peer.h"

#include <gtest/gtest.h>

#include <atomic>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using dross_test::event;

struct progress {
    int done;
    int total;
};

struct ratio {
    double value;
};

inline constexpr dross::topic<progress> kProgress{ "com.example.test.progress" };
inline constexpr dross::topic<ratio> kProgressAsRatio{ "com.example.test.progress" };
inline constexpr dross::topic<progress> kOther{ "com.example.test.other" };
inline constexpr dross::topic<int> kCount{ "com.example.test.count" };
inline constexpr dross::topic<std::string> kText{ "com.example.test.text" };

// How often the values that share it were copied and moved.
struct tally final {
    std::atomic<int> copies{ 0 };
    std::atomic<int> moves{ 0 };
};

// Counts the copies and moves made of it on a tally, which outlives it.
struct counted final {
    tally* on;

    explicit counted(tally& shared)
        : on{ &shared }
    {
    }

    counted(const counted& other)
        : on{ other.on }
    {
        ++on->copies;
    }

    counted(counted&& other) noexcept
        : on{ other.on }
    {
        ++on->moves;
    }

    ~counted() = default;
    counted& operator=(const counted& other) = delete;
    counted& operator=(counted&& other) = delete;
};

inline constexpr dross::topic<counted> kCounted{ "com.example.test.counted" };

// A type with a member function, for a pointer to member as a subscriber.
struct has_member final {
    void show() const
    {
    }
};

inline constexpr dross::topic<has_member> kHasMember{ "com.example.test.has_member" };

template <typename F>
concept hears_count_type = requires(dross::listener& ears, F function) { ears.subscribe(kCount, function, dross::delivery::direct()); };

static_assert(hears_count_type<void (*)(const int&)>);
static_assert(! hears_count_type<std::nullptr_t>);

// Subscribes and unwraps, failing the test when subscribing fails.
template <typename T, typename F>
dross::subscription subscribe(dross::listener& ears, const dross::topic<T>& which, F&& function, const dross::delivery& how)
{
    auto made = ears.subscribe(which, std::forward<F>(function), how);
    EXPECT_TRUE(made.has_value());
    return made ? std::move(*made) : dross::subscription{};
}

}  // namespace

TEST(broadcaster_test, handles_name_the_broadcaster_they_were_copied_from)
{
    const auto first = dross::broadcaster::create();
    const auto copy = first;
    const auto second = dross::broadcaster::create();

    EXPECT_TRUE(copy == first);
    EXPECT_FALSE(second == first);
}

TEST(broadcaster_test, listener_handles_name_the_listener_they_were_copied_from)
{
    const auto news = dross::broadcaster::create();
    const auto first = dross::listener::create(news);
    const auto copy = first;
    const auto second = dross::listener::create(news);

    EXPECT_TRUE(copy == first);
    EXPECT_FALSE(second == first);
}

TEST(broadcaster_test, a_subscriber_is_called_with_the_value_sent)
{
    auto news = dross::broadcaster::create();
    auto ears = dross::listener::create(news);
    std::vector<int> seen;
    auto token = subscribe(ears, kProgress, [&seen](const progress& now) {
        seen.push_back(now.done);
        seen.push_back(now.total);
    }, dross::delivery::direct());

    news.notify(kProgress, progress{ 3, 10 });

    EXPECT_EQ(seen, (std::vector<int>{ 3, 10 }));
}

TEST(broadcaster_test, every_subscriber_is_called_with_the_same_one_value)
{
    dross_test::reset_main_loop();
    auto news = dross::broadcaster::create();
    auto ears = dross::listener::create(news);
    std::vector<const progress*> seen;
    auto record = [&seen](const progress& now) {
        seen.push_back(&now);
    };
    auto direct = subscribe(ears, kProgress, record, dross::delivery::direct());
    auto queued = subscribe(ears, kProgress, record, dross::delivery::queued());

    news.notify(kProgress, progress{ 1, 2 });
    dross::runloop::current().run_pending();

    ASSERT_EQ(seen.size(), 2U);
    EXPECT_EQ(seen[0], seen[1]);
}

TEST(broadcaster_test, a_value_sent_is_copied_once_from_an_lvalue_and_never_from_an_rvalue)
{
    auto news = dross::broadcaster::create();
    auto ears = dross::listener::create(news);
    auto first = subscribe(ears, kCounted, [](const counted&) {
    }, dross::delivery::direct());
    auto second = subscribe(ears, kCounted, [](const counted&) {
    }, dross::delivery::direct());

    tally of_kept;
    const counted kept{ of_kept };
    news.notify(kCounted, kept);
    EXPECT_EQ(of_kept.copies.load(), 1);

    tally of_moved;
    counted moved{ of_moved };
    news.notify(kCounted, std::move(moved));
    EXPECT_EQ(of_moved.copies.load(), 0);
}

TEST(broadcaster_test, a_notification_no_one_subscribes_to_is_not_put_anywhere)
{
    auto news = dross::broadcaster::create();

    tally of_moved;
    counted moved{ of_moved };
    news.notify(kCounted, std::move(moved));

    // One move into the parameter, and none into a value for subscribers.
    EXPECT_EQ(of_moved.moves.load(), 1);
    EXPECT_EQ(of_moved.copies.load(), 0);
}

TEST(broadcaster_test, topics_of_one_name_and_different_types_do_not_reach_each_other)
{
    auto news = dross::broadcaster::create();
    auto ears = dross::listener::create(news);
    std::vector<std::string> seen;
    auto as_progress = subscribe(ears, kProgress, [&seen](const progress&) {
        seen.emplace_back("progress");
    }, dross::delivery::direct());
    auto as_ratio = subscribe(ears, kProgressAsRatio, [&seen](const ratio&) {
        seen.emplace_back("ratio");
    }, dross::delivery::direct());

    news.notify(kProgressAsRatio, ratio{ 0.5 });
    news.notify(kProgress, progress{ 1, 2 });

    EXPECT_EQ(seen, (std::vector<std::string>{ "ratio", "progress" }));
}

TEST(broadcaster_test, types_of_one_name_in_the_unnamed_namespaces_of_two_files_do_not_reach_each_other)
{
    auto news = dross::broadcaster::create();
    auto ears = dross::listener::create(news);
    int mine = 0;
    auto here = subscribe(ears, kProgress, [&mine](const progress&) {
        ++mine;
    }, dross::delivery::direct());
    auto theirs = std::make_shared<std::atomic<int>>(0);
    auto there = dross_test::file_local_peer::subscribe(ears, theirs);
    ASSERT_TRUE(there.active());

    news.notify(kProgress, progress{ 1, 2 });
    dross_test::file_local_peer::notify(news);

    EXPECT_EQ(mine, 1);
    EXPECT_EQ(theirs->load(), 1);
}

TEST(broadcaster_test, a_value_that_converts_to_the_topics_type_is_sent_as_that_type)
{
    auto news = dross::broadcaster::create();
    auto ears = dross::listener::create(news);
    std::vector<std::string> seen;
    auto token = subscribe(ears, kText, [&seen](const std::string& now) {
        seen.push_back(now);
    }, dross::delivery::direct());

    news.notify(kText, "hello");

    EXPECT_EQ(seen, (std::vector<std::string>{ "hello" }));
}

TEST(broadcaster_test, topics_of_different_names_do_not_reach_each_other)
{
    auto news = dross::broadcaster::create();
    auto ears = dross::listener::create(news);
    int called = 0;
    auto token = subscribe(ears, kProgress, [&called](const progress&) {
        ++called;
    }, dross::delivery::direct());

    news.notify(kOther, progress{ 1, 2 });

    EXPECT_EQ(called, 0);
}

TEST(broadcaster_test, a_notification_sent_before_subscribing_is_not_received)
{
    auto news = dross::broadcaster::create();
    auto ears = dross::listener::create(news);
    news.notify(kProgress, progress{ 1, 2 });

    int called = 0;
    auto token = subscribe(ears, kProgress, [&called](const progress&) {
        ++called;
    }, dross::delivery::direct());

    EXPECT_EQ(called, 0);
}

TEST(broadcaster_test, notifications_from_one_thread_are_received_in_the_order_sent)
{
    dross_test::reset_main_loop();
    auto news = dross::broadcaster::create();
    auto ears = dross::listener::create(news);
    std::vector<int> seen;
    auto token = subscribe(ears, kCount, [&seen](const int& value) {
        seen.push_back(value);
    }, dross::delivery::queued());

    for (int value = 0; value < 5; ++value) {
        news.notify(kCount, value);
    }
    dross::runloop::current().run_pending();

    EXPECT_EQ(seen, (std::vector<int>{ 0, 1, 2, 3, 4 }));
}

TEST(broadcaster_test, one_who_subscribes_from_inside_a_subscriber_receives_the_next_notification)
{
    auto news = dross::broadcaster::create();
    auto ears = dross::listener::create(news);
    std::vector<int> late;
    std::optional<dross::subscription> later;
    auto first = subscribe(ears, kCount, [&](const int&) {
        if (! later) {
            later = subscribe(ears, kCount, [&late](const int& value) {
                late.push_back(value);
            }, dross::delivery::direct());
        }
    }, dross::delivery::direct());

    news.notify(kCount, 1);
    news.notify(kCount, 2);

    EXPECT_EQ(late, std::vector<int>{ 2 });
}

TEST(broadcaster_test, a_subscriber_can_send_from_inside_its_function)
{
    auto news = dross::broadcaster::create();
    auto ears = dross::listener::create(news);
    std::vector<int> seen;
    auto token = subscribe(ears, kCount, [&](const int& value) {
        seen.push_back(value);
        if (value < 3) {
            news.notify(kCount, value + 1);
        }
    }, dross::delivery::direct());

    news.notify(kCount, 1);

    EXPECT_EQ(seen, (std::vector<int>{ 1, 2, 3 }));
}

TEST(broadcaster_test, nothing_sent_after_a_subscription_ends_is_received)
{
    auto news = dross::broadcaster::create();
    auto ears = dross::listener::create(news);
    int called = 0;
    auto token = subscribe(ears, kCount, [&called](const int&) {
        ++called;
    }, dross::delivery::direct());

    token.reset();
    news.notify(kCount, 1);

    EXPECT_EQ(called, 0);
}

TEST(broadcaster_test, an_ended_subscribers_function_is_let_go_when_it_ends)
{
    auto news = dross::broadcaster::create();
    auto ears = dross::listener::create(news);
    auto held = std::make_shared<int>(0);
    const std::weak_ptr<int> watch = held;
    auto token = subscribe(ears, kCount, [held = std::move(held)](const int&) {
    }, dross::delivery::direct());

    token.reset();

    EXPECT_TRUE(watch.expired());
}

TEST(broadcaster_test, a_subscriber_on_a_type_from_an_unnamed_namespace_is_let_go_when_it_ends)
{
    auto news = dross::broadcaster::create();
    auto ears = dross::listener::create(news);
    auto held = std::make_shared<int>(0);
    const std::weak_ptr<int> watch = held;
    auto token = subscribe(ears, kProgress, [held = std::move(held)](const progress&) {
    }, dross::delivery::direct());

    token.reset();

    EXPECT_TRUE(watch.expired());
}

TEST(broadcaster_test, a_subscriber_that_holds_its_broadcaster_is_let_go_when_it_ends)
{
    std::optional<dross::broadcaster> news{ dross::broadcaster::create() };
    std::optional<dross::listener> ears{ dross::listener::create(*news) };
    auto held = std::make_shared<int>(0);
    const std::weak_ptr<int> watch = held;
    auto token = subscribe(*ears, kCount, [handle = *news, held = std::move(held)](const int&) {
    }, dross::delivery::direct());

    token.reset();
    news.reset();
    ears.reset();

    EXPECT_TRUE(watch.expired());
}

TEST(broadcaster_test, a_subscription_goes_on_after_every_listener_handle_has_gone)
{
    auto news = dross::broadcaster::create();
    int called = 0;
    dross::subscription token;
    {
        auto ears = dross::listener::create(news);
        token = subscribe(ears, kCount, [&called](const int&) {
            ++called;
        }, dross::delivery::direct());
    }

    news.notify(kCount, 1);

    EXPECT_EQ(called, 1);
    EXPECT_TRUE(token.active());
}

TEST(broadcaster_test, a_subscription_is_not_active_once_its_broadcaster_has_gone)
{
    std::optional<dross::broadcaster> news{ dross::broadcaster::create() };
    auto ears = dross::listener::create(*news);
    auto token = subscribe(ears, kCount, [](const int&) {
    }, dross::delivery::direct());
    EXPECT_TRUE(token.active());

    news.reset();

    EXPECT_FALSE(token.active());
}

TEST(broadcaster_test, subscribing_after_the_broadcaster_has_gone_makes_a_subscription_that_is_not_active)
{
    std::optional<dross::broadcaster> news{ dross::broadcaster::create() };
    auto ears = dross::listener::create(*news);
    news.reset();

    auto made = ears.subscribe(kCount, [](const int&) {
    }, dross::delivery::direct());

    ASSERT_TRUE(made.has_value());
    EXPECT_FALSE(made->active());
}

TEST(broadcaster_test, subscribing_with_an_empty_function_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    auto news = dross::broadcaster::create();
    auto ears = dross::listener::create(news);
    void (*no_function)(const int&) = nullptr;
    const std::function<void(const int&)> empty;

    EXPECT_DEATH(std::ignore = ears.subscribe(kCount, no_function, dross::delivery::direct()), "dross: listener::subscribe: the function is empty");
    EXPECT_DEATH(std::ignore = ears.subscribe(kCount, empty, dross::delivery::direct()), "dross: listener::subscribe: the function is empty");
}

TEST(broadcaster_test, subscribing_with_an_empty_member_pointer_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    auto news = dross::broadcaster::create();
    auto ears = dross::listener::create(news);
    void (has_member::*const no_member)() const = nullptr;

    EXPECT_DEATH(std::ignore = ears.subscribe(kHasMember, no_member, dross::delivery::direct()), "dross: listener::subscribe: the function is empty");
}

TEST(broadcaster_test, the_error_category_is_named_and_describes_its_values)
{
    const std::error_code code = dross::notification_errc::type_not_convertible;

    EXPECT_STREQ(code.category().name(), "dross.notification");
    EXPECT_FALSE(code.message().empty());
}

TEST(broadcaster_test, a_code_outside_the_error_enumeration_is_unknown)
{
    EXPECT_EQ(dross::notification_category().message(0), "unknown notification error");
    EXPECT_EQ(dross::notification_category().message(2), "unknown notification error");
    EXPECT_EQ(dross::notification_category().message(257), "unknown notification error");
    EXPECT_EQ(dross::notification_category().message(-255), "unknown notification error");
}

TEST(broadcaster_test, a_direct_subscriber_that_lets_an_exception_out_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH(
        {
            auto news = dross::broadcaster::create();
            auto ears = dross::listener::create(news);
            auto throwing = subscribe(ears, kCount, [](const int&) {
                throw std::runtime_error{ "from the subscriber" };
            }, dross::delivery::direct());
            news.notify(kCount, 1);
        },
        "dross: subscription: a subscriber's function let an exception out: from the subscriber");
}

TEST(broadcaster_test, a_subscriber_on_another_thread_is_called_there)
{
    auto news = dross::broadcaster::create();
    auto ears = dross::listener::create(news);
    auto worker = dross::thread::create().value();
    auto known = std::make_shared<event>();
    dross::runloop worker_loop = dross::runloop::current();
    std::thread::id worker_id;
    std::ignore = worker.perform([&, known]() {
        worker_loop = dross::runloop::current();
        worker_id = std::this_thread::get_id();
        known->set();
    });
    ASSERT_TRUE(known->wait());

    auto called = std::make_shared<event>();
    std::thread::id called_on;
    auto token = subscribe(ears, kCount, [&called_on, called](const int&) {
        called_on = std::this_thread::get_id();
        called->set();
    }, dross::delivery::queued(worker_loop));
    news.notify(kCount, 1);

    ASSERT_TRUE(called->wait());
    EXPECT_EQ(called_on, worker_id);
    token.reset();
    worker.quit();
    worker.join();
}

TEST(broadcaster_test, sending_subscribing_and_ending_on_many_threads_at_once_is_free_of_races)
{
    auto news = dross::broadcaster::create();
    auto ears = dross::listener::create(news);
    std::atomic<int> received{ 0 };
    auto always = subscribe(ears, kCount, [&received](const int&) {
        ++received;
    }, dross::delivery::direct());

    constexpr int kThreads = 4;
    constexpr int kRounds = 200;
    std::vector<std::thread> threads;
    threads.reserve(kThreads);
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&]() {
            for (int round = 0; round < kRounds; ++round) {
                auto copy = ears;
                auto brief = subscribe(copy, kCount, [](const int&) {
                }, dross::delivery::direct());
                news.notify(kCount, round);
                brief.reset();
            }
        });
    }
    for (auto& each : threads) {
        each.join();
    }

    EXPECT_EQ(received.load(), kThreads * kRounds);
}

TEST(broadcaster_test, notify_returns_a_notification_that_can_be_kept)
{
    auto news = dross::broadcaster::create();

    const dross::notification sent = news.notify(kCount, 1);
    const dross::notification copy = sent;

    EXPECT_TRUE(std::is_copy_constructible_v<dross::notification>);
}
