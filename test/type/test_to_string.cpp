#include "dross/type.h"
#include "dross/type/boolean.h"
#include "dross/type/data.h"
#include "dross/type/number.h"
#include "dross/type/string.h"
#include "dross/type/timestamp.h"
#include "dross/type/timezone.h"

#include <gtest/gtest.h>

#include <sstream>
#include <string>

// =============================================================================
// STL-style to_string Function Tests
// =============================================================================

TEST(to_string_test, boolean_conversion)
{
    using dross::to_string;

    const dross::boolean b_true{ true };
    const dross::boolean b_false{ false };

    EXPECT_EQ(to_string(b_true), "true");
    EXPECT_EQ(to_string(b_false), "false");
}

TEST(to_string_test, number_conversion)
{
    using dross::to_string;

    const dross::number n1{ 42 };
    const dross::number n2{ 12.3456 };
    const dross::number n3{ "999999999999999999999999999999" };

    EXPECT_EQ(to_string(n1), "42");
    EXPECT_EQ(to_string(n2), "12.3456");
    EXPECT_EQ(to_string(n3), "999999999999999999999999999999");
}

TEST(to_string_test, string_conversion)
{
    using dross::to_string;

    const dross::string s1{ "Hello" };
    const dross::string s2{ "世界" };
    const dross::string s3{ "" };

    EXPECT_EQ(to_string(s1), "Hello");
    EXPECT_EQ(to_string(s2), "世界");
    EXPECT_EQ(to_string(s3), "");
}

TEST(to_string_test, timestamp_conversion)
{
    using dross::to_string;

    const dross::timestamp ts1{ 2024, 1, 21, 15, 30, 45, dross::timezone::offset(9) };  // +09:00
    const dross::timestamp ts2{ 2024, 12, 31, 23, 59, 59 };                             // No timezone
    const dross::timestamp ts3;                                                         // Epoch

    EXPECT_EQ(to_string(ts1), "2024-01-21T15:30:45+09:00");
    EXPECT_EQ(to_string(ts2), "2024-12-31T23:59:59Z");
    EXPECT_EQ(to_string(ts3), "1970-01-01T00:00:00Z");  // Default constructor creates epoch timestamp
}

TEST(to_string_test, consistency_with_operator)
{
    const dross::boolean b{ true };
    const dross::number n{ 42.5 };
    const dross::string s{ "test" };
    const dross::timestamp ts{ 2024, 6, 15, 12, 30, 0, dross::timezone::offset(2) };  // +02:00

    // to_string() should match operator std::string()
    EXPECT_EQ(dross::to_string(b), static_cast<std::string>(b));
    EXPECT_EQ(dross::to_string(n), static_cast<std::string>(n));
    EXPECT_EQ(dross::to_string(s), static_cast<std::string>(s));
    EXPECT_EQ(dross::to_string(ts), static_cast<std::string>(ts));
}

TEST(to_string_test, adl_lookup)
{
    // Test Argument Dependent Lookup (ADL)
    const dross::boolean flag{ true };

    // Should work without explicit namespace qualification
    {
        using dross::to_string;
        auto result = to_string(flag);
        EXPECT_EQ(result, "true");
    }

    // Should work with explicit namespace
    auto result = dross::to_string(flag);
    EXPECT_EQ(result, "true");
}

TEST(to_string_test, template_usage)
{
    // Test usage in generic contexts
    auto convert_to_string = [](const auto& value) {
        return dross::to_string(value);
    };

    const dross::boolean b{ false };
    const dross::number n{ 123 };
    const dross::string s{ "generic" };
    const dross::timestamp ts{ 2024, 3, 15, 14, 45, 30 };

    EXPECT_EQ(convert_to_string(b), "false");
    EXPECT_EQ(convert_to_string(n), "123");
    EXPECT_EQ(convert_to_string(s), "generic");
    EXPECT_EQ(convert_to_string(ts), "2024-03-15T14:45:30Z");
}

TEST(to_string_test, data_bytes_are_returned_unchanged)
{
    const std::string bytes("\xff\xfe", 2);
    const dross::data d(bytes);

    EXPECT_EQ(dross::to_string(d), bytes);
    EXPECT_EQ(static_cast<std::string>(d), bytes);
    std::ostringstream out;
    out << d;
    EXPECT_EQ(out.str(), bytes);
}
