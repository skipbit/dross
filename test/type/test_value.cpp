#include "dross/type/array.h"
#include "dross/type/boolean.h"
#include "dross/type/data.h"
#include "dross/type/dictionary.h"
#include "dross/type/number.h"
#include "dross/type/string.h"
#include "dross/type/timestamp.h"
#include "dross/type/value.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

TEST(value_test, init_with_raw_int)
{
    const dross::value v = 1;
    EXPECT_EQ(v, 1);
}

TEST(value_test, init_with_raw_char)
{
    const dross::value v = "abc";
    EXPECT_EQ(v, "abc");
}

TEST(value_test, init_with_array)
{
    const dross::value v = dross::array{ 1, 2, 3 };
    EXPECT_EQ(v, dross::array({ 1, 2, 3 }));
}

// Braces around a single argument hold that argument, not a one-element array.
TEST(value_test, braces_hold_the_enclosed_value)
{
    EXPECT_TRUE((dross::value{ 1 }.is<dross::number>()));
    EXPECT_TRUE((dross::value{ dross::number{ 42 } }.is<dross::number>()));
    EXPECT_TRUE((dross::value{ dross::string{ "x" } }.is<dross::string>()));
    EXPECT_TRUE((dross::value{ dross::array{ 1, 2 } }.is<dross::array>()));
    EXPECT_EQ((dross::value{ dross::array{ 1, 2 } }.as<dross::array>().value().length()), 2u);
}

// bool is held as a boolean, other arithmetic types as a number, and a
// character is refused rather than read as its code.
TEST(value_test, bool_holds_a_boolean_and_characters_are_refused)
{
    const dross::value flag = true;
    EXPECT_TRUE(flag.is<dross::boolean>());
    EXPECT_EQ(flag.as<bool>(), true);

    const dross::value small = std::uint8_t{ 7 };
    EXPECT_TRUE(small.is<dross::number>());

    static_assert(! std::is_constructible_v<dross::value, char>);
    static_assert(! std::is_constructible_v<dross::value, char8_t>);
    static_assert(! std::is_assignable_v<dross::value&, char>);
    static_assert(! std::is_constructible_v<dross::value, int*>);
}

// Assignment holds a literal the way construction does.
TEST(value_test, assignment_from_literals)
{
    dross::value v;
    v = true;
    EXPECT_TRUE(v.is<dross::boolean>());
    v = 30;
    EXPECT_TRUE(v.is<dross::number>());
    EXPECT_EQ(v.as<dross::number>(), dross::number(30));
    v = 2.5;
    EXPECT_TRUE(v.is<dross::number>());
    v = "abc";
    EXPECT_TRUE(v.is<dross::string>());

    char buffer[] = "xyz";  // NOLINT(cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays): a char array is what is tested
    v = buffer;
    EXPECT_TRUE(v.is<dross::string>());
    const dross::value from_buffer = buffer;
    EXPECT_EQ(from_buffer.as<std::string>(), "xyz");

    dross::dictionary d;
    d["age"] = 30;
    d["active"] = false;
    d["name"] = "x";
    EXPECT_TRUE(d["age"].is<dross::number>());
    EXPECT_TRUE(d["active"].is<dross::boolean>());
    EXPECT_TRUE(d["name"].is<dross::string>());
}

// Constructor tests
TEST(value_test, default_constructor)
{
    const dross::value v;
    EXPECT_FALSE(v);  // should be falsy when default constructed
}

TEST(value_test, copy_constructor)
{
    const dross::value original = 42;
    const dross::value copy(original);
    EXPECT_EQ(copy, original);
    EXPECT_EQ(copy, 42);
}

TEST(value_test, number_constructor)
{
    const dross::number n(123);
    const dross::value v(n);
    EXPECT_EQ(v, n);
    EXPECT_TRUE(v.is<dross::number>());
}

TEST(value_test, string_constructor)
{
    const dross::string s("hello");
    const dross::value v(s);
    EXPECT_EQ(v, s);
    EXPECT_TRUE(v.is<dross::string>());
}

TEST(value_test, array_constructor)
{
    const dross::array a({ 1, 2, 3 });
    const dross::value v(a);
    EXPECT_EQ(v, a);
    EXPECT_TRUE(v.is<dross::array>());
}

TEST(value_test, dictionary_constructor)
{
    dross::dictionary d;
    d["key"] = dross::value("value");
    const dross::value v(d);
    EXPECT_EQ(v, d);
    EXPECT_TRUE(v.is<dross::dictionary>());
}

TEST(value_test, boolean_constructor)
{
    const dross::boolean b(true);
    const dross::value v(b);
    EXPECT_EQ(v, b);
    EXPECT_TRUE(v.is<dross::boolean>());
}

TEST(value_test, template_constructor_with_int)
{
    const dross::value v(42);
    EXPECT_EQ(v, 42);
    EXPECT_TRUE(v.is<dross::number>());
}

TEST(value_test, template_constructor_with_double)
{
    const dross::value v(3.14);
    EXPECT_EQ(v, 3.14);
    EXPECT_TRUE(v.is<dross::number>());
}

TEST(value_test, template_constructor_with_string_literal)
{
    const dross::value v("test");
    EXPECT_EQ(v, "test");
    EXPECT_TRUE(v.is<dross::string>());
}

TEST(value_test, template_constructor_with_std_string)
{
    const std::string str = "hello world";
    const dross::value v(str);
    EXPECT_EQ(v, str);
    EXPECT_TRUE(v.is<dross::string>());
}

// Assignment operator tests
TEST(value_test, assignment_nullptr)
{
    dross::value v = 42;
    EXPECT_TRUE(v);
    v = nullptr;
    EXPECT_FALSE(v);
}

TEST(value_test, assignment_value)
{
    const dross::value v1 = 42;
    dross::value v2 = "hello";
    v2 = v1;
    EXPECT_EQ(v2, 42);
    EXPECT_TRUE(v2.is<dross::number>());
}

TEST(value_test, assignment_number)
{
    dross::value v = "hello";
    const dross::number n(99);
    v = n;
    EXPECT_EQ(v, n);
    EXPECT_TRUE(v.is<dross::number>());
}

TEST(value_test, assignment_boolean)
{
    dross::value v = 42;
    const dross::boolean b(true);
    v = b;
    EXPECT_EQ(v, b);
    EXPECT_TRUE(v.is<dross::boolean>());
}

TEST(value_test, assignment_array)
{
    dross::value v = 42;
    const dross::array a({ "a", "b", "c" });
    v = a;
    EXPECT_EQ(v, a);
    EXPECT_TRUE(v.is<dross::array>());
}

TEST(value_test, assignment_dictionary)
{
    dross::value v = 42;
    dross::dictionary d;
    d["test"] = dross::value("value");
    v = d;
    EXPECT_EQ(v, d);
    EXPECT_TRUE(v.is<dross::dictionary>());
}

// Comparison operator tests
TEST(value_test, equality_same_type)
{
    const dross::value v1 = 42;
    const dross::value v2 = 42;
    const dross::value v3 = 43;

    EXPECT_TRUE(v1 == v2);
    EXPECT_FALSE(v1 == v3);
    EXPECT_TRUE(v1.equals(v2));
    EXPECT_FALSE(v1.equals(v3));
}

TEST(value_test, equality_different_types)
{
    const dross::value num = 42;
    const dross::value str = "42";
    const dross::value arr = dross::array({ 42 });

    EXPECT_FALSE(num == str);
    EXPECT_FALSE(num == arr);
    EXPECT_FALSE(str == arr);
}

TEST(value_test, inequality_operator)
{
    const dross::value v1 = 42;
    const dross::value v2 = 43;
    const dross::value v3 = 42;

    EXPECT_TRUE(v1 != v2);
    EXPECT_FALSE(v1 != v3);
}

TEST(value_test, equality_with_empty_values)
{
    const dross::value v1;
    const dross::value v2;
    const dross::value v3 = 42;

    EXPECT_TRUE(v1 == v2);
    EXPECT_FALSE(v1 == v3);
}

// Type checking tests
TEST(value_test, is_type_checking)
{
    const dross::value bool_val = dross::boolean(true);
    const dross::value num_val = 42;
    const dross::value str_val = "hello";
    const dross::value arr_val = dross::array({ 1, 2 });
    const dross::value dict_val = dross::dictionary();
    const dross::value empty_val;

    EXPECT_TRUE(bool_val.is<dross::boolean>());
    EXPECT_FALSE(bool_val.is<dross::number>());
    EXPECT_FALSE(bool_val.is<dross::string>());
    EXPECT_FALSE(bool_val.is<dross::array>());
    EXPECT_FALSE(bool_val.is<dross::dictionary>());

    EXPECT_FALSE(num_val.is<dross::boolean>());
    EXPECT_TRUE(num_val.is<dross::number>());
    EXPECT_FALSE(num_val.is<dross::string>());
    EXPECT_FALSE(num_val.is<dross::array>());
    EXPECT_FALSE(num_val.is<dross::dictionary>());

    EXPECT_FALSE(str_val.is<dross::boolean>());
    EXPECT_FALSE(str_val.is<dross::number>());
    EXPECT_TRUE(str_val.is<dross::string>());
    EXPECT_FALSE(str_val.is<dross::array>());
    EXPECT_FALSE(str_val.is<dross::dictionary>());

    EXPECT_FALSE(arr_val.is<dross::boolean>());
    EXPECT_FALSE(arr_val.is<dross::number>());
    EXPECT_FALSE(arr_val.is<dross::string>());
    EXPECT_TRUE(arr_val.is<dross::array>());
    EXPECT_FALSE(arr_val.is<dross::dictionary>());

    EXPECT_FALSE(dict_val.is<dross::boolean>());
    EXPECT_FALSE(dict_val.is<dross::number>());
    EXPECT_FALSE(dict_val.is<dross::string>());
    EXPECT_FALSE(dict_val.is<dross::array>());
    EXPECT_TRUE(dict_val.is<dross::dictionary>());

    // Empty value should not be any specific type
    EXPECT_FALSE(empty_val.is<dross::boolean>());
    EXPECT_FALSE(empty_val.is<dross::number>());
    EXPECT_FALSE(empty_val.is<dross::string>());
    EXPECT_FALSE(empty_val.is<dross::array>());
    EXPECT_FALSE(empty_val.is<dross::dictionary>());
}

TEST(value_test, as_gives_what_is_held)
{
    const dross::array list{ 1, 2, 3 };
    dross::dictionary table;
    table["key"] = "text";
    const auto now = dross::timestamp::now();

    EXPECT_EQ(dross::value{ true }.as<dross::boolean>(), dross::boolean{ true });
    EXPECT_EQ(dross::value{ 42 }.as<dross::number>(), dross::number{ 42 });
    EXPECT_EQ(dross::value{ "hello" }.as<dross::string>(), dross::string{ "hello" });
    EXPECT_EQ(dross::value{ list }.as<dross::array>(), list);
    EXPECT_EQ(dross::value{ table }.as<dross::dictionary>(), table);
    EXPECT_EQ(dross::value{ now }.as<dross::timestamp>(), now);
    EXPECT_EQ(dross::value{ dross::data{ "bytes" } }.as<dross::data>(), dross::data{ "bytes" });
}

namespace {

template <typename T>
void expect_no(const dross::value& held, const dross::value_errc reason)
{
    const auto converted = held.as<T>();
    ASSERT_FALSE(converted.has_value());
    EXPECT_EQ(converted.error(), reason);
}

}  // namespace

TEST(value_test, as_fails_when_another_type_is_held)
{
    const dross::value number = 42;
    expect_no<dross::boolean>(number, dross::value_errc::kind_mismatch);
    expect_no<dross::string>(number, dross::value_errc::kind_mismatch);
    expect_no<dross::array>(number, dross::value_errc::kind_mismatch);
    expect_no<dross::dictionary>(number, dross::value_errc::kind_mismatch);
    expect_no<dross::timestamp>(number, dross::value_errc::kind_mismatch);
    expect_no<dross::data>(number, dross::value_errc::kind_mismatch);

    const dross::value null;
    expect_no<dross::boolean>(null, dross::value_errc::kind_mismatch);
    expect_no<dross::number>(null, dross::value_errc::kind_mismatch);
    expect_no<std::string>(null, dross::value_errc::kind_mismatch);
}

TEST(value_test, as_gives_any_type_that_has_a_conversion)
{
    EXPECT_EQ(dross::value{ 42 }.as<int>(), 42);
    EXPECT_EQ(dross::value{ 2.5 }.as<double>(), 2.5);
    EXPECT_EQ(dross::value{ "hello" }.as<std::string>(), "hello");
    EXPECT_EQ((dross::value{ dross::array{ 1, 2 } }.as<std::vector<int>>()), (std::vector<int>{ 1, 2 }));
    EXPECT_EQ(dross::value{ 42 }.as<dross::value>(), dross::value{ 42 });

    expect_no<int>(dross::value{ 2.5 }, dross::value_errc::out_of_range);
    expect_no<std::uint8_t>(dross::value{ 256 }, dross::value_errc::out_of_range);
    expect_no<std::vector<int>>(dross::value{ dross::array{ 1, "two" } }, dross::value_errc::kind_mismatch);
}

namespace {

struct unconvertible { };

template <typename T>
concept can_convert_to_type = requires(const dross::value& held) { held.as<T>(); };

}  // namespace

// A type without a conversion is refused where as() is called.
TEST(value_test, as_takes_only_a_type_that_has_a_conversion)
{
    static_assert(can_convert_to_type<dross::number>);
    static_assert(can_convert_to_type<int>);
    static_assert(can_convert_to_type<std::vector<int>>);
    static_assert(! can_convert_to_type<char>);
    static_assert(! can_convert_to_type<unconvertible>);
}

TEST(value_test, as_tells_a_false_from_no_boolean)
{
    EXPECT_EQ(dross::value{ false }.as<bool>(), false);
    EXPECT_FALSE(dross::value{ false }.as<bool>().value_or(true));
    EXPECT_TRUE(dross::value{}.as<bool>().value_or(true));
}

namespace {

dross::value manifest()
{
    dross::dictionary layer;
    layer["size"] = 12;
    dross::dictionary result;
    result["layers"] = dross::array{ layer, "second" };
    result["nothing"] = nullptr;
    return result;
}

}  // namespace

TEST(value_test, a_part_is_read_by_key_and_by_index)
{
    const dross::value held = manifest();
    EXPECT_EQ(held["layers"][0]["size"], dross::value{ 12 });
    EXPECT_EQ(held["layers"][1], dross::value{ "second" });
    EXPECT_EQ(held.value_for("layers").value_at(0).value_for("size"), dross::value{ 12 });

    const std::string key = "layers";
    const std::size_t last = 1;
    EXPECT_EQ(&held[key][last], &(*held["layers"].get_if<dross::array>())[1]);
}

TEST(value_test, a_part_that_is_not_there_is_null)
{
    const dross::value held = manifest();

    EXPECT_FALSE(held["missing"]);
    EXPECT_FALSE(held["nothing"]);
    EXPECT_FALSE(held["layers"][2]);
    EXPECT_FALSE(held["missing"][0]["size"]);
    // Another type than the one that is read.
    EXPECT_FALSE(held[0]);
    EXPECT_FALSE(held["layers"]["size"]);
    EXPECT_FALSE(held["layers"][1]["size"]);

    EXPECT_EQ(held, manifest());
    expect_no<int>(held["layers"][2]["size"], dross::value_errc::kind_mismatch);
}

namespace {

template <typename V>
concept can_read_a_part_type = requires(V&& held, const std::string& key, const std::size_t index) {
    std::forward<V>(held)[key];
    std::forward<V>(held)[index];
    std::forward<V>(held).value_for(key);
    std::forward<V>(held).value_at(index);
};

template <typename V>
concept can_read_some_part_type = requires(V&& held, const std::string& key) { std::forward<V>(held)[key]; }
                                  || requires(V&& held, const std::size_t index) { std::forward<V>(held)[index]; }
                                  || requires(V&& held, const std::string& key) { std::forward<V>(held).value_for(key); }
                                  || requires(V&& held, const std::size_t index) { std::forward<V>(held).value_at(index); };

}  // namespace

// A reference into a temporary value would dangle.
TEST(value_test, a_part_of_a_temporary_is_refused)
{
    static_assert(can_read_a_part_type<dross::value&>);
    static_assert(can_read_a_part_type<const dross::value&>);
    static_assert(! can_read_some_part_type<dross::value>);
    static_assert(! can_read_some_part_type<const dross::value>);
}

namespace {

template <typename I>
concept can_index_type = requires(const dross::value& held, const I index) { held[index]; }
                         || requires(const dross::value& held, const I index) { held.value_at(index); };

}  // namespace

// v['x'] means v["x"], and would read the element at the code of the character.
TEST(value_test, a_character_or_a_bool_is_no_index)
{
    static_assert(can_index_type<int>);
    static_assert(can_index_type<std::size_t>);
    static_assert(can_index_type<std::uint8_t>);
    static_assert(! can_index_type<char>);
    static_assert(! can_index_type<wchar_t>);
    static_assert(! can_index_type<char8_t>);
    static_assert(! can_index_type<bool>);
}

// What is read belongs to the value, so it cannot be assigned to.
TEST(value_test, a_part_is_read_only)
{
    static_assert(std::is_same_v<decltype(std::declval<dross::value&>()["key"]), const dross::value&>);
    static_assert(std::is_same_v<decltype(std::declval<dross::value&>()[0]), const dross::value&>);
}

// Bool conversion tests
TEST(value_test, bool_conversion)
{
    const dross::value empty_val;
    const dross::value num_val = 0;
    const dross::value str_val = "";
    const dross::value arr_val = dross::array();
    const dross::value dict_val = dross::dictionary();
    const dross::value false_val = false;

    EXPECT_FALSE(empty_val);  // empty should be false
    EXPECT_TRUE(num_val);     // any stored value should be true, even 0
    EXPECT_TRUE(str_val);     // any stored value should be true, even empty string
    EXPECT_TRUE(arr_val);     // any stored value should be true, even empty array
    EXPECT_TRUE(dict_val);    // any stored value should be true, even empty dictionary
    EXPECT_TRUE(false_val);   // a null test, not the truth of the held boolean
}

// Complex scenarios
TEST(value_test, nested_array_with_mixed_types)
{
    const dross::value v = dross::array{ 42, "hello", dross::array({ 1, 2, 3 }), dross::dictionary() };

    EXPECT_TRUE(v.is<dross::array>());

    EXPECT_EQ(v.as<dross::array>().value().length(), 4);
}

TEST(value_test, reassignment_type_changes)
{
    dross::value v = 42;
    EXPECT_TRUE(v.is<dross::number>());

    v = dross::string("hello");
    EXPECT_TRUE(v.is<dross::string>());
    EXPECT_FALSE(v.is<dross::number>());

    v = dross::array({ 1, 2, 3 });
    EXPECT_TRUE(v.is<dross::array>());
    EXPECT_FALSE(v.is<dross::string>());

    v = nullptr;
    EXPECT_FALSE(v.is<dross::array>());
    EXPECT_FALSE(v);
}

TEST(value_test, self_assignment)
{
    dross::value v = 42;
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wself-assign-overloaded"
#endif
    v = v;  // self assignment
#ifdef __clang__
#pragma clang diagnostic pop
#endif
    EXPECT_EQ(v, 42);
    EXPECT_TRUE(v.is<dross::number>());
}

TEST(value_test, copy_and_modify)
{
    const dross::value original = 42;
    dross::value copy = original;

    copy = dross::string("modified");

    EXPECT_EQ(original, 42);
    EXPECT_EQ(copy, "modified");
    EXPECT_TRUE(original.is<dross::number>());
    EXPECT_TRUE(copy.is<dross::string>());
}

// Edge cases with various numeric types
TEST(value_test, various_numeric_types)
{
    const dross::value v_int = 42;
    const dross::value v_long = 42L;
    const dross::value v_float = 3.14f;
    const dross::value v_double = 3.14;

    EXPECT_TRUE(v_int.is<dross::number>());
    EXPECT_TRUE(v_long.is<dross::number>());
    EXPECT_TRUE(v_float.is<dross::number>());
    EXPECT_TRUE(v_double.is<dross::number>());
}

// Test with large strings
TEST(value_test, large_string_handling)
{
    const std::string large_str(10000, 'x');
    const dross::value v = large_str;

    EXPECT_TRUE(v.is<dross::string>());
    EXPECT_EQ(v.as<dross::string>().value().length(), 10000);
}

// Test with empty containers
TEST(value_test, empty_containers)
{
    const dross::value empty_array = dross::array();
    const dross::value empty_dict = dross::dictionary();

    EXPECT_TRUE(empty_array.is<dross::array>());
    EXPECT_TRUE(empty_dict.is<dross::dictionary>());
    EXPECT_TRUE(empty_array);  // should still be truthy
    EXPECT_TRUE(empty_dict);   // should still be truthy
}

// Chain assignments
TEST(value_test, chain_assignments)
{
    dross::value v1;
    dross::value v2;
    dross::value v3;
    v3 = dross::number(42);
    v2 = v3;
    v1 = v2;

    EXPECT_EQ(v1, 42);
    EXPECT_EQ(v2, 42);
    EXPECT_EQ(v3, 42);
}

namespace {

dross::array three_elements()
{
    return dross::array{ dross::value(dross::number(1)), dross::value(dross::number(2)), dross::value(dross::number(3)) };
}

}  // namespace

TEST(value_test, move_construction_takes_what_is_held)
{
    dross::value original{ three_elements() };
    const dross::value moved(std::move(original));
    EXPECT_EQ(moved, dross::value(three_elements()));
    EXPECT_FALSE(original);
}

TEST(value_test, move_assignment_takes_what_is_held)
{
    dross::value original{ three_elements() };
    dross::value target{ dross::number(0) };
    target = std::move(original);
    EXPECT_EQ(target, dross::value(three_elements()));
    EXPECT_FALSE(original);
}

TEST(value_test, moving_cannot_throw)
{
    EXPECT_TRUE(std::is_nothrow_move_constructible_v<dross::value>);
    EXPECT_TRUE(std::is_nothrow_move_assignable_v<dross::value>);
}

TEST(value_test, move_assigning_to_itself_keeps_what_is_held)
{
    dross::value v{ three_elements() };
    dross::value& same = v;
    v = std::move(same);
    EXPECT_EQ(v, dross::value(three_elements()));
}

// Every operation with no precondition has to work on a moved-from value,
// which holds nothing.
TEST(value_test, moved_from_can_be_used_as_a_null_value)
{
    dross::value original{ dross::number(1) };
    const dross::value moved(std::move(original));

    EXPECT_FALSE(original);
    EXPECT_EQ(original, dross::value());
    EXPECT_EQ(dross::value(original), dross::value());
}

TEST(value_test, moved_from_can_be_assigned_again)
{
    dross::value original{ three_elements() };
    dross::value moved(std::move(original));

    original = dross::number(4);
    EXPECT_EQ(original, dross::value(dross::number(4)));

    dross::value emptied;
    moved = std::move(emptied);
    EXPECT_FALSE(moved);
    emptied = std::move(moved);
    EXPECT_FALSE(emptied);
}

TEST(value_test, building_from_a_temporary_takes_its_contents)
{
    dross::array elements = three_elements();
    const dross::value from_array(std::move(elements));
    EXPECT_EQ(from_array, dross::value(three_elements()));
    EXPECT_TRUE(elements.empty());

    dross::dictionary entries;
    entries["a"] = dross::value(dross::number(1));
    const dross::dictionary expected_entries(entries);
    const dross::value from_dictionary(std::move(entries));
    EXPECT_EQ(from_dictionary, dross::value(expected_entries));
    EXPECT_TRUE(entries.empty());

    dross::string text{ "a string long enough that it does not fit in the small string buffer" };
    const dross::string expected_text(text);
    const dross::value from_string(std::move(text));
    EXPECT_EQ(from_string, dross::value(expected_text));
    EXPECT_EQ(text.length(), 0u);

    dross::data bytes{ "Hello" };
    const dross::data expected_bytes(bytes);
    const dross::value from_data(std::move(bytes));
    EXPECT_EQ(from_data, dross::value(expected_bytes));
    EXPECT_TRUE(bytes.empty());
}

TEST(value_test, building_from_a_named_object_leaves_it_alone)
{
    const dross::array kept = three_elements();
    const dross::value copied(kept);
    EXPECT_EQ(copied, dross::value(kept));
    EXPECT_EQ(kept, three_elements());

    dross::array also_kept = three_elements();
    const dross::value copied_too(also_kept);
    EXPECT_EQ(also_kept, three_elements());
    also_kept.append(dross::value(4));
    EXPECT_EQ(copied_too, dross::value(three_elements()));
}

TEST(value_test, assigning_a_temporary_takes_its_contents)
{
    dross::value v;

    dross::array elements = three_elements();
    v = std::move(elements);
    EXPECT_EQ(v, dross::value(three_elements()));
    EXPECT_TRUE(elements.empty());

    dross::dictionary entries;
    entries["a"] = dross::value(dross::number(1));
    const dross::dictionary expected_entries(entries);
    v = std::move(entries);
    EXPECT_EQ(v, dross::value(expected_entries));
    EXPECT_TRUE(entries.empty());

    dross::string text{ "a string long enough that it does not fit in the small string buffer" };
    const dross::string expected_text(text);
    v = std::move(text);
    EXPECT_EQ(v, dross::value(expected_text));
    EXPECT_EQ(text.length(), 0u);

    dross::data bytes{ "Hello" };
    const dross::data expected_bytes(bytes);
    v = std::move(bytes);
    EXPECT_EQ(v, dross::value(expected_bytes));
    EXPECT_TRUE(bytes.empty());
}

TEST(value_test, assigning_a_named_object_leaves_it_alone)
{
    dross::array elements = three_elements();
    dross::value v;
    v = elements;
    EXPECT_EQ(elements, three_elements());
    elements.append(dross::value(4));
    EXPECT_EQ(v, dross::value(three_elements()));
}

// get_if<T>() points at the held object itself, so asking twice gives the
// same address, where a copy would give two.
TEST(value_test, get_if_reads_what_is_held_without_copying)
{
    const dross::value from_boolean{ dross::boolean(true) };
    const dross::value from_number{ dross::number(1) };
    const dross::value from_string{ dross::string("text") };
    const dross::value from_array{ three_elements() };
    dross::dictionary entries;
    entries["a"] = dross::value(dross::number(1));
    const dross::value from_dictionary{ entries };
    const dross::value from_timestamp{ dross::timestamp("2024-01-21T15:30:00Z") };
    const dross::value from_data{ dross::data{ "Hello" } };

    ASSERT_NE(from_array.get_if<dross::array>(), nullptr);
    ASSERT_NE(from_dictionary.get_if<dross::dictionary>(), nullptr);
    EXPECT_EQ(*from_array.get_if<dross::array>(), three_elements());
    EXPECT_EQ(*from_dictionary.get_if<dross::dictionary>(), entries);

    EXPECT_EQ(from_boolean.get_if<dross::boolean>(), from_boolean.get_if<dross::boolean>());
    EXPECT_EQ(from_number.get_if<dross::number>(), from_number.get_if<dross::number>());
    EXPECT_EQ(from_string.get_if<dross::string>(), from_string.get_if<dross::string>());
    EXPECT_EQ(from_array.get_if<dross::array>(), from_array.get_if<dross::array>());
    EXPECT_EQ(from_dictionary.get_if<dross::dictionary>(), from_dictionary.get_if<dross::dictionary>());
    EXPECT_EQ(from_timestamp.get_if<dross::timestamp>(), from_timestamp.get_if<dross::timestamp>());
    EXPECT_EQ(from_data.get_if<dross::data>(), from_data.get_if<dross::data>());
}

TEST(value_test, get_if_another_type_is_null)
{
    const dross::value v{ dross::number(1) };
    EXPECT_EQ(v.get_if<dross::array>(), nullptr);
    EXPECT_EQ(v.get_if<dross::dictionary>(), nullptr);
    EXPECT_EQ(v.get_if<dross::string>(), nullptr);
    const dross::value empty;
    EXPECT_EQ(empty.get_if<dross::number>(), nullptr);
}

namespace {

template <class V>
concept can_get_an_array_type = requires(V&& v) { std::forward<V>(v).template get_if<dross::array>(); };

}  // namespace

// A pointer into a temporary value would dangle.
TEST(value_test, get_if_refuses_a_temporary)
{
    EXPECT_TRUE(can_get_an_array_type<dross::value&>);
    EXPECT_TRUE(can_get_an_array_type<const dross::value&>);
    EXPECT_FALSE(can_get_an_array_type<dross::value>);
    EXPECT_FALSE(can_get_an_array_type<const dross::value>);
}

// as<T>() hands back a copy, so assigning a part of what a value holds to
// the value itself reads from that copy rather than from the old contents.
TEST(value_test, assigning_a_part_of_what_is_held_to_the_value)
{
    dross::value cur = dross::array{ dross::value(dross::array{ dross::value(dross::number(1)) }), dross::value(dross::number(2)) };
    cur = cur.as<dross::array>().value()[0];
    EXPECT_EQ(cur, dross::value(dross::array{ dross::value(dross::number(1)) }));
    cur = cur.as<dross::array>().value()[0];
    EXPECT_EQ(cur, dross::value(dross::number(1)));
}
