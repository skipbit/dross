#include "thread/callback_slot.h"

#include <gtest/gtest.h>

#include <memory>
#include <utility>

namespace {

using slot = dross::callback_slot<>;

}  // namespace

TEST(callback_slot_test, take_is_empty_while_another_call_has_the_callback)
{
    slot callbacks{ [] {
    } };

    const auto taken = callbacks.take();

    EXPECT_TRUE(taken);
    EXPECT_FALSE(callbacks.take());
}

TEST(callback_slot_test, a_callback_given_back_can_be_taken_again)
{
    slot callbacks{ [] {
    } };
    auto taken = callbacks.take();

    EXPECT_TRUE(callbacks.give_back(taken));

    EXPECT_FALSE(taken);
    EXPECT_TRUE(callbacks.take());
}

TEST(callback_slot_test, give_back_after_stop_leaves_the_callback_with_the_caller)
{
    auto captured = std::make_shared<int>(0);
    const std::weak_ptr<int> alive = captured;
    slot callbacks{ [captured = std::move(captured)] {
    } };
    auto taken = callbacks.take();
    const auto released = callbacks.stop();

    EXPECT_FALSE(callbacks.give_back(taken));

    EXPECT_TRUE(taken);
    EXPECT_FALSE(alive.expired());
}

TEST(callback_slot_test, stop_during_a_call_returns_nothing)
{
    slot callbacks{ [] {
    } };
    const auto taken = callbacks.take();

    EXPECT_FALSE(callbacks.stop());

    EXPECT_TRUE(callbacks.stopped());
}

TEST(callback_slot_test, stop_returns_the_callback_and_leaves_none)
{
    slot callbacks{ [] {
    } };
    EXPECT_FALSE(callbacks.stopped());

    EXPECT_TRUE(callbacks.stop());

    EXPECT_TRUE(callbacks.stopped());
    EXPECT_FALSE(callbacks.take());
}

TEST(callback_slot_test, the_captures_of_a_released_callback_may_stop_again)
{
    std::unique_ptr<slot> callbacks;
    int stopped_again = 0;
    std::shared_ptr<void> on_destroy{ nullptr, [&](void*) {
        const auto again = callbacks->stop();
        ++stopped_again;
    } };
    callbacks = std::make_unique<slot>([on_destroy = std::move(on_destroy)] {
    });

    {
        const auto released = callbacks->stop();
        EXPECT_EQ(stopped_again, 0);
    }

    EXPECT_EQ(stopped_again, 1);
}

TEST(callback_slot_test, the_callback_taken_receives_its_arguments)
{
    int sum = 0;
    dross::callback_slot<int, int> callbacks{ [&sum](int first, int second) {
        sum = first * 10 + second;
    } };

    callbacks.take()(4, 2);

    EXPECT_EQ(sum, 42);
}
