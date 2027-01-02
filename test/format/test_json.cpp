#include "dross/format/json.h"
#include "dross/type/array.h"
#include "dross/type/data.h"
#include "dross/type/dictionary.h"
#include "dross/type/number.h"
#include "dross/type/timestamp.h"
#include "dross/type/value.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

using dross::json::layout;

// The escape for a code unit given as four hexadecimal digits.
std::string escape(const std::string_view hex)
{
    return std::string{ '\\', 'u' } + std::string{ hex };
}

std::string quoted(const std::string& text)
{
    return '"' + text + '"';
}

std::string nested_arrays(const std::size_t depth)
{
    return std::string(depth, '[') + std::string(depth, ']');
}

dross::value read(const std::string& text)
{
    return dross::json::deserialize(text).value();
}

// Why text is refused. Laying it out is refused for the same reason.
std::string refusal(const std::string& text)
{
    const auto result = dross::json::deserialize(text);
    if (result) {
        return "(read)";
    }
    EXPECT_EQ(result.error(), std::errc::invalid_argument);
    const auto formatted = dross::json::format(text, layout{});
    EXPECT_FALSE(formatted.has_value());
    if (! formatted) {
        EXPECT_EQ(formatted.error().detail(), result.error().detail());
    }
    return result.error().detail();
}

std::string written(const dross::value& input, const layout& arrangement = {})
{
    return dross::json::serialize(input, arrangement).value();
}

// Why input is not written.
std::string write_refusal(const dross::value& input)
{
    const auto result = dross::json::serialize(input);
    if (result) {
        return "(written)";
    }
    EXPECT_EQ(result.error(), std::errc::operation_not_supported);
    return result.error().detail();
}

std::string formatted(const std::string& text, const layout& arrangement)
{
    return dross::json::format(text, arrangement).value();
}

}  // namespace

TEST(json_deserialize_test, any_kind_can_be_the_whole_text)
{
    EXPECT_EQ(read("null"), dross::value{});
    EXPECT_EQ(read("true"), dross::value{ true });
    EXPECT_EQ(read("false"), dross::value{ false });
    EXPECT_EQ(read("12"), dross::value{ 12 });
    EXPECT_EQ(read(quoted("text")), dross::value{ "text" });
    EXPECT_EQ(read("[]"), dross::value{ dross::array{} });
    EXPECT_EQ(read("{}"), dross::value{ dross::dictionary{} });
}

TEST(json_deserialize_test, whitespace_can_be_around_every_part)
{
    const dross::value result = read(" { \"a\" : [ 1 , true ] ,\n\t\"b\" : { } , \"c\" : [ ] }\r\n");

    EXPECT_EQ(written(result), R"({"a":[1,true],"b":{},"c":[]})");
}

TEST(json_deserialize_test, members_keep_the_order_of_the_text)
{
    EXPECT_EQ(written(read(R"({"z":1,"a":{"y":2,"b":3},"m":4})")), R"({"z":1,"a":{"y":2,"b":3},"m":4})");
}

TEST(json_deserialize_test, every_digit_of_a_number_is_kept)
{
    EXPECT_EQ(written(read("123456789012345678901234567890")), "123456789012345678901234567890");
    EXPECT_EQ(written(read("-0.1234567890123456789012345678901")), "-0.1234567890123456789012345678901");
    const std::string long_integer(5000, '7');
    EXPECT_EQ(written(read(long_integer)), long_integer);
}

TEST(json_deserialize_test, a_number_is_read_as_what_it_is_not_as_it_is_written)
{
    EXPECT_EQ(written(read("1.10")), "1.1");
    EXPECT_EQ(written(read("1e3")), "1000.0");
    EXPECT_EQ(written(read("1E-3")), "0.001");
    EXPECT_EQ(written(read("-12.50e+3")), "-12500.0");
}

TEST(json_deserialize_test, a_fraction_or_an_exponent_makes_a_floating_point_number)
{
    EXPECT_FALSE(read("1").as<dross::number>()->is_floating_point());
    EXPECT_TRUE(read("1.0").as<dross::number>()->is_floating_point());
    EXPECT_TRUE(read("1e3").as<dross::number>()->is_floating_point());
}

TEST(json_deserialize_test, numbers_outside_the_grammar_are_refused)
{
    EXPECT_EQ(refusal("01"), "line 1, column 1: a number has a leading zero");
    EXPECT_EQ(refusal("-01"), "line 1, column 1: a number has a leading zero");
    EXPECT_EQ(refusal("1."), "line 1, column 3: expected a digit after '.'");
    EXPECT_EQ(refusal("1.e3"), "line 1, column 3: expected a digit after '.'");
    EXPECT_EQ(refusal("1e"), "line 1, column 3: expected a digit in the exponent");
    EXPECT_EQ(refusal("1e+"), "line 1, column 4: expected a digit in the exponent");
    EXPECT_EQ(refusal("-"), "line 1, column 2: expected a digit after '-'");
    EXPECT_EQ(refusal("+1"), "line 1, column 1: expected a value");
    EXPECT_EQ(refusal(".5"), "line 1, column 1: expected a value");
    EXPECT_EQ(refusal("0x10"), "line 1, column 2: unexpected text after the value");
    EXPECT_EQ(refusal("NaN"), "line 1, column 1: expected a value");
    EXPECT_EQ(refusal("-Infinity"), "line 1, column 2: expected a digit after '-'");
}

TEST(json_deserialize_test, a_number_that_expands_too_far_is_refused)
{
    EXPECT_EQ(written(read("1e4095")), "1" + std::string(4095, '0') + ".0");
    const auto result = dross::json::deserialize("[1, 1e5000]");
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().detail(), "line 1, column 5: a number expands past 4096 digits");
}

// A few characters stand for thousands, so many such numbers would take far
// more memory than the text.
TEST(json_deserialize_test, numbers_expand_up_to_a_limit_in_all)
{
    const auto repeated = [](const std::string& number, const std::size_t count) {
        std::string text = "[" + number;
        for (std::size_t i = 1; i < count; ++i) {
            text += "," + number;
        }
        return text + "]";
    };
    // Each is expanded by 4090 characters, and 4102 of them by 16777180.
    EXPECT_TRUE(dross::json::deserialize(repeated("1e4095", 4102)).has_value());
    const auto result = dross::json::deserialize(repeated("1e4095", 4103));
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().detail(), "line 1, column 28716: exponents expand the numbers by more than 16777216 characters in all");
    EXPECT_FALSE(dross::json::deserialize(repeated("1E-4090", 4200)).has_value());

    EXPECT_TRUE(dross::json::format(repeated("1e4095", 4103), layout{}).has_value());
    EXPECT_TRUE(dross::json::deserialize(repeated("1" + std::string(4095, '0'), 4103)).has_value());
}

TEST(json_deserialize_test, escapes_are_resolved)
{
    EXPECT_EQ(read(R"("a\"b\\c\/d\b\f\n\r\t")"), dross::value{ "a\"b\\c/d\b\f\n\r\t" });
    EXPECT_EQ(read(quoted(escape("0041") + escape("00e9") + escape("3042"))), dross::value{ "A\xC3\xA9\xE3\x81\x82" });
    EXPECT_EQ(read(quoted(escape("D83D") + escape("de00"))), dross::value{ "\xF0\x9F\x98\x80" });
    EXPECT_EQ(read(quoted(escape("dbff") + escape("dfff"))), dross::value{ "\xF4\x8F\xBF\xBF" });
    EXPECT_EQ(read(quoted("a" + escape("0000") + "b")), (dross::value{ std::string{ "a\0b", 3 } }));
}

TEST(json_deserialize_test, half_of_a_surrogate_pair_is_refused)
{
    const std::string reason = "line 1, column 3: a \\u escape is half of a surrogate pair";
    EXPECT_EQ(refusal(quoted("a" + escape("D83D"))), reason);
    EXPECT_EQ(refusal(quoted("a" + escape("D83D") + "b")), reason);
    EXPECT_EQ(refusal(quoted("a" + escape("D83D") + escape("0041"))), reason);
    EXPECT_EQ(refusal(quoted("a" + escape("D83D") + escape("D83D"))), reason);
    EXPECT_EQ(refusal(quoted("a" + escape("DE00"))), reason);
    EXPECT_EQ(refusal(quoted("a" + escape("DE00") + escape("D83D"))), reason);
    EXPECT_EQ(refusal(quoted("a" + escape("DE00") + escape("DE00"))), reason);
}

TEST(json_deserialize_test, broken_strings_are_refused)
{
    EXPECT_EQ(refusal(R"(["abc])"), "line 1, column 2: a string has no closing quote");
    EXPECT_EQ(refusal("\"abc\\"), "line 1, column 1: a string has no closing quote");
    EXPECT_EQ(refusal(R"("a\q")"), "line 1, column 3: a string has an unknown escape");
    EXPECT_EQ(refusal(quoted(escape("12G4"))), "line 1, column 2: expected four hexadecimal digits after \\u");
    EXPECT_EQ(refusal(quoted(escape("-123"))), "line 1, column 2: expected four hexadecimal digits after \\u");
    EXPECT_EQ(refusal('"' + escape("12")), "line 1, column 2: expected four hexadecimal digits after \\u");
    EXPECT_EQ(refusal("\"a\nb\""), "line 1, column 3: a control character in a string is not escaped");
    EXPECT_EQ(refusal("'a'"), "line 1, column 1: expected a value");
}

TEST(json_deserialize_test, a_string_that_is_not_utf8_is_refused)
{
    EXPECT_EQ(refusal("[1, \"\xFF\"]"), "line 1, column 5: a string is not valid UTF-8");
    EXPECT_EQ(refusal("{\"\xC0\x80\": 1}"), "line 1, column 2: a string is not valid UTF-8");
    EXPECT_EQ(refusal("\"\xED\xA0\x80\""), "line 1, column 1: a string is not valid UTF-8");
}

TEST(json_deserialize_test, a_byte_order_mark_is_refused)
{
    EXPECT_EQ(refusal("\xEF\xBB\xBF{}"), "line 1, column 1: expected a value");
}

TEST(json_deserialize_test, a_repeated_name_is_refused)
{
    EXPECT_EQ(refusal(R"({"a": 1, "a": 2})"), "line 1, column 10: the name \"a\" appears twice in an object");
    EXPECT_EQ(refusal("{\"a\": 1, " + quoted(escape("0061")) + ": 2}"),
              "line 1, column 10: the name " + quoted(escape("0061")) + " appears twice in an object");
    EXPECT_EQ(refusal(R"({"a": {"b": 1}, "a": 2})"), "line 1, column 17: the name \"a\" appears twice in an object");
    EXPECT_EQ(refusal(R"({"a": {"a": 1}, "b": [{"a": 2}, {"a": 3}]})"), "(read)");
}

TEST(json_deserialize_test, broken_arrays_and_objects_are_refused)
{
    EXPECT_EQ(refusal("[1 2]"), "line 1, column 4: expected ',' or ']'");
    EXPECT_EQ(refusal("[1,]"), "line 1, column 4: expected a value");
    EXPECT_EQ(refusal("[,1]"), "line 1, column 2: expected a value");
    EXPECT_EQ(refusal("[1"), "line 1, column 3: expected ',' or ']'");
    EXPECT_EQ(refusal("["), "line 1, column 2: expected a value");
    EXPECT_EQ(refusal("[1}"), "line 1, column 3: expected ',' or ']'");
    EXPECT_EQ(refusal(R"({"a" 1})"), "line 1, column 6: expected ':'");
    EXPECT_EQ(refusal(R"({"a": 1 "b": 2})"), "line 1, column 9: expected ',' or '}'");
    EXPECT_EQ(refusal("{1: 2}"), "line 1, column 2: expected a name in double quotes");
    EXPECT_EQ(refusal(R"({"a": 1,})"), "line 1, column 9: expected a name in double quotes");
    EXPECT_EQ(refusal(R"({"a":})"), "line 1, column 6: expected a value");
    EXPECT_EQ(refusal(R"({"a": 1])"), "line 1, column 8: expected ',' or '}'");
}

TEST(json_deserialize_test, text_other_than_one_value_is_refused)
{
    EXPECT_EQ(refusal(""), "line 1, column 1: expected a value");
    EXPECT_EQ(refusal("  \n "), "line 2, column 2: expected a value");
    EXPECT_EQ(refusal("1 2"), "line 1, column 3: unexpected text after the value");
    EXPECT_EQ(refusal("[] ]"), "line 1, column 4: unexpected text after the value");
    EXPECT_EQ(refusal(std::string{ "1\0", 2 }), "line 1, column 2: unexpected text after the value");
    EXPECT_EQ(refusal("tru"), "line 1, column 1: expected a value");
    EXPECT_EQ(refusal("nulls"), "line 1, column 5: unexpected text after the value");
    EXPECT_EQ(refusal("// note\n1"), "line 1, column 1: expected a value");
}

TEST(json_deserialize_test, an_error_names_the_line_and_the_byte_in_it)
{
    EXPECT_EQ(refusal("{\n  \"a\": 1,\r\n  \"b\" 2\n}"), "line 3, column 7: expected ':'");
    EXPECT_EQ(refusal("[\"\xE3\x81\x82\", x]"), "line 1, column 9: expected a value");
}

TEST(json_deserialize_test, arrays_and_objects_nest_up_to_a_limit)
{
    EXPECT_EQ(refusal(nested_arrays(128)), "(read)");
    EXPECT_EQ(refusal(nested_arrays(129)), "line 1, column 129: arrays and objects are nested deeper than 128");
    EXPECT_EQ(refusal(std::string(100000, '[')), "line 1, column 129: arrays and objects are nested deeper than 128");
    std::string objects;
    for (int depth = 0; depth < 129; ++depth) {
        objects += R"({"a":)";
    }
    EXPECT_EQ(refusal(objects), "line 1, column 641: arrays and objects are nested deeper than 128");
}

TEST(json_serialize_test, every_kind_json_has_is_written)
{
    EXPECT_EQ(written(dross::value{}), "null");
    EXPECT_EQ(written(true), "true");
    EXPECT_EQ(written(-5), "-5");
    EXPECT_EQ(written(1.5), "1.5");
    EXPECT_EQ(written("text"), R"("text")");
    EXPECT_EQ(written(dross::array{}), "[]");
    EXPECT_EQ(written(dross::dictionary{}), "{}");
}

TEST(json_serialize_test, a_floating_point_number_reads_back_as_one)
{
    EXPECT_EQ(written(2.0), "2.0");
    EXPECT_EQ(written(1e21), "1000000000000000000000.0");
    EXPECT_EQ(written(0.0), "0.0");
    EXPECT_EQ(written(2), "2");
}

TEST(json_serialize_test, only_what_json_requires_is_escaped)
{
    EXPECT_EQ(written("a\"b\\c/d\b\f\n\r\t"), R"("a\"b\\c/d\b\f\n\r\t")");
    EXPECT_EQ(written(std::string{ "\0\x1f\x7f", 3 }), quoted(escape("0000") + escape("001f") + "\x7f"));
    EXPECT_EQ(written("\xE3\x81\x82\xF0\x9F\x98\x80"), "\"\xE3\x81\x82\xF0\x9F\x98\x80\"");
    EXPECT_EQ(written(read(R"({"a\nb":1})")), R"({"a\nb":1})");
}

TEST(json_serialize_test, an_indent_puts_each_item_on_its_own_line)
{
    const dross::value input = read(R"({"name":"dross","tags":["a",{"b":null}],"none":[],"empty":{}})");

    EXPECT_EQ(written(input, { .indent = 2 }), R"({
  "name": "dross",
  "tags": [
    "a",
    {
      "b": null
    }
  ],
  "none": [],
  "empty": {}
})");
    EXPECT_EQ(written(1, { .indent = 2 }), "1");
}

TEST(json_serialize_test, kinds_json_has_no_form_for_are_refused)
{
    EXPECT_EQ(write_refusal(dross::timestamp::now()), "JSON has no form for a timestamp");
    EXPECT_EQ(write_refusal(dross::data{ "bytes" }), "JSON has no form for data");
    EXPECT_EQ(write_refusal(dross::number{ std::numeric_limits<double>::quiet_NaN() }), "JSON has no form for NaN");
    dross::dictionary entry;
    entry["created"] = dross::array{ dross::timestamp::now() };
    EXPECT_EQ(write_refusal(entry), "JSON has no form for a timestamp");
}

TEST(json_serialize_test, text_that_is_not_utf8_is_refused)
{
    EXPECT_EQ(write_refusal("\xFF"), "a string is not valid UTF-8");
    dross::dictionary entry;
    entry["\xFF"] = 1;
    EXPECT_EQ(write_refusal(entry), "a key is not valid UTF-8");
}

TEST(json_serialize_test, arrays_and_dictionaries_nest_as_deep_as_is_read)
{
    dross::value held;
    for (int depth = 0; depth < 128; ++depth) {
        held = dross::array{ held };
    }
    EXPECT_EQ(written(held[0]), nested_arrays(127).insert(127, "null"));
    EXPECT_EQ(dross::json::deserialize(written(held)).value(), held);
    EXPECT_EQ(write_refusal(dross::array{ held }), "arrays and objects are nested deeper than 128");
}

TEST(json_format_test, only_the_whitespace_changes)
{
    const std::string spelled = R"({"\u0061":[1.10,1E3,-0,1e5000],"b":"\/"})";
    const std::string indented = R"({
    "\u0061": [
        1.10,
        1E3,
        -0,
        1e5000
    ],
    "b": "\/"
})";

    EXPECT_EQ(formatted(spelled, { .indent = 4 }), indented);
    EXPECT_EQ(formatted(indented, layout{}), spelled);
}

TEST(json_format_test, a_text_is_laid_out_as_serialize_writes_it)
{
    const dross::value input = read(R"([{"a":[],"b":{"c":[1,[2,{}]]}},"d",null])");

    EXPECT_EQ(formatted(written(input), { .indent = 3 }), written(input, { .indent = 3 }));
    EXPECT_EQ(formatted(written(input, { .indent = 3 }), layout{}), written(input));
}

TEST(json_traits_test, a_type_with_traits_is_written_and_read)
{
    const std::map<std::string, std::vector<int>> object{ { "a", { 1, 2 } }, { "b", {} } };

    const auto text = dross::json::serialize(object);
    ASSERT_TRUE(text.has_value());
    EXPECT_EQ(static_cast<std::string>(*text), R"({"a":[1,2],"b":[]})");
    EXPECT_EQ((dross::json::deserialize<std::map<std::string, std::vector<int>>>(*text)), object);
    EXPECT_EQ(static_cast<std::string>(dross::json::serialize(std::vector<int>{ 1 }, { .indent = 1 }).value()), "[\n 1\n]");
}

TEST(json_traits_test, a_value_of_another_kind_is_an_error)
{
    EXPECT_EQ(dross::json::deserialize<int>("true").error(), dross::value_errc::kind_mismatch);
    EXPECT_EQ(dross::json::deserialize<int>("[").error(), std::errc::invalid_argument);
}
