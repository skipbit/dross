#include <dross/type/timestamp.h>
#include <dross/type/timezone.h>
#include <dross/type/value.h>

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <limits>
#include <ratio>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>

TEST(timestamp_test, text_converts_only_explicitly)
{
    static_assert(! std::is_convertible_v<const char*, dross::timestamp>);
    static_assert(! std::is_convertible_v<std::string, dross::timestamp>);

    EXPECT_EQ(dross::timestamp{ "1970-01-01T00:00:00Z" }, dross::timestamp{});
}

// Test static factory method
TEST(timestamp_test, now)
{
    auto now1 = dross::timestamp::now();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    auto now2 = dross::timestamp::now();

    EXPECT_LT(now1, now2);
    EXPECT_NE(now1, now2);
}

// Test default constructor (epoch)
TEST(timestamp_test, default_constructor)
{
    const dross::timestamp epoch;

    EXPECT_EQ(epoch.date().year(), 1970);
    EXPECT_EQ(epoch.date().month(), 1);
    EXPECT_EQ(epoch.date().day(), 1);
    EXPECT_EQ(epoch.time().hour(), 0);  // Default 00:00:00
    EXPECT_EQ(epoch.time().minute(), 0);
    EXPECT_EQ(epoch.time().second(), 0);
    EXPECT_TRUE(epoch.timezone().is_utc());  // Default UTC
}

// Test copy constructor
TEST(timestamp_test, copy_constructor)
{
    const dross::timestamp ts1(2024, 1, 21, 15, 30, 45, dross::timezone::offset(9));  // +09:00
    const dross::timestamp ts2(ts1);

    EXPECT_EQ(ts1, ts2);
    EXPECT_EQ(ts2.date().year(), 2024);
    EXPECT_EQ(ts2.date().month(), 1);
    EXPECT_EQ(ts2.date().day(), 21);
    EXPECT_EQ(ts2.time().hour(), 15);
    EXPECT_EQ(ts2.time().minute(), 30);
    EXPECT_EQ(ts2.time().second(), 45);
    EXPECT_EQ(ts2.timezone().offset().count(), 540);
}

// Test time_point constructor
TEST(timestamp_test, time_point_constructor)
{
    auto tp = std::chrono::system_clock::now();
    const dross::timestamp ts(tp);

    // Convert back and compare
    auto tp_back = static_cast<std::chrono::system_clock::time_point>(ts);
    EXPECT_EQ(tp, tp_back);
    EXPECT_TRUE(ts.timezone().is_utc());  // Default UTC timezone
}

// system_clock reaches outside the years 0 to 9999 only where its duration
// counts microseconds, so these skip where it counts nanoseconds.
namespace {

using time_point = std::chrono::system_clock::time_point;

bool clock_reaches(std::chrono::sys_seconds seconds)
{
    return (seconds >= std::chrono::floor<std::chrono::seconds>(time_point::min()))
           && (seconds <= std::chrono::floor<std::chrono::seconds>(time_point::max()));
}

constexpr std::chrono::sys_seconds kFirstSecond{ std::chrono::sys_days{ std::chrono::year{ 0 } / 1 / 1 } };
constexpr std::chrono::sys_seconds kEndSecond{ std::chrono::sys_days{ std::chrono::year{ 10000 } / 1 / 1 } };

}  // namespace

TEST(timestamp_test, from_time_point_reads_a_time_point_as_utc)
{
    const auto tp = std::chrono::system_clock::now();
    const auto ts = dross::timestamp::from_time_point(tp);

    ASSERT_TRUE(ts.has_value());
    EXPECT_EQ(static_cast<time_point>(*ts), tp);
    EXPECT_EQ(*ts, dross::timestamp(tp));
    EXPECT_TRUE(ts->timezone().is_utc());
}

TEST(timestamp_test, from_time_point_accepts_the_ends_of_the_years)
{
    if (! clock_reaches(kFirstSecond) || ! clock_reaches(kEndSecond)) {
        GTEST_SKIP() << "system_clock does not reach the years 0 to 9999";
    }
    const auto tick = time_point::duration{ 1 };
    const auto first = dross::timestamp::from_time_point(time_point(kFirstSecond));
    const auto last = dross::timestamp::from_time_point(time_point(kEndSecond) - tick);

    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(static_cast<std::string>(*first), "0000-01-01T00:00:00Z");
    ASSERT_TRUE(last.has_value());
    EXPECT_EQ(last->date().year(), 9999);
    EXPECT_EQ(last->time().second(), 59);
}

TEST(timestamp_test, from_time_point_rejects_what_is_outside_the_years)
{
    if (! clock_reaches(kFirstSecond) || ! clock_reaches(kEndSecond)) {
        GTEST_SKIP() << "system_clock does not reach the years 0 to 9999";
    }
    const auto tick = time_point::duration{ 1 };

    EXPECT_FALSE(dross::timestamp::from_time_point(time_point(kFirstSecond) - tick).has_value());
    EXPECT_FALSE(dross::timestamp::from_time_point(time_point(kEndSecond)).has_value());
    EXPECT_FALSE(dross::timestamp::from_time_point(time_point::min()).has_value());
    EXPECT_FALSE(dross::timestamp::from_time_point(time_point::max()).has_value());
}

// std::chrono::year holds 16 bits, so a year compared after conversion can wrap
// around to one inside the range: 2024 + 65600 wraps around to 2088.
TEST(timestamp_test, from_time_point_rejects_a_year_that_wraps_around_into_the_years)
{
    const std::chrono::sys_seconds far{ std::chrono::sys_days{ std::chrono::year{ 2024 } / 1 / 1 } + std::chrono::days{ 146097 * 164 } };
    if (! clock_reaches(far)) {
        GTEST_SKIP() << "system_clock does not reach that year";
    }

    EXPECT_FALSE(dross::timestamp::from_time_point(time_point(far)).has_value());
}

TEST(timestamp_test, time_point_constructor_results_in_the_nearer_end_outside_the_years)
{
    if (! clock_reaches(kFirstSecond) || ! clock_reaches(kEndSecond)) {
        GTEST_SKIP() << "system_clock does not reach the years 0 to 9999";
    }
    const auto tick = time_point::duration{ 1 };
    const std::string first = "0000-01-01T00:00:00Z";
    const std::string last = "9999-12-31T23:59:59.999999999Z";

    EXPECT_EQ(static_cast<std::string>(dross::timestamp(time_point(kFirstSecond) - tick)), first);
    EXPECT_EQ(static_cast<std::string>(dross::timestamp(time_point::min())), first);
    EXPECT_EQ(static_cast<std::string>(dross::timestamp(time_point(kEndSecond))), last);
    EXPECT_EQ(static_cast<std::string>(dross::timestamp(time_point::max())), last);
}

TEST(timestamp_test, time_point_constructor_keeps_a_limit_on_the_same_side)
{
    if (! clock_reaches(kFirstSecond) || ! clock_reaches(kEndSecond)) {
        GTEST_SKIP() << "system_clock does not reach the years 0 to 9999";
    }
    const auto now = dross::timestamp::now();
    const auto tick = time_point::duration{ 1 };

    EXPECT_GT(dross::timestamp(time_point::max()), now);
    EXPECT_LT(dross::timestamp(time_point::min()), now);
    EXPECT_GT(dross::timestamp(time_point::max()), dross::timestamp(time_point(kEndSecond) - tick));
}

// What the constructor gives reads back, and arithmetic accepts it.
TEST(timestamp_test, time_point_constructor_gives_a_usable_timestamp_outside_the_years)
{
    if (! clock_reaches(kEndSecond)) {
        GTEST_SKIP() << "system_clock does not reach past the year 9999";
    }
    const dross::timestamp ts(time_point::max());

    EXPECT_EQ(dross::timestamp(static_cast<std::string>(ts)), ts);
    EXPECT_EQ(ts + std::chrono::seconds(0), ts);
}

// As a time point this is in the year before the first, so it comes back as
// the first moment rather than as itself.
TEST(timestamp_test, an_offset_that_moves_a_timestamp_outside_the_years_comes_back_at_the_end)
{
    if (! clock_reaches(kFirstSecond)) {
        GTEST_SKIP() << "system_clock does not reach the year 0";
    }
    const dross::timestamp ts("0000-01-01T00:00:00+09:00");
    const auto tp = static_cast<time_point>(ts);

    EXPECT_FALSE(dross::timestamp::from_time_point(tp).has_value());
    EXPECT_EQ(static_cast<std::string>(dross::timestamp(tp)), "0000-01-01T00:00:00Z");
}

// Test component constructor without timezone
TEST(timestamp_test, component_constructor_without_timezone_is_utc)
{
    const dross::timestamp ts(2024, 12, 25, 10, 30, 45);

    EXPECT_EQ(ts.date().year(), 2024);
    EXPECT_EQ(ts.date().month(), 12);
    EXPECT_EQ(ts.date().day(), 25);
    // Time is always present (defaults to 00:00:00)
    EXPECT_EQ(ts.time().hour(), 10);
    EXPECT_EQ(ts.time().minute(), 30);
    EXPECT_EQ(ts.time().second(), 45);
    EXPECT_TRUE(ts.timezone().is_utc());  // Default UTC timezone
}

// Test component constructor with timezone
TEST(timestamp_test, component_constructor_with_timezone)
{
    const dross::timestamp ts(2024, 12, 25, 10, 30, 45, dross::timezone::offset(-5));  // -05:00

    EXPECT_EQ(ts.date().year(), 2024);
    EXPECT_EQ(ts.date().month(), 12);
    EXPECT_EQ(ts.date().day(), 25);
    // Time is always present (defaults to 00:00:00)
    EXPECT_EQ(ts.time().hour(), 10);
    EXPECT_EQ(ts.time().minute(), 30);
    EXPECT_EQ(ts.time().second(), 45);
    EXPECT_EQ(ts.timezone().offset().count(), -300);
}

// Test string constructor - offset timestamp
TEST(timestamp_test, string_constructor_offset_timestamp)
{
    const dross::timestamp ts("2024-01-21T15:30:00+09:00");

    EXPECT_EQ(ts.date().year(), 2024);
    EXPECT_EQ(ts.date().month(), 1);
    EXPECT_EQ(ts.date().day(), 21);
    // Time is always present (defaults to 00:00:00)
    EXPECT_EQ(ts.time().hour(), 15);
    EXPECT_EQ(ts.time().minute(), 30);
    EXPECT_EQ(ts.time().second(), 0);
    EXPECT_EQ(ts.timezone().offset().count(), 540);
}

// A negative offset under an hour keeps its sign
TEST(timestamp_test, string_constructor_negative_offset_under_an_hour)
{
    EXPECT_EQ(dross::timestamp("2024-01-21T15:30:00-00:30").timezone().offset().count(), -30);
    EXPECT_EQ(dross::timestamp("2024-01-21T15:30:00-00:01").timezone().offset().count(), -1);
    EXPECT_EQ(std::string(dross::timestamp("2024-01-21T15:30:00-00:30")), "2024-01-21T15:30:00-00:30");

    // Controls: an hour or more, and a positive offset under an hour
    EXPECT_EQ(dross::timestamp("2024-01-21T15:30:00-01:30").timezone().offset().count(), -90);
    EXPECT_EQ(dross::timestamp("2024-01-21T15:30:00+00:30").timezone().offset().count(), 30);

    // The ends of the accepted range are kept
    EXPECT_EQ(dross::timestamp("2024-01-21T15:30:00-12:00").timezone().offset().count(), -720);
    EXPECT_EQ(dross::timestamp("2024-01-21T15:30:00+14:00").timezone().offset().count(), 840);
}

// Test string constructor - UTC timestamp
TEST(timestamp_test, string_constructor_utc_timestamp)
{
    const dross::timestamp ts("2024-01-21T15:30:00Z");

    EXPECT_EQ(ts.date().year(), 2024);
    EXPECT_EQ(ts.date().month(), 1);
    EXPECT_EQ(ts.date().day(), 21);
    // Time is always present (defaults to 00:00:00)
    EXPECT_EQ(ts.time().hour(), 15);
    EXPECT_EQ(ts.time().minute(), 30);
    EXPECT_EQ(ts.time().second(), 0);
    EXPECT_EQ(ts.timezone().offset().count(), 0);
}

// Test string constructor - no offset
TEST(timestamp_test, string_constructor_without_offset_is_utc)
{
    const dross::timestamp ts("2024-01-21T15:30:00");

    EXPECT_EQ(ts.date().year(), 2024);
    EXPECT_EQ(ts.date().month(), 1);
    EXPECT_EQ(ts.date().day(), 21);
    // Time is always present (defaults to 00:00:00)
    EXPECT_EQ(ts.time().hour(), 15);
    EXPECT_EQ(ts.time().minute(), 30);
    EXPECT_EQ(ts.time().second(), 0);
    EXPECT_TRUE(ts.timezone().is_utc());  // Default UTC timezone
}

// Test string constructor - date only
TEST(timestamp_test, string_constructor_date_only)
{
    const dross::timestamp ts("2024-01-21");

    EXPECT_EQ(ts.date().year(), 2024);
    EXPECT_EQ(ts.date().month(), 1);
    EXPECT_EQ(ts.date().day(), 21);
    EXPECT_EQ(ts.time().hour(), 0);  // Date-only, defaults to 00:00:00
    EXPECT_EQ(ts.time().minute(), 0);
    EXPECT_EQ(ts.time().second(), 0);
    EXPECT_TRUE(ts.timezone().is_utc());  // Default UTC timezone
}

// Test const char* constructor
TEST(timestamp_test, cstring_constructor)
{
    const char* iso_str = "2024-06-15T12:00:00+02:00";
    const dross::timestamp ts(iso_str);

    EXPECT_EQ(ts.date().year(), 2024);
    EXPECT_EQ(ts.date().month(), 6);
    EXPECT_EQ(ts.date().day(), 15);
    // Time is always present (defaults to 00:00:00)
    EXPECT_EQ(ts.time().hour(), 12);
    EXPECT_EQ(ts.time().minute(), 0);
    EXPECT_EQ(ts.time().second(), 0);
    EXPECT_EQ(ts.timezone().offset().count(), 120);
}

// Test assignment operator
TEST(timestamp_test, assignment_operator)
{
    const dross::timestamp ts1(2024, 1, 21, 15, 30, 0);
    dross::timestamp ts2;

    ts2 = ts1;
    EXPECT_EQ(ts1, ts2);
    EXPECT_EQ(ts2.date().year(), 2024);
    EXPECT_EQ(ts2.date().month(), 1);
    EXPECT_EQ(ts2.date().day(), 21);
}

// Test comparison operators
TEST(timestamp_test, comparison_operators)
{
    const dross::timestamp ts1(2024, 1, 21, 15, 30, 0);
    const dross::timestamp ts2(2024, 1, 21, 15, 31, 0);  // 1 minute later
    const dross::timestamp ts3(2024, 1, 21, 15, 30, 0);  // Same as ts1

    // Test ordering
    EXPECT_LT(ts1, ts2);
    EXPECT_LE(ts1, ts2);
    EXPECT_LE(ts1, ts3);
    EXPECT_GT(ts2, ts1);
    EXPECT_GE(ts2, ts1);
    EXPECT_GE(ts3, ts1);

    // Test equality
    EXPECT_EQ(ts1, ts3);
    EXPECT_NE(ts1, ts2);
}

// Test duration arithmetic
TEST(timestamp_test, duration_arithmetic)
{
    const dross::timestamp base(2024, 1, 21, 12, 0, 0);

    // Add durations
    auto plus_hour = base + std::chrono::hours(1);
    EXPECT_EQ(plus_hour.time().hour(), 13);
    EXPECT_EQ(plus_hour.time().minute(), 0);

    auto plus_minutes = base + std::chrono::minutes(30);
    EXPECT_EQ(plus_minutes.time().hour(), 12);
    EXPECT_EQ(plus_minutes.time().minute(), 30);

    auto plus_day = base + std::chrono::hours(24);
    EXPECT_EQ(plus_day.date().day(), 22);
    EXPECT_EQ(plus_day.time().hour(), 12);

    // Subtract durations
    auto minus_hour = base - std::chrono::hours(1);
    EXPECT_EQ(minus_hour.time().hour(), 11);

    // Difference between timestamps
    const dross::timestamp later(2024, 1, 21, 14, 0, 0);  // 2 hours later
    auto diff = later - base;
    auto hours_diff = std::chrono::duration_cast<std::chrono::hours>(diff);
    EXPECT_EQ(hours_diff.count(), 2);
}

// Test string conversion operator
TEST(timestamp_test, string_conversion)
{
    const dross::timestamp ts(2024, 1, 21, 15, 30, 45, dross::timezone::offset(9));  // +09:00
    const std::string iso_str = ts;                                                  // Implicit conversion

    // Should produce ISO 8601 format
    EXPECT_EQ(iso_str, "2024-01-21T15:30:45+09:00");
}

// Test formatting
TEST(timestamp_test, formatting)
{
    const dross::timestamp ts(2024, 1, 21, 15, 30, 45, dross::timezone::offset(9));  // +09:00

    // ISO 8601 format (default)
    EXPECT_EQ(ts.format(), "2024-01-21T15:30:45+09:00");
    EXPECT_EQ(ts.format(dross::timestamp::format_type::iso8601), "2024-01-21T15:30:45+09:00");
    EXPECT_EQ(ts.format(dross::timestamp::format_type::rfc3339), "2024-01-21T15:30:45+09:00");

    // Custom format
    EXPECT_EQ(ts.format("%Y-%m-%d"), "2024-01-21");
    EXPECT_EQ(ts.format("%H:%M:%S"), "15:30:45");
    EXPECT_EQ(ts.format("%Y-%m-%d %H:%M"), "2024-01-21 15:30");
}

// %Y and %F write the year in four digits, as the ISO 8601 form does.
TEST(timestamp_test, custom_format_pads_the_year_to_four_digits)
{
    const dross::timestamp year_0("0000-06-01T00:00:00Z");
    const dross::timestamp year_12("0012-01-01T00:00:00Z");
    const dross::timestamp year_999("0999-06-01T12:00:00+09:00");

    EXPECT_EQ(year_0.format("%Y"), "0000");
    EXPECT_EQ(year_12.format("%Y"), "0012");
    EXPECT_EQ(year_999.format("%Y"), "0999");
    EXPECT_EQ(year_0.format("%F"), "0000-06-01");
    EXPECT_EQ(year_12.format("%F"), "0012-01-01");
    EXPECT_EQ(year_999.format("%F %H:%M"), "0999-06-01 12:00");
    EXPECT_EQ(year_999.format("%Y-%m-%d"), year_999.format("%F"));
    EXPECT_EQ(year_999.format("%Y-%m-%d"), std::string(year_999).substr(0, 10));
}

// The operators keep a timestamp in the years 0 to 9999 that parsing
// accepts, so its string always reads back.
TEST(timestamp_test, arithmetic_operators_refuse_to_leave_the_years_0_to_9999)
{
    const dross::timestamp first("0000-01-01T00:00:00Z");
    const dross::timestamp last("9999-12-31T23:59:59Z");

    EXPECT_THROW(std::ignore = first - std::chrono::seconds(1), std::out_of_range);
    EXPECT_THROW(std::ignore = first - std::chrono::minutes(1), std::out_of_range);
    EXPECT_THROW(std::ignore = first - std::chrono::hours(1), std::out_of_range);
    EXPECT_THROW(std::ignore = last + std::chrono::seconds(1), std::out_of_range);
    EXPECT_THROW(std::ignore = last + std::chrono::minutes(1), std::out_of_range);
    EXPECT_THROW(std::ignore = last + std::chrono::hours(1), std::out_of_range);
    EXPECT_THROW(std::ignore = first + std::chrono::hours(-1), std::out_of_range);
    EXPECT_THROW(std::ignore = last - std::chrono::hours(-1), std::out_of_range);

    EXPECT_EQ(std::string(first - std::chrono::seconds(0)), "0000-01-01T00:00:00Z");
    EXPECT_EQ(std::string(last + std::chrono::seconds(0)), "9999-12-31T23:59:59Z");
}

// Far enough out, std::chrono::year wraps, and the result once compared on
// the wrong side of where it started.
TEST(timestamp_test, arithmetic_far_outside_the_years_0_to_9999_is_refused)
{
    const auto years = std::chrono::hours(24 * 366 * 22767);

    EXPECT_THROW(std::ignore = dross::timestamp("9999-12-31T23:00:00Z") + years, std::out_of_range);
    EXPECT_THROW(std::ignore = dross::timestamp("0000-01-01T00:00:00Z") - years, std::out_of_range);
}

TEST(timestamp_test, add_and_subtract_report_a_result_outside_the_years_0_to_9999)
{
    const dross::timestamp first("0000-01-01T00:00:00Z");
    const dross::timestamp last("9999-12-31T23:59:58.5Z");

    EXPECT_FALSE(first.subtract(std::chrono::seconds(1)).has_value());
    EXPECT_FALSE(first.add(std::chrono::seconds(-1)).has_value());
    EXPECT_FALSE(last.add(std::chrono::seconds(2)).has_value());
    EXPECT_FALSE(last.subtract(std::chrono::seconds(-2)).has_value());
    EXPECT_FALSE(last.add(std::chrono::hours(1)).has_value());

    const auto to_first = first.subtract(std::chrono::seconds(0));
    const auto to_last = last.add(std::chrono::seconds(1));
    ASSERT_TRUE(to_first.has_value());
    EXPECT_EQ(std::string(*to_first), "0000-01-01T00:00:00Z");
    ASSERT_TRUE(to_last.has_value());
    EXPECT_EQ(std::string(*to_last), "9999-12-31T23:59:59.5Z");
}

TEST(timestamp_test, add_and_subtract_match_the_operators_within_the_years_0_to_9999)
{
    const dross::timestamp base("2024-01-21T15:30:00+09:00");

    EXPECT_EQ(base.add(std::chrono::hours(2)), base + std::chrono::hours(2));
    EXPECT_EQ(base.subtract(std::chrono::minutes(90)), base - std::chrono::minutes(90));
    EXPECT_EQ(base.add(std::chrono::seconds(-30)), base - std::chrono::seconds(30));
    ASSERT_TRUE(base.add(std::chrono::hours(2)).has_value());
    EXPECT_EQ(base.add(std::chrono::hours(2))->timezone(), base.timezone());
}

TEST(timestamp_test, add_and_subtract_report_the_largest_durations_without_overflow)
{
    const dross::timestamp first("0000-01-01T00:00:00Z");
    const dross::timestamp last("9999-12-31T23:59:59Z");

    EXPECT_FALSE(first.add(std::chrono::seconds::max()).has_value());
    EXPECT_FALSE(last.add(std::chrono::seconds::max()).has_value());
    EXPECT_FALSE(first.add(std::chrono::seconds::min()).has_value());
    EXPECT_FALSE(first.subtract(std::chrono::seconds::max()).has_value());
    EXPECT_FALSE(last.subtract(std::chrono::seconds::min()).has_value());
}

// Minutes and hours with more seconds than std::chrono::seconds holds are
// refused before they are converted, so they cannot wrap into the range.
TEST(timestamp_test, operators_refuse_minutes_and_hours_beyond_the_seconds_range)
{
    const dross::timestamp base("2024-01-01T00:00:00Z");
    // 3600 times this wraps to -16 seconds in 64 bits.
    const std::chrono::hours wrapping(5124095576030431);

    EXPECT_THROW(std::ignore = base + std::chrono::hours::max(), std::out_of_range);
    EXPECT_THROW(std::ignore = base + std::chrono::hours::min(), std::out_of_range);
    EXPECT_THROW(std::ignore = base - std::chrono::hours::max(), std::out_of_range);
    EXPECT_THROW(std::ignore = base - std::chrono::hours::min(), std::out_of_range);
    EXPECT_THROW(std::ignore = base + wrapping, std::out_of_range);
    EXPECT_THROW(std::ignore = base - wrapping, std::out_of_range);
    EXPECT_THROW(std::ignore = base + std::chrono::minutes::max(), std::out_of_range);
    EXPECT_THROW(std::ignore = base + std::chrono::minutes::min(), std::out_of_range);
    EXPECT_THROW(std::ignore = base - std::chrono::minutes::max(), std::out_of_range);
    EXPECT_THROW(std::ignore = base - std::chrono::minutes::min(), std::out_of_range);
}

// The years are those of the timestamp's own offset, which its string writes.
TEST(timestamp_test, arithmetic_range_follows_the_timestamps_own_offset)
{
    const dross::timestamp west("9999-12-31T23:00:00-05:00");
    const dross::timestamp east("0000-01-01T01:00:00+09:00");

    EXPECT_EQ(std::string(west + std::chrono::minutes(59)), "9999-12-31T23:59:00-05:00");
    EXPECT_THROW(std::ignore = west + std::chrono::hours(1), std::out_of_range);
    EXPECT_EQ(std::string(east - std::chrono::hours(1)), "0000-01-01T00:00:00+09:00");
    EXPECT_THROW(std::ignore = east - std::chrono::hours(2), std::out_of_range);
}

TEST(timestamp_test, custom_format_keeps_a_literal_percent_before_y)
{
    const dross::timestamp ts("0999-06-01T00:00:00Z");

    EXPECT_EQ(ts.format("%%Y"), "%Y");
    EXPECT_EQ(ts.format("%%F"), "%F");
    EXPECT_EQ(ts.format("%%%Y"), "%0999");
    EXPECT_EQ(ts.format("year %Y, %Y"), "year 0999, 0999");
}

// A custom format reads the time into a std::tm of its own, so two threads
// formatting different timestamps each get their own text.
TEST(timestamp_test, custom_formatting_from_two_threads)
{
    const dross::timestamp first(2024, 1, 21, 15, 30, 0);
    const dross::timestamp second(1990, 12, 25, 1, 2, 3);
    constexpr int kRounds = 20000;
    std::atomic<int> wrong{ 0 };

    const auto format_repeatedly = [&wrong](const dross::timestamp& ts, const std::string& expected) {
        for (int i = 0; i < kRounds; ++i) {
            if (ts.format("%Y-%m-%d %H:%M:%S") != expected) {
                ++wrong;
            }
        }
    };

    std::thread one(format_repeatedly, std::cref(first), "2024-01-21 15:30:00");
    std::thread two(format_repeatedly, std::cref(second), "1990-12-25 01:02:03");
    one.join();
    two.join();

    EXPECT_EQ(wrong.load(), 0);
}

// Test formatting without timezone
TEST(timestamp_test, formatting_no_timezone)
{
    const dross::timestamp ts(2024, 1, 21, 15, 30, 45);  // No timezone

    const std::string iso_str = ts.format();
    // Default UTC timezone should show Z suffix
    EXPECT_EQ(iso_str, "2024-01-21T15:30:45Z");
}

// Test dross::value integration
TEST(timestamp_test, value_integration)
{
    const dross::timestamp ts(2024, 1, 21, 15, 30, 0);
    const dross::value v(ts);

    // Type checking
    EXPECT_TRUE(v.is<dross::timestamp>());
    EXPECT_FALSE(v.is<dross::string>());
    EXPECT_FALSE(v.is<dross::number>());

    // Casting back
    const auto ts_back = v.as<dross::timestamp>().value();
    EXPECT_EQ(ts, ts_back);
    EXPECT_EQ(ts_back.date().year(), 2024);
    EXPECT_EQ(ts_back.date().month(), 1);
    EXPECT_EQ(ts_back.date().day(), 21);
}

// Test dross::value assignment
TEST(timestamp_test, value_assignment)
{
    const dross::timestamp ts(2024, 1, 21, 15, 30, 0);
    dross::value v;

    v = ts;
    EXPECT_TRUE(v.is<dross::timestamp>());
    EXPECT_EQ(v.as<dross::timestamp>(), ts);
}

// Test edge cases
TEST(timestamp_test, edge_cases)
{
    // Invalid string should result in epoch
    const dross::timestamp invalid("invalid-date-string");
    EXPECT_EQ(invalid.date().year(), 1970);

    // Leap year
    const dross::timestamp leap_day(2024, 2, 29, 12, 0, 0);
    EXPECT_EQ(leap_day.date().year(), 2024);
    EXPECT_EQ(leap_day.date().month(), 2);
    EXPECT_EQ(leap_day.date().day(), 29);

    // End of year
    const dross::timestamp new_year(2023, 12, 31, 23, 59, 59);
    auto next_second = new_year + std::chrono::seconds(1);
    EXPECT_EQ(next_second.date().year(), 2024);
    EXPECT_EQ(next_second.date().month(), 1);
    EXPECT_EQ(next_second.date().day(), 1);
    EXPECT_EQ(next_second.time().hour(), 0);
    EXPECT_EQ(next_second.time().minute(), 0);
    EXPECT_EQ(next_second.time().second(), 0);
}

// Test timezone preservation in arithmetic
TEST(timestamp_test, timezone_preservation_in_arithmetic)
{
    const dross::timestamp ts(2024, 1, 21, 15, 30, 0, dross::timezone::offset(9));  // +09:00

    auto plus_hour = ts + std::chrono::hours(1);
    EXPECT_EQ(plus_hour.timezone().offset().count(), 540);
    EXPECT_EQ(plus_hour.time().hour(), 16);

    auto minus_day = ts - std::chrono::hours(24);
    EXPECT_EQ(minus_day.timezone().offset().count(), 540);
    EXPECT_EQ(minus_day.date().day(), 20);
}

// Test date-only constructor
TEST(timestamp_test, date_only_constructor)
{
    auto birthday = dross::timestamp(1990, 12, 25);

    EXPECT_EQ(birthday.date().year(), 1990);
    EXPECT_EQ(birthday.date().month(), 12);
    EXPECT_EQ(birthday.date().day(), 25);
    EXPECT_EQ(birthday.time().hour(), 0);  // Date-only timestamps default to 00:00:00
    EXPECT_EQ(birthday.time().minute(), 0);
    EXPECT_EQ(birthday.time().second(), 0);
    EXPECT_TRUE(birthday.timezone().is_utc());  // Default UTC timezone
}

// Test date-only constructor with timezone
TEST(timestamp_test, date_only_constructor_with_timezone)
{
    auto event = dross::timestamp(2024, 7, 4, 0, 0, 0, dross::timezone::offset(-5));

    EXPECT_EQ(event.date().year(), 2024);
    EXPECT_EQ(event.date().month(), 7);
    EXPECT_EQ(event.date().day(), 4);
    EXPECT_EQ(event.time().hour(), 0);  // Date-only timestamps default to 00:00:00
    EXPECT_EQ(event.time().minute(), 0);
    EXPECT_EQ(event.time().second(), 0);
    EXPECT_EQ(event.timezone().offset().count(), -300);
}

// Test date component access
TEST(timestamp_test, date_component_access)
{
    const dross::timestamp ts(2024, 1, 21, 15, 30, 0);
    const auto& date_ref = ts.date();

    EXPECT_EQ(date_ref.year(), 2024);
    EXPECT_EQ(date_ref.month(), 1);
    EXPECT_EQ(date_ref.day(), 21);

    // Test date string conversion
    const std::string date_str = date_ref;
    EXPECT_EQ(date_str, "2024-01-21");
}

// Test time component access
TEST(timestamp_test, time_component_access)
{
    const dross::timestamp ts(2024, 1, 21, 15, 30, 45);
    const auto& time_ref = ts.time();

    EXPECT_EQ(time_ref.hour(), 15);
    EXPECT_EQ(time_ref.minute(), 30);
    EXPECT_EQ(time_ref.second(), 45);
    EXPECT_EQ(time_ref.total_seconds(), 15 * 3600 + 30 * 60 + 45);

    // Test time string conversion
    const std::string time_str = time_ref;
    EXPECT_EQ(time_str, "15:30:45");
}

TEST(timestamp_test, from_string_rejects_what_it_cannot_represent)
{
    const auto inputs = std::to_array<const char*>({
        "garbage",
        "",
        "15:30:00",
        "2024-13-01",
        "2024-00-01",
        "2024-01-32",
        "2023-02-29",
        "2024-04-31",
        "2024-01-21T24:00:00Z",
        "2024-01-21T15:60:00Z",
        "2024-01-21T15:30:60Z",
        "2024-13-45T99:99:99Z",
        "2024-01-21T15:30:00+24:00",
        "2024-01-21T15:30:00+09:60",
    });
    for (const char* s : inputs) {
        EXPECT_FALSE(dross::timestamp::from_string(s).has_value()) << s;
        EXPECT_EQ(dross::timestamp(s), dross::timestamp()) << s;
    }
}

TEST(timestamp_test, from_string_reads_a_fraction_of_any_length)
{
    const auto ts = dross::timestamp::from_string("2024-01-21T15:30:00.123456789" + std::string(1'000'000, '7') + "+09:00");
    ASSERT_TRUE(ts.has_value());
    EXPECT_EQ(ts->format(dross::timestamp::format_type::rfc3339), "2024-01-21T15:30:00.123456789+09:00");
    EXPECT_FALSE(dross::timestamp::from_string("2024-01-21T15:30:00." + std::string(1'000'000, '7') + "x").has_value());
}

TEST(timestamp_test, from_string_rejects_what_is_near_a_form_it_reads)
{
    for (const char* text : { "", "2024-01-21T", "2024-01-21T15:30", "2024-01-21T15:30:00.", "2024-01-21T15:30:00.Z", "2024-01-21Z", "2024-01-21t15:30:00Z", "2024-01-21T15:30:00z", "2024-01-21T15:30:00+9:00", "2024-01-21T15:30:00+0900", "2024-01-21T15:30:00 09:00", "2024-01-21T15:30:00Z ", " 2024-01-21", "+024-01-21", "2024-1-21" }) {
        EXPECT_FALSE(dross::timestamp::from_string(text).has_value()) << text;
    }
}

TEST(timestamp_test, from_string_keeps_every_offset_rfc3339_allows)
{
    for (const char* s : { "2024-01-21T15:30:00+14:30", "2024-01-21T15:30:00-13:00", "2024-01-21T15:30:00+23:59" }) {
        auto ts = dross::timestamp::from_string(s);
        ASSERT_TRUE(ts.has_value()) << s;
        EXPECT_EQ(std::string(*ts), s);
    }
}

TEST(timestamp_test, from_string_accepts_valid_input)
{
    auto ts = dross::timestamp::from_string("2024-02-29T23:59:59-05:30");
    ASSERT_TRUE(ts.has_value());
    EXPECT_EQ(std::string(*ts), "2024-02-29T23:59:59-05:30");

    auto date = dross::timestamp::from_string("0000-01-01");
    ASSERT_TRUE(date.has_value());
    EXPECT_EQ(date->date().year(), 0);
}

TEST(timestamp_test, from_components_rejects_values_out_of_range)
{
    EXPECT_FALSE(dross::timestamp::from_components(-1, 1, 1).has_value());
    EXPECT_FALSE(dross::timestamp::from_components(10000, 1, 1).has_value());
    EXPECT_FALSE(dross::timestamp::from_components(2024, 0, 1).has_value());
    EXPECT_FALSE(dross::timestamp::from_components(2024, 13, 1).has_value());
    EXPECT_FALSE(dross::timestamp::from_components(2024, 1, 0).has_value());
    EXPECT_FALSE(dross::timestamp::from_components(2023, 2, 29).has_value());
    EXPECT_FALSE(dross::timestamp::from_components(2024, 1, 21, 24).has_value());
    EXPECT_FALSE(dross::timestamp::from_components(2024, 1, 21, -1).has_value());
    EXPECT_FALSE(dross::timestamp::from_components(2024, 1, 21, 15, 60).has_value());
    EXPECT_FALSE(dross::timestamp::from_components(2024, 1, 21, 15, 30, 60).has_value());

    EXPECT_EQ(dross::timestamp(2024, 13, 45, 99, 99, 99), dross::timestamp());
    EXPECT_EQ(dross::timestamp(2023, 2, 29, 0, 0, 0, dross::timezone::offset(9)), dross::timestamp());
}

TEST(timestamp_test, from_components_accepts_valid_values)
{
    auto ts = dross::timestamp::from_components(2024, 2, 29, 23, 59, 59, dross::timezone::offset(9));
    ASSERT_TRUE(ts.has_value());
    EXPECT_EQ(std::string(*ts), "2024-02-29T23:59:59+09:00");

    const auto date = dross::timestamp::from_components(2024, 1, 21);
    ASSERT_TRUE(date.has_value());
    EXPECT_EQ(date->timezone(), dross::timezone::utc());
}

TEST(timestamp_test, arithmetic_holds_far_from_1970)
{
    const dross::timestamp ref("2024-01-01T00:00:00Z");
    for (const char* s : { "2262-04-11T23:47:17Z", "2300-01-01T00:00:00Z", "9999-12-31T23:59:59+09:00" }) {
        const dross::timestamp ts(s);
        EXPECT_GT(ts, ref) << s;
        EXPECT_EQ(ts - std::chrono::hours(1) + std::chrono::hours(1), ts) << s;
    }
    for (const char* s : { "1677-09-21T00:12:43Z", "1600-01-01T00:00:00Z", "0000-01-01T00:00:00-09:00" }) {
        const dross::timestamp ts(s);
        EXPECT_LT(ts, ref) << s;
        EXPECT_EQ(ts + std::chrono::hours(1) - std::chrono::hours(1), ts) << s;
    }

    EXPECT_EQ(dross::timestamp("2300-01-01T09:00:00+09:00"), dross::timestamp("2300-01-01T00:00:00Z"));
    EXPECT_EQ(std::string(dross::timestamp("2300-01-01T00:00:00Z") + std::chrono::hours(1)), "2300-01-01T01:00:00Z");
    EXPECT_EQ(std::string(dross::timestamp("9999-12-31T23:00:00Z") + std::chrono::minutes(59)), "9999-12-31T23:59:00Z");
    EXPECT_EQ(std::string(dross::timestamp("1600-03-01T00:30:00Z") - std::chrono::hours(1)), "1600-02-29T23:30:00Z");
    EXPECT_EQ(dross::timestamp("9999-12-31T23:59:59Z").format("%Y-%m-%d %H:%M:%S"), "9999-12-31 23:59:59");
}

TEST(timestamp_test, fractional_seconds_are_kept)
{
    const dross::timestamp with("2024-01-21T15:30:00.75Z");
    EXPECT_EQ(std::string(with), "2024-01-21T15:30:00.75Z");
    EXPECT_NE(with, dross::timestamp("2024-01-21T15:30:00Z"));
    EXPECT_EQ(with - dross::timestamp("2024-01-21T15:30:00Z"), std::chrono::milliseconds(750));

    EXPECT_EQ(std::string(dross::timestamp("2024-01-21T15:30:00.000000001+09:00")), "2024-01-21T15:30:00.000000001+09:00");
    EXPECT_EQ(std::string(dross::timestamp("2024-01-21T15:30:00.1234567899Z")), "2024-01-21T15:30:00.123456789Z");
    EXPECT_EQ(std::string(dross::timestamp("2024-01-21T15:30:00.000Z")), "2024-01-21T15:30:00Z");
    EXPECT_EQ(std::string(dross::timestamp("2024-01-21T23:59:59.5Z") + std::chrono::seconds(2)), "2024-01-22T00:00:01.5Z");

    const dross::timestamp now{ std::chrono::system_clock::now() };
    EXPECT_EQ(dross::timestamp(std::string(now)), now);
}

TEST(timestamp_test, midnight_utc_is_written_in_full)
{
    EXPECT_EQ(std::string(dross::timestamp("2024-01-21T00:00:00Z")), "2024-01-21T00:00:00Z");
    EXPECT_EQ(std::string(dross::timestamp("2024-01-21")), "2024-01-21T00:00:00Z");
    EXPECT_EQ(std::string(dross::timestamp("2024-01-21T23:59:59.5Z") + std::chrono::seconds(1)), "2024-01-22T00:00:00.5Z");
}

TEST(timestamp_test, moving_cannot_throw)
{
    EXPECT_TRUE(std::is_nothrow_move_constructible_v<dross::timestamp>);
    EXPECT_TRUE(std::is_nothrow_move_assignable_v<dross::timestamp>);
    EXPECT_TRUE(std::is_nothrow_move_constructible_v<dross::timestamp::date_part>);
    EXPECT_TRUE(std::is_nothrow_move_assignable_v<dross::timestamp::date_part>);
    EXPECT_TRUE(std::is_nothrow_move_constructible_v<dross::timestamp::time_part>);
    EXPECT_TRUE(std::is_nothrow_move_assignable_v<dross::timestamp::time_part>);
    EXPECT_TRUE(std::is_nothrow_move_constructible_v<dross::timezone>);
    EXPECT_TRUE(std::is_nothrow_move_assignable_v<dross::timezone>);
}

TEST(timestamp_test, a_timestamp_stays_usable_after_being_moved_from)
{
    const std::string text = "2024-01-21T15:30:00.5+09:00";
    dross::timestamp source(text);

    const dross::timestamp target(std::move(source));
    EXPECT_EQ(std::string(target), text);
    EXPECT_EQ(std::string(source), text);
    EXPECT_EQ(source, target);

    dross::timestamp assigned;
    assigned = std::move(source);
    EXPECT_EQ(std::string(assigned), text);
    EXPECT_EQ(std::string(source), text);
}

TEST(timestamp_test, parts_compare_by_their_values)
{
    const dross::timestamp earlier("2024-01-21T15:30:00Z");
    const dross::timestamp later("2024-02-01T16:00:00Z");

    EXPECT_LT(earlier.date(), later.date());
    EXPECT_GT(later.date(), earlier.date());
    EXPECT_EQ(earlier.date(), dross::timestamp("2024-01-21T00:00:00Z").date());
    EXPECT_NE(earlier.date(), later.date());

    EXPECT_LT(earlier.time(), later.time());
    EXPECT_GT(later.time(), earlier.time());
    EXPECT_EQ(earlier.time(), dross::timestamp("2020-01-01T15:30:00Z").time());
    EXPECT_NE(earlier.time(), later.time());
    EXPECT_NE(earlier.time(), dross::timestamp("2024-01-21T15:30:01Z").time());
    EXPECT_NE(earlier.time(), dross::timestamp("2024-01-21T15:30:00.5Z").time());
}

TEST(timestamp_test, the_ends_of_the_clock_convert_without_overflow)
{
    using clock = std::chrono::system_clock;
    const auto earliest = dross::timestamp::from_time_point(clock::time_point::min());
    const auto latest = dross::timestamp::from_time_point(clock::time_point::max());
    if (! earliest || ! latest) {
        GTEST_SKIP() << "the clock reaches past the years 0 to 9999";
    }

    EXPECT_EQ(static_cast<clock::time_point>(*earliest), clock::time_point::min());
    EXPECT_EQ(static_cast<clock::time_point>(*latest), clock::time_point::max());

    const dross::timestamp epoch;
    EXPECT_EQ(*earliest - epoch, clock::time_point::min().time_since_epoch());
    EXPECT_EQ(*latest - epoch, clock::time_point::max().time_since_epoch());
}

TEST(timestamp_test, a_difference_near_the_limit_of_the_clock_is_exact)
{
    using clock = std::chrono::system_clock;
    const auto whole = std::chrono::floor<std::chrono::seconds>(clock::time_point::max());
    const auto later = dross::timestamp::from_time_point(whole);
    if (! later) {
        GTEST_SKIP() << "the clock reaches past the years 0 to 9999";
    }

    const dross::timestamp before_epoch{ clock::time_point{} - std::chrono::milliseconds(100) };
    EXPECT_EQ(*later - before_epoch, whole.time_since_epoch() + std::chrono::milliseconds(100));
    EXPECT_EQ(before_epoch - *later, -(whole.time_since_epoch() + std::chrono::milliseconds(100)));
}

// Where the clock counts nanoseconds, these convert exactly. Where it counts
// microseconds, the next tick down is the expected one on both sides of 1970.
TEST(timestamp_test, converting_to_a_time_point_rounds_down)
{
    using clock = std::chrono::system_clock;
    constexpr bool kNanoseconds = std::ratio_equal_v<clock::period, std::nano>;
    constexpr bool kMicroseconds = std::ratio_equal_v<clock::period, std::micro>;
    if (! kNanoseconds && ! kMicroseconds) {
        GTEST_SKIP() << "the clock counts neither nanoseconds nor microseconds";
    }

    struct sample {
        const char* text;
        const char* on_microseconds;
    };
    const auto cases = std::to_array<sample>({
        { "1969-12-31T23:59:59.999999999Z", "1969-12-31T23:59:59.999999Z" },
        { "1969-12-31T23:59:59.000000001Z", "1969-12-31T23:59:59Z" },
        { "1900-01-01T00:00:00.1234567Z", "1900-01-01T00:00:00.123456Z" },
        { "2024-01-01T00:00:00.1234567Z", "2024-01-01T00:00:00.123456Z" },
    });
    for (const auto& c : cases) {
        const dross::timestamp original{ c.text };
        const dross::timestamp converted{ static_cast<clock::time_point>(original) };
        EXPECT_EQ(std::string(converted), kMicroseconds ? c.on_microseconds : c.text);
    }
}

// A difference rounds toward zero, so swapping the two only changes its sign.
TEST(timestamp_test, a_difference_rounds_toward_zero)
{
    using clock = std::chrono::system_clock;
    constexpr bool kNanoseconds = std::ratio_equal_v<clock::period, std::nano>;
    constexpr bool kMicroseconds = std::ratio_equal_v<clock::period, std::micro>;
    if (! kNanoseconds && ! kMicroseconds) {
        GTEST_SKIP() << "the clock counts neither nanoseconds nor microseconds";
    }

    struct sample {
        const char* later;
        const char* earlier;
        long long on_nanoseconds;
        long long on_microseconds;
    };
    const auto cases = std::to_array<sample>({
        { "2024-01-21T15:30:01.0000000Z", "2024-01-21T15:30:00.0000005Z", 999999500, 999999 },
        { "2024-01-21T15:30:01.0000015Z", "2024-01-21T15:30:00.0000000Z", 1000001500, 1000001 },
        { "2024-01-21T15:30:00.0000015Z", "2024-01-21T15:30:00.0000000Z", 1500, 1 },
        { "2024-01-21T15:30:00.0000025Z", "2024-01-21T15:30:00.0000010Z", 1500, 1 },
        { "2024-01-21T15:30:00.0000000Z", "2024-01-21T15:29:59.9999995Z", 500, 0 },
        { "1969-12-31T23:59:59.0000000Z", "1969-12-31T23:59:58.0000005Z", 999999500, 999999 },
        { "1970-01-01T00:00:00.0000005Z", "1969-12-31T23:59:59.9999995Z", 1000, 1 },
        { "1970-01-01T00:00:00.0000000Z", "1969-12-31T23:59:59.9999995Z", 500, 0 },
    });
    for (const auto& c : cases) {
        SCOPED_TRACE(c.later);
        const dross::timestamp later{ c.later };
        const dross::timestamp earlier{ c.earlier };
        const clock::duration expected{ kMicroseconds ? c.on_microseconds : c.on_nanoseconds };
        EXPECT_EQ(later - earlier, expected);
        EXPECT_EQ(earlier - later, -expected);
    }
}

namespace {

// Where system_clock counts nanoseconds in 64 bits, it reaches from the first
// to the last of these, and the others are a nanosecond outside it.
bool clock_counts_nanoseconds_in_64_bits()
{
    using clock = std::chrono::system_clock;
    return std::ratio_equal_v<clock::period, std::nano> && (std::numeric_limits<clock::rep>::digits == 63);
}

dross::timestamp clock_first()
{
    return dross::timestamp{ "1677-09-21T00:12:43.145224192Z" };
}

dross::timestamp clock_last()
{
    return dross::timestamp{ "2262-04-11T23:47:16.854775807Z" };
}

dross::timestamp before_clock_first()
{
    return dross::timestamp{ "1677-09-21T00:12:43.145224191Z" };
}

dross::timestamp after_clock_last()
{
    return dross::timestamp{ "2262-04-11T23:47:16.854775808Z" };
}

}  // namespace

TEST(timestamp_test, the_conversion_and_the_difference_do_not_throw)
{
    const dross::timestamp ts;

    static_assert(noexcept(ts.to_time_point()));
    static_assert(noexcept(static_cast<std::chrono::system_clock::time_point>(ts)));
    static_assert(noexcept(ts.duration_since(ts)));
    static_assert(noexcept(ts - ts));
}

TEST(timestamp_test, building_from_a_time_point_does_not_throw)
{
    const std::chrono::system_clock::time_point tp;

    static_assert(noexcept(dross::timestamp::from_time_point(tp)));
    static_assert(std::is_nothrow_constructible_v<dross::timestamp, std::chrono::system_clock::time_point>);
}

TEST(timestamp_test, to_time_point_gives_what_the_conversion_gives)
{
    const auto ts = dross::timestamp::now();

    ASSERT_TRUE(ts.to_time_point().has_value());
    EXPECT_EQ(*ts.to_time_point(), static_cast<std::chrono::system_clock::time_point>(ts));
}

TEST(timestamp_test, to_time_point_reaches_the_ends_of_the_clock)
{
    using clock = std::chrono::system_clock;
    if (! clock_counts_nanoseconds_in_64_bits()) {
        GTEST_SKIP() << "the clock does not count nanoseconds in 64 bits";
    }

    EXPECT_EQ(clock_first().to_time_point(), clock::time_point::min());
    EXPECT_EQ(clock_last().to_time_point(), clock::time_point::max());
    EXPECT_EQ(dross::timestamp("2262-04-12T08:47:16.854775807+09:00").to_time_point(), clock::time_point::max());
}

TEST(timestamp_test, to_time_point_rejects_what_is_outside_the_clock)
{
    if (! clock_counts_nanoseconds_in_64_bits()) {
        GTEST_SKIP() << "the clock does not count nanoseconds in 64 bits";
    }

    EXPECT_FALSE(before_clock_first().to_time_point().has_value());
    EXPECT_FALSE(after_clock_last().to_time_point().has_value());
    EXPECT_FALSE(dross::timestamp("2262-04-12T08:47:16.854775808+09:00").to_time_point().has_value());
    EXPECT_FALSE(dross::timestamp("1000-01-01T00:00:00Z").to_time_point().has_value());
    EXPECT_FALSE(dross::timestamp("0000-01-01T00:00:00Z").to_time_point().has_value());
    EXPECT_FALSE(dross::timestamp("9999-12-31T23:59:59.999999999Z").to_time_point().has_value());
}

TEST(timestamp_test, converting_outside_the_clock_results_in_the_nearer_end)
{
    using clock = std::chrono::system_clock;
    if (! clock_counts_nanoseconds_in_64_bits()) {
        GTEST_SKIP() << "the clock does not count nanoseconds in 64 bits";
    }

    EXPECT_EQ(static_cast<clock::time_point>(before_clock_first()), clock::time_point::min());
    EXPECT_EQ(static_cast<clock::time_point>(dross::timestamp("0000-01-01T00:00:00Z")), clock::time_point::min());
    EXPECT_EQ(static_cast<clock::time_point>(after_clock_last()), clock::time_point::max());
    EXPECT_EQ(static_cast<clock::time_point>(dross::timestamp("9999-12-31T23:59:59.999999999Z")), clock::time_point::max());
}

TEST(timestamp_test, to_time_point_holds_the_years_where_the_clock_reaches_them)
{
    if (! clock_reaches(kFirstSecond) || ! clock_reaches(kEndSecond)) {
        GTEST_SKIP() << "system_clock does not reach the years 0 to 9999";
    }
    const auto tick = time_point::duration{ 1 };

    EXPECT_EQ(dross::timestamp("0000-01-01T00:00:00Z").to_time_point(), time_point(kFirstSecond));
    EXPECT_EQ(dross::timestamp("9999-12-31T23:59:59.999999999Z").to_time_point(), time_point(kEndSecond) - tick);
}

TEST(timestamp_test, duration_since_reaches_the_ends_of_the_duration)
{
    using clock = std::chrono::system_clock;
    if (! clock_counts_nanoseconds_in_64_bits()) {
        GTEST_SKIP() << "the clock does not count nanoseconds in 64 bits";
    }
    const dross::timestamp epoch;

    EXPECT_EQ(clock_last().duration_since(epoch), clock::duration::max());
    EXPECT_EQ(clock_first().duration_since(epoch), clock::duration::min());
    EXPECT_EQ(dross::timestamp("2262-04-12T00:47:16.854775807Z").duration_since(dross::timestamp("1970-01-01T01:00:00Z")),
              clock::duration::max());
    // The fractions have opposite signs to the seconds here.
    EXPECT_EQ(dross::timestamp("2262-04-11T23:47:17Z").duration_since(dross::timestamp("1970-01-01T00:00:00.145224193Z")),
              clock::duration::max());
}

TEST(timestamp_test, duration_since_rejects_what_the_duration_cannot_hold)
{
    if (! clock_counts_nanoseconds_in_64_bits()) {
        GTEST_SKIP() << "the clock does not count nanoseconds in 64 bits";
    }
    const dross::timestamp epoch;

    EXPECT_FALSE(after_clock_last().duration_since(epoch).has_value());
    EXPECT_FALSE(before_clock_first().duration_since(epoch).has_value());
    EXPECT_FALSE(dross::timestamp("2262-04-12T00:47:16.854775808Z").duration_since(dross::timestamp("1970-01-01T01:00:00Z")).has_value());
    EXPECT_FALSE(dross::timestamp("2262-04-11T23:47:17Z").duration_since(dross::timestamp("1970-01-01T00:00:00.145224192Z")).has_value());
}

TEST(timestamp_test, a_difference_the_duration_cannot_hold_results_in_the_nearer_end)
{
    using clock = std::chrono::system_clock;
    if (! clock_counts_nanoseconds_in_64_bits()) {
        GTEST_SKIP() << "the clock does not count nanoseconds in 64 bits";
    }
    const dross::timestamp epoch;

    EXPECT_EQ(after_clock_last() - epoch, clock::duration::max());
    EXPECT_EQ(epoch - after_clock_last(), clock::duration::min());
    EXPECT_EQ(before_clock_first() - epoch, clock::duration::min());
    EXPECT_EQ(epoch - before_clock_first(), clock::duration::max());
}

// From the first moment of the year 0 to the last of the year 9999.
TEST(timestamp_test, a_difference_across_all_the_years)
{
    using clock = std::chrono::system_clock;
    const dross::timestamp first{ "0000-01-01T00:00:00Z" };
    const dross::timestamp last{ "9999-12-31T23:59:59.999999999Z" };

    if (clock_counts_nanoseconds_in_64_bits()) {
        EXPECT_FALSE(last.duration_since(first).has_value());
        EXPECT_FALSE(first.duration_since(last).has_value());
        EXPECT_EQ(last - first, clock::duration::max());
        EXPECT_EQ(first - last, clock::duration::min());
    } else if (std::ratio_equal_v<clock::period, std::micro>) {
        const std::chrono::microseconds expected{ 315569519999999999 };
        EXPECT_EQ(last.duration_since(first), expected);
        EXPECT_EQ(first.duration_since(last), -expected);
        EXPECT_EQ(last - first, expected);
        EXPECT_EQ(first - last, -expected);
    } else {
        GTEST_SKIP() << "the clock counts neither nanoseconds in 64 bits nor microseconds";
    }
}

TEST(timestamp_test, a_time_point_with_a_fraction_before_the_epoch_is_written_correctly)
{
    const std::chrono::system_clock::time_point tp = std::chrono::system_clock::time_point{} - std::chrono::milliseconds(100);
    const dross::timestamp before_epoch(tp);
    EXPECT_EQ(std::string(before_epoch), "1969-12-31T23:59:59.9Z");
    EXPECT_EQ(static_cast<std::chrono::system_clock::time_point>(before_epoch), tp);
}
