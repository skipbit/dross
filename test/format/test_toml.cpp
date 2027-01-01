#include "dross/format/toml.h"
#include "dross/type/array.h"
#include "dross/type/boolean.h"
#include "dross/type/data.h"
#include "dross/type/dictionary.h"
#include "dross/type/error.h"
#include "dross/type/number.h"
#include "dross/type/string.h"
#include "dross/type/timestamp.h"
#include "dross/type/timezone.h"
#include "dross/type/value.h"

#include <gtest/gtest.h>

#include <functional>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

using namespace dross;

// Helper function to create data from string
data make_data(const std::string& content)
{
    return data{ content };
}

// Basic Parsing Tests
TEST(toml_test, empty_document)
{
    auto result = toml::deserialize(make_data(""));
    ASSERT_TRUE(result.has_value());
    auto& dict = result.value();
    EXPECT_TRUE(dict.empty());
}

TEST(toml_test, simple_key_value)
{
    auto result = toml::deserialize(make_data("key = \"value\""));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    EXPECT_EQ(dict.size(), 1u);
    EXPECT_TRUE(dict.contains("key"));
    EXPECT_EQ(std::string(dict["key"].as<string>()), "value");
}

TEST(toml_test, multiple_key_values)
{
    const std::string toml_content = R"(
title = "Example"
version = "1.0.0"
description = "A test configuration"
)";

    auto result = toml::deserialize(make_data(toml_content));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    EXPECT_EQ(dict.size(), 3u);
    EXPECT_EQ(std::string(dict["title"].as<string>()), "Example");
    EXPECT_EQ(std::string(dict["version"].as<string>()), "1.0.0");
    EXPECT_EQ(std::string(dict["description"].as<string>()), "A test configuration");
}

// String Tests
TEST(toml_test, string_with_escapes)
{
    auto result = toml::deserialize(make_data(R"(text = "Line 1\nLine 2\tTabbed")"));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    EXPECT_EQ(std::string(dict["text"].as<string>()), "Line 1\nLine 2\tTabbed");
}

TEST(toml_test, quoted_keys)
{
    auto result = toml::deserialize(make_data(R"("special key" = "value")"));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    EXPECT_TRUE(dict.contains("special key"));
    EXPECT_EQ(std::string(dict["special key"].as<string>()), "value");
}

TEST(toml_test, bare_keys)
{
    auto result = toml::deserialize(make_data("Key = 1\nkey_2 = 2\nA-b = 3\n1234 = 4\n-x = 5\n_ = 6\n"));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    EXPECT_EQ(dict.size(), 6u);
    EXPECT_EQ(dict["Key"].as<number>(), number{ "1" });
    EXPECT_EQ(dict["key_2"].as<number>(), number{ "2" });
    EXPECT_EQ(dict["A-b"].as<number>(), number{ "3" });
    EXPECT_EQ(dict["1234"].as<number>(), number{ "4" });
    EXPECT_EQ(dict["-x"].as<number>(), number{ "5" });
    EXPECT_EQ(dict["_"].as<number>(), number{ "6" });

    dictionary input;
    input["Key-2_x"] = value(number{ "1" });
    auto output = toml::serialize(input);
    ASSERT_TRUE(output.has_value());
    EXPECT_EQ(std::string(output.value()), "Key-2_x = 1\n");
}

TEST(toml_test, bare_keys_that_start_with_a_digit_or_hyphen_read_back)
{
    dictionary table;
    table["-1"] = value(number{ "1" });
    dictionary input;
    input["1"] = value(number{ "2" });
    input["-x"] = value(table);

    auto output = toml::serialize(input);
    ASSERT_TRUE(output.has_value());
    EXPECT_EQ(std::string(output.value()), "1 = 2\n\n[-x]\n-1 = 1\n");

    auto result = toml::deserialize(output.value());
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result.value(), input);
}

TEST(toml_test, empty_keys_are_written_quoted)
{
    dictionary leaf;
    leaf[""] = value(number{ "1" });
    dictionary keys;
    keys[""] = value(number{ "2" });
    keys["a"] = value(leaf);

    dictionary inner;
    inner["x"] = value(number{ "1" });
    dictionary a;
    a[""] = value(inner);
    a["list"] = value(array{ value(leaf) });
    a["mixed"] = value(array{ value(leaf), value(number{ "2" }) });
    dictionary tables;
    tables[""] = value(inner);
    tables["a"] = value(a);

    const std::vector<std::pair<dictionary, std::string>> cases = {
        { keys, "\"\" = 2\n\n[a]\n\"\" = 1\n" },
        { tables, "\n[\"\"]\nx = 1\n\n[a]\nmixed = [{\"\" = 1}, 2]\n\n[a.\"\"]\nx = 1\n\n[[a.list]]\n\"\" = 1\n" },
    };
    for (const auto& [input, expected] : cases) {
        auto output = toml::serialize(input);
        ASSERT_TRUE(output.has_value());
        EXPECT_EQ(std::string(output.value()), expected);

        auto result = toml::deserialize(output.value());
        ASSERT_TRUE(result.has_value()) << expected;
        EXPECT_EQ(result.value(), input) << expected;
    }
}

TEST(toml_test, quoted_keys_read_the_same_escapes_as_strings)
{
    auto result = toml::deserialize(make_data(R"("a\bb\fc" = "a\bb\fc")"));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    ASSERT_TRUE(dict.contains("a\bb\fc"));
    EXPECT_EQ(std::string(dict["a\bb\fc"].as<string>()), "a\bb\fc");
}

TEST(toml_test, unicode_escapes)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        { R"(\u0041)", "A" },
        { R"(\u00e9)", "\xC3\xA9" },
        { R"(\u3042)", "\xE3\x81\x82" },
        { R"(\U0001F600)", "\xF0\x9F\x98\x80" },
        { R"(\u0001)", "\x01" },
        { R"(\u007F)", "\x7F" },
    };
    for (const auto& [escape, expected] : cases) {
        std::string content = "\"k";
        content.append(escape).append("\" = \"v").append(escape).append("\"");
        auto result = toml::deserialize(make_data(content));
        ASSERT_TRUE(result.has_value()) << escape;

        auto& dict = result.value();
        ASSERT_TRUE(dict.contains("k" + expected)) << escape;
        EXPECT_EQ(std::string(dict["k" + expected].as<string>()), "v" + expected) << escape;
    }
}

TEST(toml_test, invalid_unicode_escapes)
{
    for (const std::string escape : { R"(\u004)", R"(\u12G4)", R"(\uD800)", R"(\uDFFF)", R"(\U00110000)", R"(\U0000D800)" }) {
        for (const auto& text : { "k = \"" + escape + "\"", "\"" + escape + "\" = 1" }) {
            auto result = toml::deserialize(make_data(text));
            EXPECT_FALSE(result.has_value()) << text;
            if (! result.has_value()) {
                EXPECT_EQ(result.error(), std::errc::invalid_argument) << text;
            }
        }
    }
}

// Number Tests
TEST(toml_test, integer_values)
{
    const std::string toml_content = R"(
positive = 42
negative = -17
zero = 0
)";

    auto result = toml::deserialize(make_data(toml_content));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    EXPECT_EQ(dict["positive"].as<number>(), number{ "42" });
    EXPECT_EQ(dict["negative"].as<number>(), number{ "-17" });
    EXPECT_EQ(dict["zero"].as<number>(), number{ "0" });
}

TEST(toml_test, float_values)
{
    const std::string toml_content = R"(
pi = 3.14159
negative = -2.5
zero_float = 0.0
)";

    auto result = toml::deserialize(make_data(toml_content));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    EXPECT_EQ(dict["pi"].as<number>(), number{ "3.14159" });
    EXPECT_EQ(dict["negative"].as<number>(), number{ "-2.5" });
    EXPECT_EQ(dict["zero_float"].as<number>(), number{ "0.0" });
}

TEST(toml_test, floats_with_an_exponent)
{
    const std::string toml_content = R"(
large = 1e20
small = 6.626e-34
signed = 5E+22
leading_zero = 1e06
negative = -2E-2
fraction = 3.0e2
)";

    auto result = toml::deserialize(make_data(toml_content));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    EXPECT_EQ(dict["large"].as<number>(), number{ "100000000000000000000" });
    EXPECT_EQ(dict["small"].as<number>(), number{ "0.0000000000000000000000000000000006626" });
    EXPECT_EQ(dict["signed"].as<number>(), number{ "50000000000000000000000" });
    EXPECT_EQ(dict["leading_zero"].as<number>(), number{ "1000000" });
    EXPECT_EQ(dict["negative"].as<number>(), number{ "-0.02" });
    EXPECT_EQ(dict["fraction"].as<number>(), number{ "300" });

    for (const char* text : { "x = 1e\n", "x = 1e+\n", "x = 1E-x\n", "x = 1ee2\n", "x = 1e2.5\n" }) {
        auto invalid = toml::deserialize(make_data(text));
        EXPECT_FALSE(invalid.has_value()) << text;
        if (! invalid.has_value()) {
            EXPECT_EQ(invalid.error(), std::errc::invalid_argument) << text;
        }
    }
}

// An integer with a 0x, 0o or 0b prefix is read in that base and written back
// in decimal.
TEST(toml_test, integers_in_hexadecimal_octal_and_binary)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        { "x = 0xff\n", "255" },
        { "x = 0xDEADbeef\n", "3735928559" },
        { "x = 0x00ff\n", "255" },
        { "x = 0x0\n", "0" },
        { "x = 0o755\n", "493" },
        { "x = 0b1010\n", "10" },
        { "x = 0xffffffffffffffffff\n", "4722366482869645213695" },
        { "x = 0xfffffffffffffff\n", "1152921504606846975" },
        { "x = 0x1000000000000000\n", "1152921504606846976" },
        { "x = 0x0000000000000001\n", "1" },
        { "x = 0xffffffffffffffffffffffffffffff\n", "1329227995784915872903807060280344575" },
        { "x = 0xfffffffffffffffffffffffffffffff\n", "21267647932558653966460912964485513215" },
        { "x = 0o777777777777777777777\n", "9223372036854775807" },
        { "x = 0o7777777777777777777777\n", "73786976294838206463" },
        { "x = 0o1000000000000000000000\n", "9223372036854775808" },
        { "x = 0b111111111111111111111111111111111111111111111111111111111111111\n", "9223372036854775807" },
        { "x = 0b1111111111111111111111111111111111111111111111111111111111111111\n", "18446744073709551615" },
        { "x = 0b1111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111\n", "170141183460469231731687303715884105727" },
    };
    for (const auto& [content, expected] : cases) {
        auto result = toml::deserialize(make_data(content));
        ASSERT_TRUE(result.has_value()) << content << result.error().detail();
        const auto n = result.value()["x"].as<number>();
        EXPECT_EQ(std::string(n), expected) << content;
        EXPECT_FALSE(n.is_floating_point()) << content;
    }

    auto written = toml::serialize(toml::deserialize(make_data("x = 0xff\n")).value());
    ASSERT_TRUE(written.has_value());
    EXPECT_EQ(std::string(*written), "x = 255\n");

    const std::vector<std::pair<std::string, std::string>> invalid_cases = {
        { "x = 0x\n", "line 1, column 7: Expected a digit after '0x'" },
        { "x = 0o8\n", "line 1, column 7: Expected a digit after '0o'" },
        { "x = 0b2\n", "line 1, column 7: Expected a digit after '0b'" },
        { "x = +0x1\n", "line 1, column 6: An integer with a prefix has no sign" },
        { "x = -0o7\n", "line 1, column 6: An integer with a prefix has no sign" },
        { "x = 0X1\n", "line 1, column 6: Expected a newline" },
        { "x = 0o17.5\n", "line 1, column 9: Expected a newline" },
    };
    for (const auto& [content, detail] : invalid_cases) {
        auto invalid = toml::deserialize(make_data(content));
        ASSERT_FALSE(invalid.has_value()) << content;
        EXPECT_EQ(invalid.error().detail(), detail) << content;
    }
}

// An underscore may separate digits in any number, with a digit on each side.
TEST(toml_test, numbers_with_underscores)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        { "x = 1_000\n", "1000" },
        { "x = 1_2_3\n", "123" },
        { "x = -1_000\n", "-1000" },
        { "x = 3.14_15\n", "3.1415" },
        { "x = 1e1_0\n", "10000000000" },
        { "x = 1_0.5e0_1\n", "105" },
        { "x = 0xDEAD_beef\n", "3735928559" },
        { "x = 0o7_7\n", "63" },
        { "x = 0b1_0\n", "2" },
    };
    for (const auto& [content, expected] : cases) {
        auto result = toml::deserialize(make_data(content));
        ASSERT_TRUE(result.has_value()) << content << result.error().detail();
        EXPECT_EQ(std::string(result.value()["x"].as<number>()), expected) << content;
    }

    const std::vector<std::pair<std::string, std::string>> invalid_cases = {
        { "x = 1__000\n", "line 1, column 6: An underscore must be between digits" },
        { "x = 1_\n", "line 1, column 6: An underscore must be between digits" },
        { "x = 1_.5\n", "line 1, column 6: An underscore must be between digits" },
        { "x = 1._5\n", "line 1, column 7: An underscore must be between digits" },
        { "x = 1e_5\n", "line 1, column 7: An underscore must be between digits" },
        { "x = 0x_ff\n", "line 1, column 7: An underscore must be between digits" },
        { "x = 0xff_\n", "line 1, column 9: An underscore must be between digits" },
        { "x = 0_1\n", "line 1, column 8: Leading zero in a number" },
    };
    for (const auto& [content, detail] : invalid_cases) {
        auto invalid = toml::deserialize(make_data(content));
        ASSERT_FALSE(invalid.has_value()) << content;
        EXPECT_EQ(invalid.error().detail(), detail) << content;
    }
}

// number holds neither infinity nor a NaN read from a document, so inf and
// nan fail with a detail that says so.
TEST(toml_test, inf_and_nan_fail_with_a_reason)
{
    for (const char* text : { "x = inf\n", "x = +inf\n", "x = -inf\n", "x = nan\n", "x = +nan\n", "x = -nan\n", "x = [1, inf]\n" }) {
        auto result = toml::deserialize(make_data(text));
        ASSERT_FALSE(result.has_value()) << text;
        EXPECT_TRUE(result.error().detail().ends_with(": number has no infinity and keeps nan for errors")) << text << result.error().detail();
    }
    auto result = toml::deserialize(make_data("x = -inf\n"));
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().detail(), "line 1, column 5: number has no infinity and keeps nan for errors");

    auto other = toml::deserialize(make_data("x = info\n"));
    ASSERT_FALSE(other.has_value());
    EXPECT_EQ(other.error().detail(), "line 1, column 5: Invalid value format");
}

// A datetime with an offset is read as a timestamp, which keeps the offset
// and the fraction of a second, and is written back in the same form.
TEST(toml_test, offset_datetimes_are_timestamps)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        { "x = 1979-05-27T07:32:00Z\n", "1979-05-27T07:32:00Z" },
        { "x = 1979-05-27T00:32:00-07:00\n", "1979-05-27T00:32:00-07:00" },
        { "x = 1979-05-27T00:32:00.999999-07:00\n", "1979-05-27T00:32:00.999999-07:00" },
        { "x = 1979-05-27 07:32:00Z\n", "1979-05-27T07:32:00Z" },
        { "x = 1979-05-27t07:32:00z\n", "1979-05-27T07:32:00Z" },
        { "x = 1979-05-27T07:32:00.1234567891+09:30\n", "1979-05-27T07:32:00.123456789+09:30" },
    };
    for (const auto& [content, expected] : cases) {
        auto result = toml::deserialize(make_data(content));
        ASSERT_TRUE(result.has_value()) << content << result.error().detail();
        ASSERT_TRUE(result.value()["x"].is<timestamp>()) << content;
        EXPECT_EQ(std::string(result.value()["x"].as<timestamp>()), expected) << content;

        auto written = toml::serialize(result.value());
        ASSERT_TRUE(written.has_value()) << content;
        EXPECT_EQ(std::string(*written), "x = " + expected + "\n") << content;
    }

    dictionary d;
    d["when"] = value(dross::timestamp{ 2024, 1, 21, 15, 30, 0, dross::timezone::offset(9) });
    d["list"] = value(array{ value(dross::timestamp{ 2024, 1, 21, 6, 30, 0 }) });
    auto written = toml::serialize(d);
    ASSERT_TRUE(written.has_value());
    EXPECT_EQ(std::string(*written), "when = 2024-01-21T15:30:00+09:00\nlist = [2024-01-21T06:30:00Z]\n");
    auto read = toml::deserialize(*written);
    ASSERT_TRUE(read.has_value());
    EXPECT_EQ(read.value(), d);

    dictionary bytes;
    bytes["blob"] = value(data{ "a" });
    auto unsupported = toml::serialize(bytes);
    ASSERT_FALSE(unsupported.has_value());
    EXPECT_EQ(unsupported.error(), std::errc::operation_not_supported);
}

// timestamp has an offset, so a datetime without one fails rather than being
// read as UTC, and so does one that timestamp cannot hold.
TEST(toml_test, datetimes_that_timestamp_cannot_hold_fail)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        { "x = 1979-05-27T07:32:00\n", "line 1, column 5: timestamp cannot hold a datetime without an offset" },
        { "x = 1979-05-27\n", "line 1, column 5: timestamp cannot hold a datetime without an offset" },
        { "x = 07:32:00\n", "line 1, column 5: timestamp cannot hold a datetime without an offset" },
        { "x = 07:32:00.5\n", "line 1, column 5: timestamp cannot hold a datetime without an offset" },
        { "x = 1979-02-30T00:00:00Z\n", "line 1, column 5: Invalid datetime" },
        { "x = 1979-05-27T07:32:60Z\n", "line 1, column 5: Invalid datetime" },
        { "x = 1979-05-27T07:32Z\n", "line 1, column 5: Invalid datetime" },
        { "x = 1979-05-27T07:32:00.Z\n", "line 1, column 5: Invalid datetime" },
        { "x = 1979-5-27T07:32:00Z\n", "line 1, column 5: Invalid datetime" },
        { "x = 1979-05-27T07:32:00+0900\n", "line 1, column 5: Invalid datetime" },
    };
    for (const auto& [content, detail] : cases) {
        auto result = toml::deserialize(make_data(content));
        ASSERT_FALSE(result.has_value()) << content;
        EXPECT_EQ(result.error().detail(), detail) << content;
    }
}

TEST(toml_test, numbers_that_number_cannot_hold)
{
    auto longest = toml::deserialize(make_data("x = 1e4095\n"));
    ASSERT_TRUE(longest.has_value());
    EXPECT_EQ(longest.value()["x"].as<number>(), number{ "1" + std::string(4095, '0') });

    for (const char* text : { "x = 1e4096\n", "x = 1e-5000\n", "x = -.\n", "x = +.\n", "x = -.e5\n" }) {
        auto result = toml::deserialize(make_data(text));
        EXPECT_FALSE(result.has_value()) << text;
        if (! result.has_value()) {
            EXPECT_EQ(result.error(), std::errc::invalid_argument) << text;
        }
    }
}

// Boolean Tests
TEST(toml_test, boolean_values)
{
    const std::string toml_content = R"(
enabled = true
disabled = false
)";

    auto result = toml::deserialize(make_data(toml_content));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    EXPECT_TRUE(dict["enabled"].as<boolean>());
    EXPECT_FALSE(dict["disabled"].as<boolean>());
}

// Array Tests
TEST(toml_test, simple_arrays)
{
    const std::string toml_content = R"(
numbers = [1, 2, 3, 4, 5]
strings = ["alpha", "beta", "gamma"]
mixed = ["text", 42, true]
empty = []
)";

    auto result = toml::deserialize(make_data(toml_content));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();

    // Test numbers array
    auto numbers = dict["numbers"].as<array>();
    EXPECT_EQ(numbers.length(), 5u);
    EXPECT_EQ(numbers[0].as<number>(), number{ "1" });
    EXPECT_EQ(numbers[4].as<number>(), number{ "5" });

    // Test strings array
    auto strings = dict["strings"].as<array>();
    EXPECT_EQ(strings.length(), 3u);
    EXPECT_EQ(std::string(strings[0].as<string>()), "alpha");
    EXPECT_EQ(std::string(strings[2].as<string>()), "gamma");

    // Test mixed array
    auto mixed = dict["mixed"].as<array>();
    EXPECT_EQ(mixed.length(), 3u);
    EXPECT_EQ(std::string(mixed[0].as<string>()), "text");
    EXPECT_EQ(mixed[1].as<number>(), number{ "42" });
    EXPECT_TRUE(mixed[2].as<boolean>());

    // Test empty array
    auto empty = dict["empty"].as<array>();
    EXPECT_EQ(empty.length(), 0u);
}

TEST(toml_test, nested_arrays)
{
    auto result = toml::deserialize(make_data(R"(matrix = [[1, 2], [3, 4]])"));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    auto matrix = dict["matrix"].as<array>();
    EXPECT_EQ(matrix.length(), 2u);

    auto row1 = matrix[0].as<array>();
    auto row2 = matrix[1].as<array>();
    EXPECT_EQ(row1[0].as<number>(), number{ "1" });
    EXPECT_EQ(row1[1].as<number>(), number{ "2" });
    EXPECT_EQ(row2[0].as<number>(), number{ "3" });
    EXPECT_EQ(row2[1].as<number>(), number{ "4" });
}

TEST(toml_test, arrays_with_a_trailing_comma)
{
    const array expected{ value(number{ "1" }), value(number{ "2" }) };
    for (const char* text : { "x = [1, 2,]\n", "x = [\n  1,\n  2,\n]\n", "x = [\r\n  1,\r\n  2,\r\n]\r\n", "x = [1, 2, # c\n]\n" }) {
        auto result = toml::deserialize(make_data(text));
        ASSERT_TRUE(result.has_value()) << text;
        EXPECT_EQ(result.value()["x"].as<array>(), expected) << text;
    }

    auto nested = toml::deserialize(make_data("x = [[1,], [2,],]\n"));
    ASSERT_TRUE(nested.has_value());
    const array expected_nested{ value(array{ value(number{ "1" }) }), value(array{ value(number{ "2" }) }) };
    EXPECT_EQ(nested.value()["x"].as<array>(), expected_nested);

    // Only arrays allow a trailing comma, not inline tables.
    for (const char* text : { "x = [,]\n", "x = [1,,]\n", "x = [,1]\n", "x = {a = 1,}\n" }) {
        auto result = toml::deserialize(make_data(text));
        EXPECT_FALSE(result.has_value()) << text;
        if (! result.has_value()) {
            EXPECT_EQ(result.error(), std::errc::invalid_argument) << text;
        }
    }
}

// Inline Table Tests
TEST(toml_test, inline_tables)
{
    auto result = toml::deserialize(make_data(R"(point = {x = 1, y = 2})"));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    auto point = dict["point"].as<dictionary>();
    EXPECT_EQ(point["x"].as<number>(), number{ "1" });
    EXPECT_EQ(point["y"].as<number>(), number{ "2" });
}

// Table Tests
TEST(toml_test, simple_table)
{
    const std::string toml_content = R"(
title = "Main"

[database]
server = "192.168.1.1"
ports = [8001, 8001, 8002]
connection_max = 5000
)";

    auto result = toml::deserialize(make_data(toml_content));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    EXPECT_EQ(std::string(dict["title"].as<string>()), "Main");

    auto database = dict["database"].as<dictionary>();
    EXPECT_EQ(std::string(database["server"].as<string>()), "192.168.1.1");
    EXPECT_EQ(database["connection_max"].as<number>(), number{ "5000" });

    auto ports = database["ports"].as<array>();
    EXPECT_EQ(ports.length(), 3u);
    EXPECT_EQ(ports[0].as<number>(), number{ "8001" });
}

TEST(toml_test, nested_tables)
{
    const std::string toml_content = R"(
[servers.alpha]
ip = "10.0.0.1"
dc = "eqdc10"

[servers.beta]
ip = "10.0.0.2"
dc = "eqdc10"
)";

    auto result = toml::deserialize(make_data(toml_content));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    auto servers = dict["servers"].as<dictionary>();

    auto alpha = servers["alpha"].as<dictionary>();
    EXPECT_EQ(std::string(alpha["ip"].as<string>()), "10.0.0.1");
    EXPECT_EQ(std::string(alpha["dc"].as<string>()), "eqdc10");

    auto beta = servers["beta"].as<dictionary>();
    EXPECT_EQ(std::string(beta["ip"].as<string>()), "10.0.0.2");
    EXPECT_EQ(std::string(beta["dc"].as<string>()), "eqdc10");
}

TEST(toml_test, a_parent_table_defined_after_its_child_keeps_the_child)
{
    auto result = toml::deserialize(make_data("[a.b]\nc = 1\n[a]\nd = 2\n"));
    ASSERT_TRUE(result.has_value());

    auto a = result.value()["a"].as<dictionary>();
    EXPECT_EQ(a["d"].as<number>(), number{ "2" });
    EXPECT_EQ(a["b"].as<dictionary>()["c"].as<number>(), number{ "1" });
}

TEST(toml_test, keys_and_tables_defined_twice)
{
    for (const char* text : { "x = 1\nx = 2\n", "\"x\" = 1\nx = 2\n", "[t]\na = 1\na = 2\n", "a = {x = 1, x = 2}\n", "[t]\n[t]\n", "[t]\n[\"t\"]\n", "[a.b]\n[a.b]\n", "[a]\n[b]\n[a]\n", "t = 1\n[t]\n", "t = {a = 1}\n[t]\n", "a = 1\n[a.b]\n", "[a]\nb = 1\n[a.b]\n", "[a]\nb = {}\n[a.b.c]\n", "[a.b]\n[a]\nb = 1\n" }) {
        auto result = toml::deserialize(make_data(text));
        EXPECT_FALSE(result.has_value()) << text;
        if (! result.has_value()) {
            EXPECT_EQ(result.error(), std::errc::invalid_argument) << text;
        }
    }

    for (const char* text : { "x = 1\n[t]\nx = 1\n", "[a]\n[a.b]\n[a.c]\n", "[a.b.c]\n[a]\n[a.b]\n" }) {
        EXPECT_TRUE(toml::deserialize(make_data(text)).has_value()) << text;
    }
}

// Each [[name]] header appends a table to the array, and the headers and
// pairs after it fill that last table.
TEST(toml_test, arrays_of_tables_are_read)
{
    auto result = toml::deserialize(make_data("[[fruit]]\nname = \"apple\"\n[[fruit]]\nname = \"banana\"\n"));
    ASSERT_TRUE(result.has_value()) << result.error().detail();
    const auto fruit = result.value()["fruit"].as<array>();
    ASSERT_EQ(fruit.length(), 2u);
    EXPECT_EQ(std::string(fruit[0].as<dictionary>()["name"].as<string>()), "apple");
    EXPECT_EQ(std::string(fruit[1].as<dictionary>()["name"].as<string>()), "banana");

    // The example of TOML v1.0.0
    auto nested = toml::deserialize(make_data(
        "[[fruits]]\nname = \"apple\"\n\n[fruits.physical]\ncolor = \"red\"\nshape = \"round\"\n\n"
        "[[fruits.varieties]]\nname = \"red delicious\"\n\n[[fruits.varieties]]\nname = \"granny smith\"\n\n\n"
        "[[fruits]]\nname = \"banana\"\n\n[[fruits.varieties]]\nname = \"plantain\"\n"));
    ASSERT_TRUE(nested.has_value()) << nested.error().detail();
    auto expected = toml::deserialize(make_data(
        "fruits = [\n"
        "  { name = \"apple\", physical = { color = \"red\", shape = \"round\" }, varieties = [ { name = \"red delicious\" }, { name = \"granny smith\" } ] },\n"
        "  { name = \"banana\", varieties = [ { name = \"plantain\" } ] },\n"
        "]\n"));
    ASSERT_TRUE(expected.has_value()) << expected.error().detail();
    EXPECT_EQ(nested.value(), expected.value());

    const std::vector<std::pair<std::string, std::string>> cases = {
        { "[[a]]\n[[a]]\nx = 1\n", "a = [{}, {x = 1}]\n" },
        { "[[ a . b ]]\nx = 1\n", "a = {b = [{x = 1}]}\n" },
        { "[[a]]\nb.c = 1\n[a.d]\ne = 2\n", "a = [{b = {c = 1}, d = {e = 2}}]\n" },
        { "[[a]]\n[a.b]\nx = 1\n[[a]]\n[a.b]\nx = 2\n", "a = [{b = {x = 1}}, {b = {x = 2}}]\n" },
        { "[[a.b]]\nx = 1\n[a]\ny = 2\n", "a = {b = [{x = 1}], y = 2}\n" },
    };
    for (const auto& [content, same] : cases) {
        auto read = toml::deserialize(make_data(content));
        ASSERT_TRUE(read.has_value()) << content << read.error().detail();
        auto inline_form = toml::deserialize(make_data(same));
        ASSERT_TRUE(inline_form.has_value()) << same << inline_form.error().detail();
        EXPECT_EQ(read.value(), inline_form.value()) << content;
    }
}

// An array of tables cannot add to a value, a table or an array that is
// defined in another way, and no other definition can add to it.
TEST(toml_test, arrays_of_tables_do_not_mix_with_other_definitions)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        { "a = [1]\n[[a]]\n", "line 2, column 1: Table header names a key that is not a table" },
        { "a = []\n[[a]]\n", "line 2, column 1: Table header names a key that is not a table" },
        { "a = [{x = 1}]\n[[a]]\n", "line 2, column 1: Table header names a key that is not a table" },
        { "[a]\n[[a]]\n", "line 2, column 1: Table defined twice" },
        { "[a.b]\n[[a]]\n", "line 2, column 1: Table defined twice" },
        { "a.b = 1\n[[a]]\n", "line 2, column 1: Table defined twice" },
        { "[[a]]\n[a]\n", "line 2, column 1: Table defined twice" },
        { "[[a]]\n[a.b]\n[[a.b]]\n", "line 3, column 1: Table defined twice" },
        { "[[a]]\n[[a.b]]\n[a.b]\n", "line 3, column 1: Table defined twice" },
        { "[[t.a]]\n[t]\na = 1\n", "line 3, column 1: Key defined twice" },
        { "[[t.a]]\n[t]\na.x = 1\n", "line 3, column 1: Key defined twice" },
        { "[[a]]\nb = 1\n[[a.b]]\n", "line 3, column 1: Table header names a key that is not a table" },
        { "[[a]]\nb.c = 1\n[[a.b]]\n", "line 3, column 1: Table defined twice" },
        { "[[a]\n", "line 1, column 5: Expected ']]'" },
        { "[[a] ]\n", "line 1, column 5: Expected ']]'" },
    };
    for (const auto& [content, detail] : cases) {
        auto result = toml::deserialize(make_data(content));
        ASSERT_FALSE(result.has_value()) << content;
        EXPECT_EQ(result.error().detail(), detail) << content;
    }
}

namespace {

// The text repeated count times.
std::string repeated(const std::string& text, const int count)
{
    std::string result;
    for (int i = 0; i < count; ++i) {
        result += text;
    }
    return result;
}

// A dotted key of count parts.
std::string dotted_key(const int count)
{
    return "k" + repeated(".k", count - 1);
}

// What deserialize() refuses the content with, or "" when it reads it.
std::string refusal(const std::string& content)
{
    const auto result = toml::deserialize(make_data(content));
    return result ? "" : result.error().detail();
}

}  // namespace

// The document's own table is the first level, and tables of every kind and
// arrays nest 128 deep at most.
TEST(toml_test, nesting_is_read_to_a_depth_of_128)
{
    const std::string too_deep = "tables and arrays are nested deeper than 128";

    EXPECT_EQ(refusal("x = " + repeated("[", 127) + repeated("]", 127) + "\n"), "");
    EXPECT_EQ(refusal("x = " + repeated("[", 128) + repeated("]", 128) + "\n"), "line 1, column 132: " + too_deep);

    EXPECT_EQ(refusal("x = " + repeated("{a = ", 127) + "1" + repeated("}", 127) + "\n"), "");
    EXPECT_EQ(refusal("x = " + repeated("{a = ", 128) + "1" + repeated("}", 128) + "\n"), "line 1, column 640: " + too_deep);

    EXPECT_EQ(refusal(dotted_key(128) + " = 1\n"), "");
    EXPECT_EQ(refusal(dotted_key(129) + " = 1\n"), "line 1, column 1: " + too_deep);

    EXPECT_EQ(refusal("[" + dotted_key(127) + "]\n"), "");
    EXPECT_EQ(refusal("[" + dotted_key(128) + "]\n"), "line 1, column 1: " + too_deep);

    // Each table of an array of tables nests one deeper than the array.
    EXPECT_EQ(refusal("[[" + dotted_key(126) + "]]\n"), "");
    EXPECT_EQ(refusal("[[" + dotted_key(127) + "]]\n"), "line 1, column 1: " + too_deep);

    // The levels a table header opens count toward the values under it.
    EXPECT_EQ(refusal("[" + dotted_key(100) + "]\nx = " + repeated("[", 27) + repeated("]", 27) + "\n"), "");
    EXPECT_EQ(refusal("[" + dotted_key(100) + "]\nx = " + repeated("[", 28) + repeated("]", 28) + "\n"), "line 2, column 32: " + too_deep);
}

TEST(toml_test, deep_nesting_is_refused_without_reading_it_through)
{
    const std::string too_deep = "tables and arrays are nested deeper than 128";

    EXPECT_EQ(refusal("x = " + repeated("[", 100000) + repeated("]", 100000) + "\n"), "line 1, column 132: " + too_deep);
    EXPECT_EQ(refusal("x = " + repeated("{a = ", 100000) + "1" + repeated("}", 100000) + "\n"), "line 1, column 640: " + too_deep);
    EXPECT_EQ(refusal(dotted_key(100000) + " = 1\n"), "line 1, column 1: " + too_deep);
    EXPECT_EQ(refusal("[" + dotted_key(100000) + "]\n"), "line 1, column 1: " + too_deep);
}

// Comments Tests
TEST(toml_test, comments)
{
    const std::string toml_content = R"(
# This is a comment
key = "value" # This is also a comment
# Another comment
another_key = 42
)";

    auto result = toml::deserialize(make_data(toml_content));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    EXPECT_EQ(dict.size(), 2u);
    EXPECT_EQ(std::string(dict["key"].as<string>()), "value");
    EXPECT_EQ(dict["another_key"].as<number>(), number{ "42" });
}

TEST(toml_test, pairs_and_table_headers_end_their_line)
{
    for (const char* text : { "a = 1 b = 2\n", "a = 1-2 = 3\n", "a = -1 -x = 5\n", "a = \"s\" 1 = 2\n", "[a] b = 1\n", "[a]-b = 1\n", "[a]\nb = 1 c = 2\n" }) {
        auto result = toml::deserialize(make_data(text));
        EXPECT_FALSE(result.has_value()) << text;
        if (! result.has_value()) {
            EXPECT_EQ(result.error(), std::errc::invalid_argument) << text;
        }
    }

    for (const char* text : { "a = 1", "a = 1 # c\nb = 2\n", "a = 1\t\r\nb = 2\r\n", "[a] # c\nb = 1\n" }) {
        EXPECT_TRUE(toml::deserialize(make_data(text)).has_value()) << text;
    }
}

// Serialization Tests
TEST(toml_test, serialize_simple)
{
    dictionary dict;
    dict["title"] = value(string{ "Example" });
    dict["version"] = value(number{ "1.0" });
    dict["enabled"] = value(boolean{ true });

    auto result = toml::serialize(dict);
    ASSERT_TRUE(result.has_value());

    const std::string output = result.value();
    EXPECT_TRUE(output.find("title = \"Example\"") != std::string::npos);
    EXPECT_TRUE(output.find("version = 1.0\n") != std::string::npos);
    EXPECT_TRUE(output.find("enabled = true") != std::string::npos);
}

TEST(toml_test, serialize_array)
{
    dictionary dict;
    array numbers;
    numbers.append(value(number{ "1" }));
    numbers.append(value(number{ "2" }));
    numbers.append(value(number{ "3" }));
    dict["numbers"] = value(numbers);

    auto result = toml::serialize(dict);
    ASSERT_TRUE(result.has_value());

    const std::string output = result.value();
    EXPECT_TRUE(output.find("numbers = [1, 2, 3]") != std::string::npos);
}

TEST(toml_test, serialize_nested_table)
{
    dictionary root;
    dictionary db;
    db["host"] = value(string{ "localhost" });
    db["port"] = value(number{ "5432" });
    root["database"] = value(db);

    auto result = toml::serialize(root);
    ASSERT_TRUE(result.has_value());

    const std::string output = result.value();
    EXPECT_TRUE(output.find("[database]") != std::string::npos);
    EXPECT_TRUE(output.find("host = \"localhost\"") != std::string::npos);
    EXPECT_TRUE(output.find("port = 5432") != std::string::npos);
}

// An array whose elements are all dictionaries is written as an array of
// tables, and any other array inline.
TEST(toml_test, serialize_writes_arrays_of_dictionaries_as_arrays_of_tables)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        { "fruits = [\n"
          "  { name = \"apple\", physical = { color = \"red\", shape = \"round\" }, varieties = [ { name = \"red delicious\" }, { name = \"granny smith\" } ] },\n"
          "  { name = \"banana\", varieties = [ { name = \"plantain\" } ] },\n"
          "]\n",
          "\n[[fruits]]\nname = \"apple\"\n\n[fruits.physical]\ncolor = \"red\"\nshape = \"round\"\n"
          "\n[[fruits.varieties]]\nname = \"red delicious\"\n\n[[fruits.varieties]]\nname = \"granny smith\"\n"
          "\n[[fruits]]\nname = \"banana\"\n\n[[fruits.varieties]]\nname = \"plantain\"\n" },
        { "points = [{x = 1}, {}]\n", "\n[[points]]\nx = 1\n\n[[points]]\n" },
        { "a = 1\n[t]\nlist = [{x = 1}]\nz = {y = 2}\n", "a = 1\n\n[t]\n\n[[t.list]]\nx = 1\n\n[t.z]\ny = 2\n" },
        { "a = []\n", "a = []\n" },
        { "a = [{x = 1}, 2]\n", "a = [{x = 1}, 2]\n" },
        { "a = [[{x = 1}]]\n", "a = [[{x = 1}]]\n" },
        { "a = {b = [{x = [{y = 1}]}]}\n", "\n[a]\n\n[[a.b]]\n\n[[a.b.x]]\ny = 1\n" },
        { "a = [{b = {}}]\n", "\n[[a]]\n\n[a.b]\n" },
    };
    for (const auto& [content, expected] : cases) {
        auto read = toml::deserialize(make_data(content));
        ASSERT_TRUE(read.has_value()) << content << read.error().detail();
        auto written = toml::serialize(read.value());
        ASSERT_TRUE(written.has_value()) << content;
        EXPECT_EQ(std::string(*written), expected) << content;

        auto read_back = toml::deserialize(*written);
        ASSERT_TRUE(read_back.has_value()) << expected << read_back.error().detail();
        EXPECT_EQ(read_back.value(), read.value()) << expected;
    }
}

// Roundtrip Tests
TEST(toml_test, roundtrip_simple)
{
    const std::string original = R"(title = "Test"
version = 1.5
enabled = true
items = [1, 2, 3])";

    auto parsed = toml::deserialize(make_data(original));
    ASSERT_TRUE(parsed.has_value());

    auto serialized = toml::serialize(parsed.value());
    ASSERT_TRUE(serialized.has_value());

    auto reparsed = toml::deserialize(serialized.value());
    ASSERT_TRUE(reparsed.has_value());

    // Verify content is preserved
    auto& dict1 = parsed.value();
    auto& dict2 = reparsed.value();

    EXPECT_EQ(std::string(dict1["title"].as<string>()), std::string(dict2["title"].as<string>()));
    EXPECT_EQ(dict1["version"].as<number>(), dict2["version"].as<number>());
    EXPECT_EQ(dict1["enabled"].as<boolean>(), dict2["enabled"].as<boolean>());
}

TEST(toml_test, roundtrip_complex)
{
    const std::string original = R"(
title = "Complex Example"

[database]
host = "localhost"
port = 5432
enabled = true

[servers.alpha]
ip = "10.0.0.1"
ports = [80, 443]

[servers.beta]
ip = "10.0.0.2"
ports = [8080, 8443]
)";

    auto parsed = toml::deserialize(make_data(original));
    ASSERT_TRUE(parsed.has_value()) << "Failed to parse original TOML";

    auto serialized = toml::serialize(parsed.value());
    ASSERT_TRUE(serialized.has_value()) << "Failed to serialize parsed data";

    auto reparsed = toml::deserialize(serialized.value());
    ASSERT_TRUE(reparsed.has_value()) << "Failed to reparse serialized data";

    // Verify structure is preserved
    auto& original_dict = parsed.value();
    auto& roundtrip_dict = reparsed.value();

    EXPECT_EQ(std::string(original_dict["title"].as<string>()), std::string(roundtrip_dict["title"].as<string>()));

    auto orig_db = original_dict["database"].as<dictionary>();
    auto rt_db = roundtrip_dict["database"].as<dictionary>();
    EXPECT_EQ(std::string(orig_db["host"].as<string>()), std::string(rt_db["host"].as<string>()));
    EXPECT_EQ(orig_db["port"].as<number>(), rt_db["port"].as<number>());
}

TEST(toml_test, roundtrip_of_control_characters)
{
    std::string controls;
    for (int c = 0x00; c <= 0x1F; ++c) {
        controls += static_cast<char>(c);
    }
    controls += '\x7f';

    dictionary dict;
    dict["k" + controls] = value(string{ "v" + controls });
    dict["plain"] = value(string{ "a\001b" });

    auto serialized = toml::serialize(dict);
    ASSERT_TRUE(serialized.has_value());
    const std::string output = serialized.value();
    EXPECT_TRUE(output.find(R"(plain = "a\u0001b")") != std::string::npos) << output;

    auto reparsed = toml::deserialize(serialized.value());
    ASSERT_TRUE(reparsed.has_value()) << output;

    auto& result = reparsed.value();
    ASSERT_TRUE(result.contains("k" + controls));
    EXPECT_EQ(std::string(result["k" + controls].as<string>()), "v" + controls);
}

// Error Handling Tests
TEST(toml_test, invalid_syntax)
{
    auto result = toml::deserialize(make_data("invalid syntax here"));
    EXPECT_FALSE(result.has_value());
}

TEST(toml_test, unterminated_string)
{
    auto result = toml::deserialize(make_data(R"(key = "unterminated)"));
    EXPECT_FALSE(result.has_value());
}

TEST(toml_test, invalid_number)
{
    auto result = toml::deserialize(make_data("key = 1.2.3"));
    EXPECT_FALSE(result.has_value());
}

TEST(toml_test, numbers_with_a_leading_zero_or_a_bare_decimal_point)
{
    const std::vector<std::pair<const char*, const char*>> rejected = {
        { "a = 01", "Leading zero in a number" },
        { "a = +01", "Leading zero in a number" },
        { "a = -01", "Leading zero in a number" },
        { "a = 00", "Leading zero in a number" },
        { "a = 00.5", "Leading zero in a number" },
        { "a = 01.5", "Leading zero in a number" },
        { "a = 1.", "Expected a digit after '.'" },
        { "a = 0.", "Expected a digit after '.'" },
        { "a = -1.", "Expected a digit after '.'" },
        { "a = 1.e5", "Expected a digit after '.'" },
        { "a = -.5", "Invalid number format" },
        { "a = +.5", "Invalid number format" },
        { "a = 1e", "Expected a digit in the exponent" },
        { "a = 1e+", "Expected a digit in the exponent" },
        { "a = 1.5E-", "Expected a digit in the exponent" },
    };
    for (const auto& [text, fault] : rejected) {
        auto result = toml::deserialize(make_data(text));
        EXPECT_FALSE(result.has_value()) << text;
        if (! result.has_value()) {
            EXPECT_EQ(result.error(), std::errc::invalid_argument) << text;
            EXPECT_NE(result.error().detail().find(fault), std::string::npos) << text << ": " << result.error().detail();
        }
    }

    for (const char* text : { "a = 0", "a = -0", "a = +0", "a = 0.5", "a = -0.5", "a = 10", "a = 1e05", "a = 0e0", "a = 1.5e-05" }) {
        EXPECT_TRUE(toml::deserialize(make_data(text)).has_value()) << text;
    }
}

TEST(toml_test, inline_tables_stay_on_one_line)
{
    for (const char* text : { "a = {x = 1\n, y = 2}", "a = {x = 1\n}", "a = {x = 1\r\n}", "a = {x = 1 # c\n}" }) {
        auto result = toml::deserialize(make_data(text));
        EXPECT_FALSE(result.has_value()) << text;
        if (! result.has_value()) {
            EXPECT_EQ(result.error(), std::errc::invalid_argument) << text;
            EXPECT_NE(result.error().detail().find("An inline table must stay on one line"), std::string::npos) << text << ": " << result.error().detail();
        }
    }

    for (const char* text : { "a = {x = 1, y = 2}", "a = { x = 1 }", "a = {x = [1,\n2]}" }) {
        EXPECT_TRUE(toml::deserialize(make_data(text)).has_value()) << text;
    }
}

TEST(toml_test, missing_equals)
{
    auto result = toml::deserialize(make_data("key value"));
    EXPECT_FALSE(result.has_value());
}

TEST(toml_test, invalid_array)
{
    auto result = toml::deserialize(make_data("arr = [1, 2,"));
    EXPECT_FALSE(result.has_value());
}

TEST(toml_test, a_parse_error_names_the_line_the_column_and_the_fault)
{
    auto result = toml::deserialize(make_data("a = 1\nb 2\n"));
    ASSERT_FALSE(result.has_value());

    const std::string code_message = std::make_error_code(std::errc::invalid_argument).message();
    EXPECT_EQ(result.error(), std::errc::invalid_argument);
    EXPECT_EQ(result.error().detail(), "line 2, column 3: Expected '='");
    EXPECT_EQ(result.error().message(), code_message + ": line 2, column 3: Expected '='");
}

TEST(toml_test, parse_errors_on_different_lines_name_their_own_line)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        { "= 1\n", "line 1, " },
        { "a=1\nb=2\nc=3\nd=4\ne=5\nf=6\n]]]\n", "line 7, " },
        { "a = \"oops\n", "line 1, " },
        { "a = 1\n!!!\n", "line 2, " },
    };
    for (const auto& [content, line] : cases) {
        auto result = toml::deserialize(make_data(content));
        ASSERT_FALSE(result.has_value()) << content;
        EXPECT_TRUE(result.error().detail().starts_with(line)) << content << result.error().detail();
    }
}

TEST(toml_test, a_key_or_table_defined_twice_is_named_where_it_starts)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        { "a = 1\na = 2\n", "line 2, column 1: Key defined twice" },
        { "[t]\nx = 1\n  x = 2\n", "line 3, column 3: Key defined twice" },
        { "t = { a = 1, a = 2 }\n", "line 1, column 14: Key defined twice" },
        { "[a]\nx = 1\n[a]\ny = 2\nz = 3\n", "line 3, column 1: Table defined twice" },
        { "[a.b]\nx = 1\n[a]\nb = 2\n", "line 4, column 1: Key defined twice" },
        { "t = 1\n[t]\nq = 1\n", "line 2, column 1: Table header names a key that is not a table" },
    };
    for (const auto& [content, detail] : cases) {
        auto result = toml::deserialize(make_data(content));
        ASSERT_FALSE(result.has_value()) << content;
        EXPECT_EQ(result.error().detail(), detail) << content;
    }
}

// A basic string names its kind when it fails, as a value and as a key.
TEST(toml_test, basic_strings_name_their_kind_when_they_fail)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        { "x = \"a", "line 1, column 7: Unterminated string" },
        { "x = \"a\x01\"\n", "line 1, column 7: Control character in string" },
        { "\"a\x01\" = 1\n", "line 1, column 3: Control character in quoted key" },
    };
    for (const auto& [content, detail] : cases) {
        auto invalid = toml::deserialize(make_data(content));
        ASSERT_FALSE(invalid.has_value()) << content;
        EXPECT_EQ(invalid.error().detail(), detail) << content;
    }
}

// A literal string reads its characters as they are, with no escapes, as a
// value and as a key.
TEST(toml_test, literal_strings)
{
    auto result = toml::deserialize(make_data("path = 'C:\\Users\\a'\nquote = '\"'\nempty = ''\n'a b'.c = 1\n['t.u']\nx = 1\n"));
    ASSERT_TRUE(result.has_value()) << result.error().detail();
    auto& dict = result.value();
    EXPECT_EQ(std::string(dict["path"].as<string>()), "C:\\Users\\a");
    EXPECT_EQ(std::string(dict["quote"].as<string>()), "\"");
    EXPECT_EQ(std::string(dict["empty"].as<string>()), "");
    EXPECT_EQ(dict["a b"].as<dictionary>()["c"].as<number>(), number{ 1 });
    EXPECT_EQ(dict["t.u"].as<dictionary>()["x"].as<number>(), number{ 1 });

    const std::vector<std::pair<std::string, std::string>> cases = {
        { "x = 'a\n", "line 1, column 7: Control character in literal string" },
        { "x = 'a", "line 1, column 7: Unterminated literal string" },
        { "x = 'a\x01'\n", "line 1, column 7: Control character in literal string" },
        { "'a\n = 1\n", "line 1, column 3: Control character in literal key" },
    };
    for (const auto& [content, detail] : cases) {
        auto invalid = toml::deserialize(make_data(content));
        ASSERT_FALSE(invalid.has_value()) << content;
        EXPECT_EQ(invalid.error().detail(), detail) << content;
    }
}

// A multi-line string drops a newline right after its opening delimiter, and
// a basic one also drops the whitespace after a backslash that ends a line.
TEST(toml_test, multi_line_strings)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        { "x = \"\"\"a\"\"\"\n", "a" },
        { "x = \"\"\"\na\nb\"\"\"\n", "a\nb" },
        { "x = \"\"\"\r\na\r\nb\"\"\"\n", "a\r\nb" },
        { "x = \"\"\"a\\tb\\u00e9\"\"\"\n", "a\tb\xc3\xa9" },
        { "x = \"\"\"a \\\n   \n  b\"\"\"\n", "a b" },
        { "x = \"\"\"a \\  \r\n  b\"\"\"\n", "a b" },
        { "x = \"\"\"a\"b\"\"c\"\"\"\n", R"(a"b""c)" },
        { "x = \"\"\"a\"\"\"\"\"\n", "a\"\"" },
        { "x = \"\"\"\"\"\"\n", "" },
        { "x = '''a\\b'''\n", "a\\b" },
        { "x = '''\nC:\\Users\n'''\n", "C:\\Users\n" },
        { "x = '''a'b''c''''\n", "a'b''c'" },
        { "x = '''\ta'''\n", "\ta" },
    };
    for (const auto& [content, expected] : cases) {
        auto result = toml::deserialize(make_data(content));
        ASSERT_TRUE(result.has_value()) << content << result.error().detail();
        EXPECT_EQ(std::string(result.value()["x"].as<string>()), expected) << content;
    }

    const std::vector<std::pair<std::string, std::string>> invalid_cases = {
        { "x = \"\"\"a\n", "line 2, column 1: Unterminated multi-line string" },
        { "x = '''a", "line 1, column 9: Unterminated multi-line literal string" },
        { "x = \"\"\"a\x01\"\"\"\n", "line 1, column 9: Control character in multi-line string" },
        { "x = '''a\rb'''\n", "line 1, column 9: Control character in multi-line literal string" },
        { "x = \"\"\"a\\q\"\"\"\n", "line 1, column 10: Invalid escape sequence" },
        { R"(x = """a\)", "line 1, column 10: Unterminated multi-line string" },
        { R"(x = """a\   )", "line 1, column 13: Unterminated multi-line string" },
        { "x = \"\"\"a\"\"\"\"\"\"\n", "line 1, column 14: Expected a newline" },
    };
    for (const auto& [content, detail] : invalid_cases) {
        auto invalid = toml::deserialize(make_data(content));
        ASSERT_FALSE(invalid.has_value()) << content;
        EXPECT_EQ(invalid.error().detail(), detail) << content;
    }
}

// A dotted key creates the tables before its last part, which later dotted
// keys in the same table can add to, as TOML v1.0.0 says.
TEST(toml_test, dotted_keys_create_tables)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        { "a.b = 1\na.c = 2\n", "a = {b = 1, c = 2}\n" },
        { "a . b = 1\n", "a = {b = 1}\n" },
        { "\"a.b\".c = 1\n", "\"a.b\" = {c = 1}\n" },
        { "[t]\na.b.c = 1\na.d = 2\n", "t = {a = {b = {c = 1}, d = 2}}\n" },
        { "x = {a.b = 1, a.c = 2}\n", "x = {a = {b = 1, c = 2}}\n" },
        { "a.b = 1\n[a.c]\nx = 1\n", "a = {b = 1, c = {x = 1}}\n" },
        { "[fruit]\napple.color = 1\napple.taste.sweet = true\n[fruit.apple.texture]\nsmooth = true\n", "fruit = {apple = {color = 1, taste = {sweet = true}, texture = {smooth = true}}}\n" },
    };
    for (const auto& [content, expected_text] : cases) {
        auto result = toml::deserialize(make_data(content));
        ASSERT_TRUE(result.has_value()) << content << result.error().detail();
        auto expected = toml::deserialize(make_data(expected_text));
        ASSERT_TRUE(expected.has_value()) << expected_text;
        EXPECT_EQ(result.value(), expected.value()) << content;
    }
}

// A dotted key cannot add to a table that a header or an inline table
// defined, and a header cannot name a table that dotted keys defined.
TEST(toml_test, dotted_keys_do_not_redefine_tables)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        { "a = 1\na.b = 2\n", "line 2, column 1: Key defined twice" },
        { "a.b = 1\na = 2\n", "line 2, column 1: Key defined twice" },
        { "a.b = 1\na.b = 2\n", "line 2, column 1: Key defined twice" },
        { "a = {}\na.b = 1\n", "line 2, column 1: Key defined twice" },
        { "x = {a = {}, a.b = 1}\n", "line 1, column 14: Key defined twice" },
        { "[a.b.c]\nz = 9\n[a]\nb.c.t = 1\n", "line 4, column 1: Key defined twice" },
        { "a.b = 1\n[a]\n", "line 2, column 1: Table defined twice" },
        { "[fruit]\napple.color = 1\n[fruit.apple]\n", "line 3, column 1: Table defined twice" },
        { "[fruit]\napple.taste.sweet = true\n[fruit.apple.taste]\n", "line 3, column 1: Table defined twice" },
    };
    for (const auto& [content, detail] : cases) {
        auto result = toml::deserialize(make_data(content));
        ASSERT_FALSE(result.has_value()) << content;
        EXPECT_EQ(result.error().detail(), detail) << content;
    }
}

TEST(toml_test, input_that_is_not_utf8_has_a_detail)
{
    auto result = toml::deserialize(make_data("key = \"\xff\""));
    ASSERT_FALSE(result.has_value());

    EXPECT_EQ(result.error(), std::errc::invalid_argument);
    EXPECT_FALSE(result.error().detail().empty());
}

TEST(toml_test, invalid_utf8)
{
    const std::vector<std::string> invalid = {
        "key = \"\xff\xfe\"",          // bytes that never appear in UTF-8
        "key = \"\x80\"",              // continuation byte without a lead
        "key = \"\xe4\xb8\"",          // sequence cut short by the quote
        "key = 1 # \xe4\xb8",          // sequence cut short by the end of input
        "key = \"\xc0\xaf\"",          // overlong encoding of '/'
        "key = \"\xc1\xbf\"",          // overlong encoding of U+007F
        "key = \"\xe0\x9f\xbf\"",      // overlong encoding of U+07FF
        "key = \"\xf0\x8f\xbf\xbf\"",  // overlong encoding of U+FFFF
        "key = \"\xed\xa0\x80\"",      // surrogate U+D800
        "key = \"\xf4\x90\x80\x80\"",  // beyond U+10FFFF
        "key = \"\xf5\x80\x80\x80\"",  // lead byte beyond U+10FFFF
        "key = 1 # \xff\n",            // in a comment
    };
    for (const auto& content : invalid) {
        auto result = toml::deserialize(make_data(content));
        EXPECT_FALSE(result.has_value()) << content;
        if (! result.has_value()) {
            EXPECT_EQ(result.error(), std::errc::invalid_argument) << content;
        }
    }
}

TEST(toml_test, control_characters)
{
    // '@' marks where the character goes in each form.
    const std::vector<std::pair<std::string, std::string>> forms = {
        { "string", "key = \"a@b\"\n" },
        { "quoted key", "\"a@b\" = 1\n" },
        { "comment", "key = 1 # a@b\n" },
    };
    const auto with = [](std::string form, char c) {
        form[form.find('@')] = c;
        return form;
    };

    for (const auto& [name, form] : forms) {
        SCOPED_TRACE(name);

        EXPECT_TRUE(toml::deserialize(make_data(with(form, '\t'))).has_value());

        for (const char c : { '\x00', '\x01', '\x08', '\n', '\x0b', '\r', '\x1f', '\x7f' }) {
            if ((name == "comment") && (c == '\n')) {
                continue;  // a newline ends a comment
            }
            SCOPED_TRACE(static_cast<int>(c));
            auto result = toml::deserialize(make_data(with(form, c)));
            EXPECT_FALSE(result.has_value());
            if (! result.has_value()) {
                EXPECT_EQ(result.error(), std::errc::invalid_argument);
            }
        }
    }

    EXPECT_TRUE(toml::deserialize(make_data("key = 1 # a\r\n")).has_value());
}

TEST(toml_test, control_characters_outside_strings)
{
    // '@' marks where the character goes in each form. Tab is whitespace in
    // all of them.
    const std::vector<std::pair<std::string, std::string>> forms = {
        { "before equals", "key@= 1\n" },
        { "after equals", "key =@1\n" },
        { "after value", "key = 1@\n" },
        { "own line", "@\nkey = 1\n" },
        { "after table header", "[t]@\nkey = 1\n" },
        { "in array", "key = [1,@2]\n" },
        { "in inline table", "key = { a = 1,@b = 2 }\n" },
        { "end of document", "key = 1\n@" },
        { "comment line", "# a@b\nkey = 1\n" },
        { "comment in array", "key = [1, # a@b\n2]\n" },
        { "comment at end of document", "key = 1 # a@b" },
    };
    const auto with = [](std::string form, char c) {
        form[form.find('@')] = c;
        return form;
    };

    for (const auto& [name, form] : forms) {
        SCOPED_TRACE(name);

        EXPECT_TRUE(toml::deserialize(make_data(with(form, '\t'))).has_value());

        for (const char c : { '\x00', '\x01', '\x08', '\x0b', '\x0c', '\r', '\x1f', '\x7f' }) {
            if ((c == '\r') && (form[form.find('@') + 1] == '\n')) {
                continue;  // a CRLF line ending
            }
            SCOPED_TRACE(static_cast<int>(c));
            auto result = toml::deserialize(make_data(with(form, c)));
            EXPECT_FALSE(result.has_value());
            if (! result.has_value()) {
                EXPECT_EQ(result.error(), std::errc::invalid_argument);
            }
        }
    }
}

TEST(toml_test, crlf_line_endings)
{
    auto result = toml::deserialize(make_data("# head\r\nkey = 1 # tail\r\n\r\n[t]\r\nitems = [\r\n  1,\r\n  2\r\n]\r\n"));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    EXPECT_EQ(dict["key"].as<number>(), number{ "1" });
    EXPECT_EQ(dict["t"].as<dictionary>()["items"].as<array>().length(), 2u);
}

TEST(toml_test, utf8_boundaries)
{
    // U+0080, U+0800, U+D7FF, U+E000, U+10000 and U+10FFFF: the edges of
    // the ranges the check narrows.
    const std::vector<std::string> valid = {
        "\xc2\x80",
        "\xe0\xa0\x80",
        "\xed\x9f\xbf",
        "\xee\x80\x80",
        "\xf0\x90\x80\x80",
        "\xf4\x8f\xbf\xbf",
    };
    for (const auto& text : valid) {
        auto result = toml::deserialize(make_data("key = \"" + text + "\""));
        ASSERT_TRUE(result.has_value()) << text;
        EXPECT_EQ(std::string(result.value()["key"].as<string>()), text);
    }
}

// Edge Cases
TEST(toml_test, whitespace_handling)
{
    const std::string toml_content = R"(
   key1   =   "value1"
	key2	=	42
)";

    auto result = toml::deserialize(make_data(toml_content));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    EXPECT_EQ(std::string(dict["key1"].as<string>()), "value1");
    EXPECT_EQ(dict["key2"].as<number>(), number{ "42" });
}

TEST(toml_test, empty_values)
{
    const std::string toml_content = R"(
empty_string = ""
empty_array = []
)";

    auto result = toml::deserialize(make_data(toml_content));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    EXPECT_EQ(std::string(dict["empty_string"].as<string>()), "");
    EXPECT_TRUE(dict["empty_array"].as<array>().empty());
}

TEST(toml_test, unicode_strings)
{
    auto result = toml::deserialize(make_data(R"(unicode = "Hello, 世界! 🌍")"));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    EXPECT_EQ(std::string(dict["unicode"].as<string>()), "Hello, 世界! 🌍");
}

// Serialization Error Tests
TEST(toml_test, serialize_empty_dictionary)
{
    const dictionary empty_dict;
    auto result = toml::serialize(empty_dict);
    EXPECT_TRUE(result.has_value());
    EXPECT_TRUE(result.value().empty());
}

TEST(toml_test, serialize_rejects_invalid_utf8)
{
    const std::string bad = "\xff";

    dictionary in_value;
    in_value["key"] = value(string{ bad });

    dictionary in_key;
    in_key[bad] = value(number{ "1" });

    dictionary in_array;
    array items;
    items.append(value(string{ bad }));
    in_array["items"] = value(items);

    dictionary in_table;
    dictionary nested;
    nested["key"] = value(number{ "1" });
    in_table[bad] = value(nested);

    for (const auto* dict : { &in_value, &in_key, &in_array, &in_table }) {
        auto result = toml::serialize(*dict);
        EXPECT_FALSE(result.has_value());
        if (! result.has_value()) {
            EXPECT_EQ(result.error(), std::errc::operation_not_supported);
        }
    }
}

TEST(toml_test, serialize_rejects_nan)
{
    const std::vector<std::pair<std::string, std::function<dictionary(const number&)>>> shapes = {
        { "value",
          [](const number& n) {
        dictionary d;
        d["n"] = value(n);
        return d;
    } },
        { "array element",
          [](const number& n) {
        array items;
        items.append(value(number{ "1" }));
        items.append(value(n));
        dictionary d;
        d["items"] = value(items);
        return d;
    } },
        { "nested table",
          [](const number& n) {
        dictionary nested;
        nested["n"] = value(n);
        dictionary d;
        d["table"] = value(nested);
        return d;
    } },
    };

    for (const auto& [shape, make] : shapes) {
        SCOPED_TRACE(shape);

        // The same shape with a number in place of the NaN is written.
        EXPECT_TRUE(toml::serialize(make(number{ "2" })).has_value());

        for (const auto& nan : { number::nan(), number{ "abc" } }) {
            auto result = toml::serialize(make(nan));
            EXPECT_FALSE(result.has_value());
            if (! result.has_value()) {
                EXPECT_EQ(result.error(), std::errc::operation_not_supported);
            }
        }
    }
}

TEST(toml_test, serialize_failures_say_why)
{
    dictionary with_nan;
    with_nan["n"] = value(number::nan());
    auto nan_result = toml::serialize(with_nan);
    ASSERT_FALSE(nan_result.has_value());
    EXPECT_EQ(nan_result.error(), std::errc::operation_not_supported);
    EXPECT_EQ(nan_result.error().detail(), "NaN cannot be written as a TOML value");

    dictionary with_invalid_utf8;
    with_invalid_utf8["s"] = value(string{ std::string{ "\xff" } });
    auto utf8_result = toml::serialize(with_invalid_utf8);
    ASSERT_FALSE(utf8_result.has_value());
    EXPECT_EQ(utf8_result.error(), std::errc::operation_not_supported);
    EXPECT_FALSE(utf8_result.error().detail().empty());
}

namespace {

// A document of the given number of tables nested in one another, the
// document's own table counting as one.
dictionary nested_tables(const int count)
{
    dictionary result;
    result["x"] = value(number{ "1" });
    for (int i = 1; i < count; ++i) {
        dictionary outer;
        outer["k"] = value(result);
        result = outer;
    }
    return result;
}

// A document whose key x holds the given number of arrays nested in one another.
dictionary nested_arrays_under_x(const int count)
{
    array inner;
    for (int i = 1; i < count; ++i) {
        array outer;
        outer.append(value(inner));
        inner = outer;
    }
    dictionary result;
    result["x"] = value(inner);
    return result;
}

// A document of the given number of arrays of tables nested in one another,
// each array holding one table.
dictionary nested_arrays_of_tables(const int count)
{
    dictionary result;
    result["x"] = value(number{ "1" });
    for (int i = 0; i < count; ++i) {
        dictionary outer;
        outer["k"] = value(array{ value(result) });
        result = outer;
    }
    return result;
}

// What serialize() refuses the document with, or "" when it writes it.
std::string write_refusal(const dictionary& document)
{
    const auto result = toml::serialize(document);
    if (result) {
        return "";
    }
    EXPECT_EQ(result.error(), std::errc::operation_not_supported);
    return result.error().detail();
}

}  // namespace

// serialize() writes only what deserialize() reads back, so it nests tables
// and arrays 128 deep at most too.
TEST(toml_test, serialize_nests_to_a_depth_of_128)
{
    const std::string too_deep = "tables and arrays are nested deeper than 128";

    EXPECT_EQ(write_refusal(nested_tables(128)), "");
    EXPECT_EQ(write_refusal(nested_tables(129)), too_deep);

    // The document's own table and 127 arrays
    EXPECT_EQ(write_refusal(nested_arrays_under_x(127)), "");
    EXPECT_EQ(write_refusal(nested_arrays_under_x(128)), too_deep);

    // Each array of tables and each table in it is a level: 1 + 2 * 63 = 127
    EXPECT_EQ(write_refusal(nested_arrays_of_tables(63)), "");
    EXPECT_EQ(write_refusal(nested_arrays_of_tables(64)), too_deep);

    // A table in an array that also holds a number is written inline.
    dictionary inline_tables;
    inline_tables["x"] = value(array{ value(number{ "1" }), value(nested_tables(126)) });
    EXPECT_EQ(write_refusal(inline_tables), "");
    inline_tables["x"] = value(array{ value(number{ "1" }), value(nested_tables(127)) });
    EXPECT_EQ(write_refusal(inline_tables), too_deep);

    const auto deepest = toml::serialize(nested_tables(128));
    ASSERT_TRUE(deepest.has_value());
    const auto read_back = toml::deserialize(*deepest);
    ASSERT_TRUE(read_back.has_value()) << read_back.error().detail();
    EXPECT_EQ(*read_back, nested_tables(128));
}

TEST(toml_test, serialize_writes_integers_outside_64_bits_as_floats)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        { "9223372036854775807", "n = 9223372036854775807\n" },
        { "-9223372036854775808", "n = -9223372036854775808\n" },
        { "9223372036854775808", "n = 9223372036854775808.0\n" },
        { "-9223372036854775809", "n = -9223372036854775809.0\n" },
        { "1e30", "n = 1000000000000000000000000000000.0\n" },
        { "9223372036854775808.5", "n = 9223372036854775808.5\n" },
    };

    for (const auto& [text, expected] : cases) {
        SCOPED_TRACE(text);
        dictionary d;
        d["n"] = value(number{ text });

        auto written = toml::serialize(d);
        ASSERT_TRUE(written.has_value());
        EXPECT_EQ(std::string(*written), expected);

        auto read = toml::deserialize(*written);
        ASSERT_TRUE(read.has_value());
        EXPECT_EQ((*read)["n"].as<number>(), number{ text });
    }
}

TEST(toml_test, serialize_writes_back_a_large_float_it_read)
{
    const std::string document = "x = 10000000000000000000.0\n";

    auto read = toml::deserialize(data{ document });
    ASSERT_TRUE(read.has_value());

    auto written = toml::serialize(*read);
    ASSERT_TRUE(written.has_value());
    EXPECT_EQ(std::string(*written), document);
}

// A float keeps a fractional part when its value is integral, so it reads
// back as a float.
TEST(toml_test, serialize_writes_back_a_float_with_an_integral_value)
{
    const std::string document = "a = 1.0\nb = 100.0\nc = 0.0\nd = 1.25\ne = 1\nf = 100\n";

    auto read = toml::deserialize(data{ "a = 1.0\nb = 1e2\nc = 0.0\nd = 1.25\ne = 1\nf = 100\n" });
    ASSERT_TRUE(read.has_value());

    auto written = toml::serialize(*read);
    ASSERT_TRUE(written.has_value());
    EXPECT_EQ(std::string(*written), document);

    dictionary made;
    made["a"] = value(number{ 1.0 });
    made["b"] = value(number{ "1.5" } * number{ 2 });
    made["c"] = value(number{ 2 } * number{ 2 });
    made["d"] = value(number{ 1 } / number{ 4 } * number{ 4 });
    auto made_written = toml::serialize(made);
    ASSERT_TRUE(made_written.has_value());
    EXPECT_EQ(std::string(*made_written), "a = 1.0\nb = 3.0\nc = 4\nd = 1.0\n");
}

// Performance and Large Data Tests
TEST(toml_test, large_document)
{
    std::ostringstream toml_stream;

    // Generate a large TOML document
    for (int i = 0; i < 100; ++i) {
        toml_stream << "key" << i << " = " << i << "\n";
    }

    const std::string large_toml = toml_stream.str();
    auto result = toml::deserialize(make_data(large_toml));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    EXPECT_EQ(dict.size(), 100u);
    EXPECT_EQ(dict["key0"].as<number>(), number{ "0" });
    EXPECT_EQ(dict["key99"].as<number>(), number{ "99" });
}

// Additional tests for improved coverage
TEST(toml_test, detailed_type_validation)
{
    auto result = toml::deserialize(make_data("key = \"value\""));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    EXPECT_EQ(dict.size(), 1u);
    EXPECT_TRUE(dict.contains("key"));
    auto value_obj = dict["key"];
    EXPECT_TRUE(value_obj.is<string>());
    auto str_value = value_obj.as<string>();
    EXPECT_EQ(std::string(str_value), "value");
}

TEST(toml_test, detailed_number_validation)
{
    auto result = toml::deserialize(make_data("number = 42"));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    EXPECT_TRUE(dict.contains("number"));
    auto value_obj = dict["number"];
    EXPECT_TRUE(value_obj.is<number>());
    auto num_value = value_obj.as<number>();
    EXPECT_EQ(num_value, number{ "42" });
}

TEST(toml_test, detailed_boolean_validation)
{
    auto result = toml::deserialize(make_data("flag = true"));
    ASSERT_TRUE(result.has_value());

    auto& dict = result.value();
    EXPECT_TRUE(dict.contains("flag"));
    auto value_obj = dict["flag"];
    EXPECT_TRUE(value_obj.is<boolean>());
    auto bool_value = value_obj.as<boolean>();
    EXPECT_TRUE(bool_value);
}

namespace {

std::vector<std::string> keys_of(const dross::dictionary& entries)
{
    std::vector<std::string> keys;
    for (const auto& [key, held] : entries) {
        keys.push_back(key);
    }
    return keys;
}

}  // namespace

TEST(toml_test, keys_are_read_in_the_order_the_document_names_them)
{
    const auto read = dross::toml::deserialize(dross::data{ "version = 1\n"
                                                            "name = \"x\"\n"
                                                            "site.url = \"u\"\n"
                                                            "license = \"MIT\"\n"
                                                            "site.alt = \"v\"\n"
                                                            "point = { y = 1, x.b = 2, x.a = 3, w = 4 }\n"
                                                            "[tool.zeta]\n"
                                                            "[[bin]]\n"
                                                            "path = \"p\"\n"
                                                            "name = \"n\"\n"
                                                            "[about]\n"
                                                            "[tool.alpha]\n"
                                                            "[tool]\n"
                                                            "last = 1\n"
                                                            "[[bin]]\n" });
    ASSERT_TRUE(read.has_value()) << read.error().message();
    using keys = std::vector<std::string>;
    EXPECT_EQ(keys_of(*read), (keys{ "version", "name", "site", "license", "point", "tool", "bin", "about" }));
    EXPECT_EQ(keys_of(*(*read)["site"].get_if<dross::dictionary>()), (keys{ "url", "alt" }));
    const auto& point = *(*read)["point"].get_if<dross::dictionary>();
    EXPECT_EQ(keys_of(point), (keys{ "y", "x", "w" }));
    EXPECT_EQ(keys_of(*point["x"].get_if<dross::dictionary>()), (keys{ "b", "a" }));
    EXPECT_EQ(keys_of(*(*read)["tool"].get_if<dross::dictionary>()), (keys{ "zeta", "alpha", "last" }));
    const auto& bins = *(*read)["bin"].get_if<dross::array>();
    ASSERT_EQ(bins.length(), 2U);
    EXPECT_EQ(keys_of(*bins[0].get_if<dross::dictionary>()), (keys{ "path", "name" }));
}

TEST(toml_test, keys_are_written_in_order_with_headers_after_the_others)
{
    dross::dictionary table;
    table["z"] = 1;
    table["a"] = 2;
    dross::dictionary document;
    document["package"] = table;
    document["version"] = 1;
    document["inline"] = dross::array{ dross::value{ 0 }, dross::value{ table } };
    document["bin"] = dross::array{ dross::value{ table } };
    document["name"] = "x";
    document["about"] = table;

    const auto written = dross::toml::serialize(document);
    ASSERT_TRUE(written.has_value()) << written.error().message();
    EXPECT_EQ(static_cast<std::string>(*written), "version = 1\n"
                                                  "inline = [0, {z = 1, a = 2}]\n"
                                                  "name = \"x\"\n"
                                                  "\n[package]\nz = 1\na = 2\n"
                                                  "\n[[bin]]\nz = 1\na = 2\n"
                                                  "\n[about]\nz = 1\na = 2\n");
}
