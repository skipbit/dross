#include "ipc/part_calls.h"

#include <gtest/gtest.h>

#include <tuple>

namespace {

TEST(part_calls_test, calls_one_after_another_and_then_closed_are_kept)
{
    dross::part_calls calls{ dross::part_calls::for_channel_events() };
    {
        const auto call = calls.any("received");
    }
    {
        const auto call = calls.any("received");
    }
    const auto call = calls.last("closed");
}

TEST(part_calls_test, a_call_after_closed_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    dross::part_calls calls{ dross::part_calls::for_channel_events() };
    {
        const auto call = calls.last("closed");
    }
    EXPECT_DEATH(std::ignore = calls.any("received"), "message_channel_events::received: called after closed\\(\\)");
    EXPECT_DEATH(std::ignore = calls.last("closed"), "closed: called after closed");
}

TEST(part_calls_test, a_call_while_another_is_under_way_stops_the_program)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    dross::part_calls calls{ dross::part_calls::for_channel_events() };
    const auto call = calls.any("received");
    EXPECT_DEATH(std::ignore = calls.any("received"), "received: called while another call was under way");
    EXPECT_DEATH(std::ignore = calls.last("closed"), "closed: called while another call was under way");
}

}  // namespace
