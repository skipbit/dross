#include "dictionary_keys.h"
#include "dross/type/array.h"
#include "dross/type/dictionary.h"
#include "dross/type/number.h"
#include "dross/type/string.h"
#include "dross/type/value.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <functional>
#include <iterator>
#include <ranges>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using dross_test::keys_of;

// =============================================================================
// Basic Construction and Properties
// =============================================================================

TEST(dictionary_test, default_constructor)
{
    const dross::dictionary d;
    EXPECT_TRUE(d.empty());
    EXPECT_EQ(d.size(), 0);
}

TEST(dictionary_test, copy_constructor)
{
    dross::dictionary original;
    original["key1"] = dross::value(42);
    original["key2"] = dross::value("hello");

    dross::dictionary copy(original);

    EXPECT_EQ(original, copy);
    EXPECT_EQ(copy.size(), 2);
    EXPECT_TRUE(copy.contains("key1"));
    EXPECT_TRUE(copy.contains("key2"));

    // Verify deep copy
    copy["key3"] = dross::value(100);
    EXPECT_NE(original, copy);
    EXPECT_EQ(original.size(), 2);
    EXPECT_EQ(copy.size(), 3);
    EXPECT_FALSE(original.contains("key3"));
    EXPECT_TRUE(copy.contains("key3"));
}

TEST(dictionary_test, empty_dictionary)
{
    const dross::dictionary d;
    EXPECT_TRUE(d.empty());
    EXPECT_EQ(d.size(), 0);
    EXPECT_FALSE(d.contains("anything"));
}

// =============================================================================
// Equality and Comparison
// =============================================================================

TEST(dictionary_test, equals_method)
{
    dross::dictionary d1;
    dross::dictionary d2;
    dross::dictionary d3;

    d1["a"] = dross::value(1);
    d1["b"] = dross::value(2);

    d2["a"] = dross::value(1);
    d2["b"] = dross::value(2);

    d3["a"] = dross::value(1);
    d3["c"] = dross::value(2);

    EXPECT_TRUE(d1.equals(d2));
    EXPECT_FALSE(d1.equals(d3));
    EXPECT_TRUE(d1.equals(d1));
}

TEST(dictionary_test, equality_operators)
{
    dross::dictionary d1;
    dross::dictionary d2;
    dross::dictionary d3;

    d1["x"] = dross::value(10);
    d1["y"] = dross::value(20);

    d2["x"] = dross::value(10);
    d2["y"] = dross::value(20);

    d3["x"] = dross::value(10);
    d3["y"] = dross::value(30);

    EXPECT_TRUE(d1 == d2);
    EXPECT_FALSE(d1 == d3);
    EXPECT_FALSE(d1 != d2);
    EXPECT_TRUE(d1 != d3);
}

TEST(dictionary_test, equality_different_order)
{
    dross::dictionary d1;
    dross::dictionary d2;

    // Add in different order
    d1["first"] = dross::value(1);
    d1["second"] = dross::value(2);

    d2["second"] = dross::value(2);
    d2["first"] = dross::value(1);

    EXPECT_TRUE(d1 == d2);
    EXPECT_TRUE(d1.equals(d2));
}

TEST(dictionary_test, equality_empty_dictionaries)
{
    const dross::dictionary d1;
    const dross::dictionary d2;

    EXPECT_TRUE(d1 == d2);
    EXPECT_TRUE(d1.equals(d2));
    EXPECT_FALSE(d1 != d2);
}

// =============================================================================
// Assignment Operators
// =============================================================================

TEST(dictionary_test, assignment_operator)
{
    dross::dictionary d1;
    dross::dictionary d2;

    d1["original"] = dross::value("value");
    d2["key"] = dross::value(42);
    d2["another"] = dross::value("test");

    d1 = d2;
    EXPECT_EQ(d1, d2);
    EXPECT_EQ(d1.size(), 2);
    EXPECT_TRUE(d1.contains("key"));
    EXPECT_TRUE(d1.contains("another"));
    EXPECT_FALSE(d1.contains("original"));

    // Verify deep copy
    d2["new"] = dross::value(999);
    EXPECT_NE(d1, d2);
    EXPECT_EQ(d1.size(), 2);
    EXPECT_EQ(d2.size(), 3);
}

TEST(dictionary_test, self_assignment)
{
    dross::dictionary d;
    d["test"] = dross::value("value");
    d["number"] = dross::value(123);

    const dross::dictionary& ref = d;
    d = ref;  // Self-assignment through reference

    EXPECT_EQ(d.size(), 2);
    EXPECT_TRUE(d.contains("test"));
    EXPECT_TRUE(d.contains("number"));
}

// =============================================================================
// Element Access and Modification
// =============================================================================

TEST(dictionary_test, subscript_operator_mutable)
{
    dross::dictionary d;

    d["new_key"] = dross::value(42);
    EXPECT_TRUE(d.contains("new_key"));
    EXPECT_EQ(d.size(), 1);

    // Modify existing
    d["new_key"] = dross::value(100);
    EXPECT_EQ(d.size(), 1);

    // Access existing
    const dross::value& val = d["new_key"];
    EXPECT_EQ(val.as<dross::number>(), dross::number(100));
}

TEST(dictionary_test, subscript_operator_const)
{
    dross::dictionary d;
    d["key1"] = dross::value("hello");
    d["key2"] = dross::value(3.14);

    const dross::dictionary& const_d = d;

    const dross::value& val1 = const_d["key1"];
    const dross::value& val2 = const_d["key2"];

    EXPECT_EQ(val1.as<dross::string>(), dross::string("hello"));
    EXPECT_EQ(val2.as<dross::number>(), dross::number(3.14));
}

TEST(dictionary_test, contains_method)
{
    dross::dictionary d;

    EXPECT_FALSE(d.contains("nonexistent"));

    d["exists"] = dross::value(1);
    EXPECT_TRUE(d.contains("exists"));
    EXPECT_FALSE(d.contains("still_nonexistent"));

    d["empty_string"] = dross::value("");
    EXPECT_TRUE(d.contains("empty_string"));
}

TEST(dictionary_test, size_and_empty)
{
    dross::dictionary d;
    EXPECT_TRUE(d.empty());
    EXPECT_EQ(d.size(), 0);

    d["first"] = dross::value(1);
    EXPECT_FALSE(d.empty());
    EXPECT_EQ(d.size(), 1);

    d["second"] = dross::value(2);
    d["third"] = dross::value(3);
    EXPECT_FALSE(d.empty());
    EXPECT_EQ(d.size(), 3);

    // Overwrite existing key shouldn't change size
    d["first"] = dross::value(100);
    EXPECT_EQ(d.size(), 3);
}

// =============================================================================
// Iterator Tests
// =============================================================================

TEST(dictionary_test, iterator_basic)
{
    dross::dictionary d;
    d["a"] = dross::value(1);
    d["b"] = dross::value(2);
    d["c"] = dross::value(3);

    auto it = d.begin();
    EXPECT_NE(it, d.end());

    // Count elements through iteration
    size_t count = 0;
    for (auto iter = d.begin(); iter != d.end(); ++iter) {
        count++;
    }
    EXPECT_EQ(count, 3);
}

TEST(dictionary_test, const_iterator_basic)
{
    dross::dictionary d;
    d["x"] = dross::value(10);
    d["y"] = dross::value(20);

    const dross::dictionary& const_d = d;

    auto it = const_d.begin();
    EXPECT_NE(it, const_d.end());

    size_t count = 0;
    for (auto iter = const_d.begin(); iter != const_d.end(); ++iter) {
        count++;
    }
    EXPECT_EQ(count, 2);
}

TEST(dictionary_test, cbegin_cend)
{
    dross::dictionary d;
    d["key1"] = dross::value("value1");
    d["key2"] = dross::value("value2");

    auto it = d.cbegin();
    EXPECT_NE(it, d.cend());

    size_t count = 0;
    for (auto iter = d.cbegin(); iter != d.cend(); ++iter) {
        count++;
    }
    EXPECT_EQ(count, 2);
}

TEST(dictionary_test, iterator_comparison)
{
    dross::dictionary d;
    d["test"] = dross::value(123);

    auto it1 = d.begin();
    auto it2 = d.begin();
    auto it3 = d.end();

    EXPECT_TRUE(it1 == it2);
    EXPECT_FALSE(it1 != it2);
    EXPECT_FALSE(it1 == it3);
    EXPECT_TRUE(it1 != it3);
}

TEST(dictionary_test, empty_dictionary_iterators)
{
    dross::dictionary d;
    EXPECT_EQ(d.begin(), d.end());
    EXPECT_EQ(d.cbegin(), d.cend());

    const dross::dictionary& const_d = d;
    EXPECT_EQ(const_d.begin(), const_d.end());
}

TEST(dictionary_test, iterator_dereference)
{
    dross::dictionary d;
    d["key"] = dross::value(42);

    auto it = d.begin();
    [[maybe_unused]] const auto pair = *it;

    // Test that dereferencing works and we can access key-value pairs
    EXPECT_NE(it, d.end());
}

TEST(dictionary_test, range_based_for_loop)
{
    dross::dictionary d;
    d["first"] = dross::value(1);
    d["second"] = dross::value(2);
    d["third"] = dross::value(3);

    size_t count = 0;
    for ([[maybe_unused]] const auto& pair : d) {
        count++;
        // Verify we can access the key-value pair
        // Note: exact usage depends on iterator implementation
    }
    EXPECT_EQ(count, 3);
}

TEST(dictionary_test, const_range_based_for_loop)
{
    dross::dictionary d;
    d["alpha"] = dross::value("a");
    d["beta"] = dross::value("b");

    const dross::dictionary& const_d = d;

    size_t count = 0;
    for ([[maybe_unused]] const auto& pair : const_d) {
        count++;
    }
    EXPECT_EQ(count, 2);
}

static_assert(std::forward_iterator<dross::dictionary::iterator>);
static_assert(std::forward_iterator<dross::dictionary::const_iterator>);
static_assert(std::ranges::forward_range<dross::dictionary>);
static_assert(std::ranges::forward_range<const dross::dictionary>);

// Dereferencing returns a pair by value, which the C++17 forward iterator
// requirements do not allow, so the category stops at input and there is no
// pointer to the pair.
static_assert(std::is_same_v<std::iterator_traits<dross::dictionary::iterator>::iterator_category, std::input_iterator_tag>);
static_assert(std::is_same_v<std::iterator_traits<dross::dictionary::const_iterator>::iterator_category, std::input_iterator_tag>);
static_assert(std::is_void_v<std::iterator_traits<dross::dictionary::iterator>::pointer>);
static_assert(std::is_void_v<std::iterator_traits<dross::dictionary::const_iterator>::pointer>);

// An iterator converts to a const_iterator, and the two compare in either order.
static_assert(std::is_convertible_v<dross::dictionary::iterator, dross::dictionary::const_iterator>);
static_assert(std::equality_comparable_with<dross::dictionary::iterator, dross::dictionary::const_iterator>);

TEST(dictionary_test, iterators_dereference_to_references_and_copy_to_values)
{
    // Checked at run time, so a wrong type fails this test, not the build.
    using it = dross::dictionary::iterator;
    using cit = dross::dictionary::const_iterator;
    using copied = std::pair<std::string, dross::value>;
    const auto by_key = [](const auto& kv) -> const std::string& {
        return kv.first;
    };

    EXPECT_TRUE((std::is_same_v<std::iter_reference_t<it>, std::pair<const std::string&, dross::value&>>));
    EXPECT_TRUE((std::is_same_v<std::iter_reference_t<cit>, std::pair<const std::string&, const dross::value&>>));
    EXPECT_TRUE((std::is_same_v<std::iter_value_t<it>, copied>));
    EXPECT_TRUE((std::is_same_v<std::iter_value_t<cit>, copied>));
    EXPECT_TRUE((std::sortable<std::vector<std::iter_value_t<it>>::iterator, std::ranges::less, decltype(by_key)>));
}

TEST(dictionary_test, elements_kept_as_values_do_not_follow_the_dictionary)
{
    dross::dictionary d;
    d["a"] = dross::value(1);
    std::vector<std::iter_value_t<dross::dictionary::iterator>> kept(d.begin(), d.end());
    std::vector<std::iter_value_t<dross::dictionary::const_iterator>> kept_const(d.cbegin(), d.cend());

    d["a"] = dross::value(2);

    ASSERT_EQ(kept.size(), 1);
    EXPECT_EQ(kept[0].second, dross::value(1));
    ASSERT_EQ(kept_const.size(), 1);
    EXPECT_EQ(kept_const[0].second, dross::value(1));
}

TEST(dictionary_test, iterators_compare_with_const_iterators)
{
    dross::dictionary d;
    d["a"] = dross::value(1);

    const dross::dictionary::const_iterator converted = d.begin();
    EXPECT_EQ(converted, d.cbegin());
    EXPECT_TRUE(d.begin() == d.cbegin());
    EXPECT_TRUE(d.cbegin() == d.begin());
    EXPECT_TRUE(d.begin() != d.cend());
    EXPECT_TRUE(d.cend() != d.begin());
}

TEST(dictionary_test, iterators_assign_and_post_increment)
{
    dross::dictionary d;
    d["a"] = dross::value(1);
    d["b"] = dross::value(2);

    auto it = d.begin();
    auto previous = it++;
    EXPECT_EQ((*previous).first, "a");
    EXPECT_EQ((*it).first, "b");
    it = d.end();
    EXPECT_EQ(it, d.end());
    EXPECT_EQ(dross::dictionary::iterator(), dross::dictionary::iterator());

    const dross::dictionary& c = d;
    auto cit = c.begin();
    auto cprevious = cit++;
    EXPECT_EQ((*cprevious).first, "a");
    cit = c.end();
    EXPECT_EQ(cit, c.end());
    EXPECT_EQ(dross::dictionary::const_iterator(), dross::dictionary::const_iterator());
}

static_assert(std::is_nothrow_move_constructible_v<dross::dictionary::iterator>);
static_assert(std::is_nothrow_move_assignable_v<dross::dictionary::iterator>);
static_assert(std::is_nothrow_move_constructible_v<dross::dictionary::const_iterator>);
static_assert(std::is_nothrow_move_assignable_v<dross::dictionary::const_iterator>);

// A moved-from iterator stays usable: the move constructor leaves it
// default-constructed, and the move assignment leaves the target's position.
TEST(dictionary_test, moved_from_iterators_stay_usable)
{
    dross::dictionary d;
    d["a"] = dross::value(1);
    d["b"] = dross::value(2);

    auto source = std::next(d.begin());
    const auto moved(std::move(source));
    EXPECT_EQ((*moved).first, "b");
    EXPECT_EQ(source, dross::dictionary::iterator());
    source = d.begin();
    auto target = d.end();
    target = std::move(source);
    EXPECT_EQ(target, d.begin());
    EXPECT_EQ(source, d.end());

    const dross::dictionary& c = d;
    auto csource = std::next(c.begin());
    const auto cmoved(std::move(csource));
    EXPECT_EQ(cmoved, std::next(c.begin()));
    EXPECT_EQ(csource, dross::dictionary::const_iterator());
    csource = c.begin();
    auto ctarget = c.end();
    ctarget = std::move(csource);
    EXPECT_EQ(ctarget, c.begin());
    EXPECT_EQ(csource, c.end());
}

TEST(dictionary_test, ranges_algorithms_accept_a_dictionary)
{
    dross::dictionary d;
    d["a"] = dross::value(1);
    d["b"] = dross::value(2);

    const auto found = std::ranges::find_if(d, [](const auto& entry) {
        return entry.first == "b";
    });
    ASSERT_NE(found, d.end());
    EXPECT_EQ((*found).second, dross::value(2));
}

// =============================================================================
// Mixed Type Values
// =============================================================================

TEST(dictionary_test, mixed_types)
{
    dross::dictionary d;

    d["number"] = dross::value(42);
    d["string"] = dross::value(dross::string("hello"));
    d["double"] = dross::value(3.14);
    d["array"] = dross::value(dross::array{ 1, 2, 3 });

    EXPECT_EQ(d.size(), 4);
    EXPECT_TRUE(d["number"].is<dross::number>());
    EXPECT_TRUE(d["string"].is<dross::string>());
    EXPECT_TRUE(d["double"].is<dross::number>());
    EXPECT_TRUE(d["array"].is<dross::array>());
}

TEST(dictionary_test, nested_dictionaries)
{
    dross::dictionary inner;
    inner["inner_key"] = dross::value("inner_value");

    dross::dictionary outer;
    outer["inner_dict"] = dross::value(inner);
    outer["simple"] = dross::value(100);

    EXPECT_EQ(outer.size(), 2);
    EXPECT_TRUE(outer["inner_dict"].is<dross::dictionary>());
    EXPECT_TRUE(outer["simple"].is<dross::number>());

    auto nested = outer["inner_dict"].as<dross::dictionary>().value();
    EXPECT_EQ(nested.size(), 1);
    EXPECT_TRUE(nested.contains("inner_key"));
}

TEST(dictionary_test, dictionary_with_arrays)
{
    const dross::array arr1{ 1, 2, 3 };
    const dross::array arr2{ "a", "b", "c" };

    dross::dictionary d;
    d["numbers"] = dross::value(arr1);
    d["strings"] = dross::value(arr2);
    d["count"] = dross::value(2);

    EXPECT_EQ(d.size(), 3);

    auto numbers = d["numbers"].as<dross::array>().value();
    auto strings = d["strings"].as<dross::array>().value();

    EXPECT_EQ(numbers.length(), 3);
    EXPECT_EQ(strings.length(), 3);
}

// =============================================================================
// Edge Cases and Boundary Values
// =============================================================================

TEST(dictionary_test, empty_string_key)
{
    dross::dictionary d;

    d[""] = dross::value("empty key");
    EXPECT_TRUE(d.contains(""));
    EXPECT_EQ(d.size(), 1);

    EXPECT_EQ(d[""].as<dross::string>(), dross::string("empty key"));
}

TEST(dictionary_test, very_long_key)
{
    dross::dictionary d;
    const std::string long_key(1000, 'x');

    d[long_key] = dross::value("long key value");
    EXPECT_TRUE(d.contains(long_key));
    EXPECT_EQ(d.size(), 1);
}

TEST(dictionary_test, special_character_keys)
{
    dross::dictionary d;

    d["key with spaces"] = dross::value(1);
    d["key\nwith\nnewlines"] = dross::value(2);
    d["key\twith\ttabs"] = dross::value(3);
    d["key\"with\"quotes"] = dross::value(4);
    d["key\\with\\backslashes"] = dross::value(5);

    EXPECT_EQ(d.size(), 5);
    EXPECT_TRUE(d.contains("key with spaces"));
    EXPECT_TRUE(d.contains("key\nwith\nnewlines"));
    EXPECT_TRUE(d.contains("key\twith\ttabs"));
    EXPECT_TRUE(d.contains("key\"with\"quotes"));
    EXPECT_TRUE(d.contains("key\\with\\backslashes"));
}

TEST(dictionary_test, unicode_keys)
{
    dross::dictionary d;

    d["普通话"] = dross::value("Chinese");
    d["日本語"] = dross::value("Japanese");
    d["한국어"] = dross::value("Korean");
    d["العربية"] = dross::value("Arabic");
    d["🌍🌎🌏"] = dross::value("World");

    EXPECT_EQ(d.size(), 5);
    EXPECT_TRUE(d.contains("普通话"));
    EXPECT_TRUE(d.contains("日本語"));
    EXPECT_TRUE(d.contains("한국어"));
    EXPECT_TRUE(d.contains("العربية"));
    EXPECT_TRUE(d.contains("🌍🌎🌏"));
}

TEST(dictionary_test, overwrite_existing_key)
{
    dross::dictionary d;

    d["key"] = dross::value(1);
    EXPECT_EQ(d.size(), 1);
    EXPECT_EQ(d["key"].as<dross::number>(), dross::number(1));

    d["key"] = dross::value("overwritten");
    EXPECT_EQ(d.size(), 1);
    EXPECT_EQ(d["key"].as<dross::string>(), dross::string("overwritten"));

    d["key"] = dross::value(dross::array{ 1, 2, 3 });
    EXPECT_EQ(d.size(), 1);
    EXPECT_TRUE(d["key"].is<dross::array>());
}

// =============================================================================
// Copy Behavior Verification
// =============================================================================

TEST(dictionary_test, deep_copy_verification)
{
    dross::dictionary original;
    original["shared"] = dross::value("original");
    original["unique"] = dross::value(100);

    dross::dictionary copy = original;

    // Modify copy
    copy["shared"] = dross::value("modified");
    copy["new"] = dross::value(200);

    // Original should be unchanged
    EXPECT_EQ(original["shared"].as<dross::string>(), dross::string("original"));
    EXPECT_EQ(original.size(), 2);
    EXPECT_FALSE(original.contains("new"));

    EXPECT_EQ(copy["shared"].as<dross::string>(), dross::string("modified"));
    EXPECT_EQ(copy.size(), 3);
    EXPECT_TRUE(copy.contains("new"));

    EXPECT_NE(original, copy);
}

TEST(dictionary_test, assignment_chain)
{
    dross::dictionary d1;
    dross::dictionary d2;
    dross::dictionary d3;

    d1["first"] = dross::value(1);
    d2["second"] = dross::value(2);
    d3["third"] = dross::value(3);

    d1 = d2 = d3;

    EXPECT_EQ(d1, d2);
    EXPECT_EQ(d2, d3);
    EXPECT_TRUE(d1.contains("third"));
    EXPECT_TRUE(d2.contains("third"));
    EXPECT_FALSE(d1.contains("first"));
    EXPECT_FALSE(d2.contains("second"));

    // Verify independence after assignment
    d1["modified"] = dross::value(999);
    EXPECT_NE(d1, d2);
    EXPECT_EQ(d2, d3);
}

// =============================================================================
// Performance and Stress Tests
// =============================================================================

TEST(dictionary_test, many_keys)
{
    dross::dictionary d;
    const size_t count = 1000;

    for (size_t i = 0; i < count; ++i) {
        const std::string key = "key_" + std::to_string(i);
        d[key] = dross::value(static_cast<int>(i));
    }

    EXPECT_EQ(d.size(), count);

    // Verify all keys exist and have correct values
    for (size_t i = 0; i < count; ++i) {
        const std::string key = "key_" + std::to_string(i);
        EXPECT_TRUE(d.contains(key));
        EXPECT_EQ(d[key].as<dross::number>(), dross::number(static_cast<int>(i)));
    }
}

TEST(dictionary_test, repeated_operations)
{
    dross::dictionary d;

    // Add, modify, check pattern
    for (int i = 0; i < 100; ++i) {
        const std::string key = "item_" + std::to_string(i);
        d[key] = dross::value(i);
        EXPECT_TRUE(d.contains(key));

        // Modify
        d[key] = dross::value(i * 2);
        EXPECT_EQ(d[key].as<dross::number>(), dross::number(i * 2));
    }

    EXPECT_EQ(d.size(), 100);
}

TEST(dictionary_test, large_value_strings)
{
    dross::dictionary d;
    const std::string large_value(10000, 'A');

    d["large"] = dross::value(large_value);
    EXPECT_TRUE(d.contains("large"));
    EXPECT_EQ(d["large"].as<dross::string>(), dross::string(large_value));
}

TEST(dictionary_test, mixed_operations_stress)
{
    dross::dictionary d;

    // Complex sequence of operations
    d["base"] = dross::value("start");

    dross::dictionary copy = d;
    copy["additional"] = dross::value(42);

    d = copy;
    d["more"] = dross::value(dross::array{ 1, 2, 3 });

    dross::dictionary nested;
    nested["inner"] = dross::value("nested");
    d["nested_dict"] = dross::value(nested);

    EXPECT_EQ(d.size(), 4);
    EXPECT_TRUE(d.contains("base"));
    EXPECT_TRUE(d.contains("additional"));
    EXPECT_TRUE(d.contains("more"));
    EXPECT_TRUE(d.contains("nested_dict"));

    EXPECT_TRUE(d["more"].is<dross::array>());
    EXPECT_TRUE(d["nested_dict"].is<dross::dictionary>());
}

// =============================================================================
// API Completeness Tests
// =============================================================================

TEST(dictionary_test, api_completeness)
{
    dross::dictionary d;
    d["first"] = dross::value(1);
    d["second"] = dross::value(2);
    d["third"] = dross::value(3);

    // Test that all documented functionality works without using incomplete iterator types
    EXPECT_EQ(d.size(), 3);
    EXPECT_FALSE(d.empty());

    // Test key access
    EXPECT_TRUE(d.contains("first"));
    EXPECT_TRUE(d.contains("second"));
    EXPECT_TRUE(d.contains("third"));
    EXPECT_FALSE(d.contains("nonexistent"));

    // Test value access
    EXPECT_EQ(d["first"].as<dross::number>(), dross::number(1));
    EXPECT_EQ(d["second"].as<dross::number>(), dross::number(2));
    EXPECT_EQ(d["third"].as<dross::number>(), dross::number(3));
}

TEST(dictionary_test, const_dictionary_access)
{
    dross::dictionary d;
    d["alpha"] = dross::value("a");
    d["beta"] = dross::value("b");

    const dross::dictionary& const_d = d;

    // Test const access methods
    EXPECT_EQ(const_d.size(), 2);
    EXPECT_FALSE(const_d.empty());
    EXPECT_TRUE(const_d.contains("alpha"));
    EXPECT_TRUE(const_d.contains("beta"));

    // Test const operator[]
    EXPECT_EQ(const_d["alpha"].as<dross::string>(), dross::string("a"));
    EXPECT_EQ(const_d["beta"].as<dross::string>(), dross::string("b"));
}

namespace {

dross::dictionary two_entries()
{
    dross::dictionary d;
    d["a"] = dross::value(dross::number(1));
    d["b"] = dross::value(dross::string("two"));
    return d;
}

}  // namespace

TEST(dictionary_test, move_construction_takes_the_entries)
{
    dross::dictionary original = two_entries();
    const dross::dictionary moved(std::move(original));
    EXPECT_EQ(moved, two_entries());
    EXPECT_TRUE(original.empty());
}

TEST(dictionary_test, move_assignment_takes_the_entries)
{
    dross::dictionary original = two_entries();
    dross::dictionary target;
    target["old"] = dross::value(dross::number(0));
    target = std::move(original);
    EXPECT_EQ(target, two_entries());
    EXPECT_FALSE(target.contains("old"));
    EXPECT_TRUE(original.empty());
}

TEST(dictionary_test, moving_cannot_throw)
{
    EXPECT_TRUE(std::is_nothrow_move_constructible_v<dross::dictionary>);
    EXPECT_TRUE(std::is_nothrow_move_assignable_v<dross::dictionary>);
}

TEST(dictionary_test, move_assigning_to_itself_keeps_the_entries)
{
    dross::dictionary d = two_entries();
    dross::dictionary& same = d;
    d = std::move(same);
    EXPECT_EQ(d, two_entries());
}

// Every operation with no precondition has to work on a moved-from dictionary.
TEST(dictionary_test, moved_from_can_be_used_as_an_empty_dictionary)
{
    dross::dictionary original = two_entries();
    const dross::dictionary moved(std::move(original));

    EXPECT_EQ(original.size(), 0u);
    EXPECT_TRUE(original.empty());
    EXPECT_FALSE(original.contains("a"));
    EXPECT_EQ(original.begin(), original.end());
    EXPECT_EQ(dross::dictionary(original), dross::dictionary());
    EXPECT_EQ(original, dross::dictionary());
}

TEST(dictionary_test, moved_from_can_be_assigned_and_filled_again)
{
    dross::dictionary original = two_entries();
    dross::dictionary moved(std::move(original));

    original["c"] = dross::value(dross::number(3));
    EXPECT_EQ(original.size(), 1u);
    original = two_entries();
    EXPECT_EQ(original, two_entries());

    dross::dictionary emptied;
    moved = std::move(emptied);
    EXPECT_TRUE(moved.empty());
    emptied = std::move(moved);
    EXPECT_TRUE(emptied.empty());
}

TEST(dictionary_test, iterators_follow_the_entries_to_the_target_of_a_move)
{
    dross::dictionary original = two_entries();
    const auto first = original.begin();
    dross::dictionary moved(std::move(original));
    EXPECT_EQ(first, moved.begin());
}

// =============================================================================
// Order of the entries
// =============================================================================

namespace {

dross::dictionary package()
{
    dross::dictionary result;
    result["name"] = "dross";
    result["version"] = 4;
    result["authors"] = dross::array{ dross::value{ "one" } };
    result["license"] = "MIT";
    return result;
}

std::vector<std::string> package_keys()
{
    return { "name", "version", "authors", "license" };
}

}  // namespace

TEST(dictionary_test, entries_are_visited_in_the_order_they_were_added)
{
    dross::dictionary entries = package();
    EXPECT_EQ(keys_of(entries), package_keys());

    std::vector<std::string> visited;
    for (auto [key, held] : entries) {
        visited.push_back(key);
        held = nullptr;
    }
    EXPECT_EQ(visited, package_keys());
    EXPECT_FALSE(entries["license"]);
}

TEST(dictionary_test, assigning_to_a_key_that_is_there_keeps_its_place)
{
    dross::dictionary entries = package();
    entries["name"] = "other";
    EXPECT_EQ(keys_of(entries), package_keys());
    EXPECT_EQ(entries["name"], dross::value{ "other" });
}

TEST(dictionary_test, value_for_reads_and_changes_an_entry_without_adding_one)
{
    dross::dictionary entries = package();
    entries.value_for("name") = "other";
    EXPECT_EQ(entries["name"], dross::value{ "other" });
    EXPECT_THROW(static_cast<void>(entries.value_for("missing")), std::out_of_range);

    const dross::dictionary& read_only = entries;
    EXPECT_EQ(&read_only.value_for("version"), &read_only["version"]);
    EXPECT_THROW(static_cast<void>(read_only.value_for("missing")), std::out_of_range);
    EXPECT_EQ(keys_of(entries), package_keys());
}

TEST(dictionary_test, a_loop_visits_the_entries_added_during_it)
{
    dross::dictionary entries;
    entries["b"] = 1;
    std::vector<std::string> visited;
    for (const auto& [key, held] : entries) {
        visited.push_back(key);
        if (key == "b") {
            entries["c"] = 2;
            entries["a"] = 3;
        }
    }
    EXPECT_EQ(visited, (std::vector<std::string>{ "b", "c", "a" }));
}

TEST(dictionary_test, copies_keep_the_order)
{
    const dross::dictionary original = package();

    dross::dictionary copied(original);
    EXPECT_EQ(keys_of(copied), package_keys());
    copied["added"] = 1;
    EXPECT_EQ(keys_of(copied).back(), "added");
    EXPECT_EQ(original.size(), package_keys().size());

    dross::dictionary assigned;
    assigned["zebra"] = 1;
    assigned = original;
    EXPECT_EQ(keys_of(assigned), package_keys());

    // Without an array or a dictionary inside, assigning takes another path.
    dross::dictionary flat;
    flat["b"] = 1;
    flat["a"] = 2;
    dross::dictionary flat_target;
    flat_target["a"] = 3;
    flat_target = flat;
    EXPECT_EQ(keys_of(flat_target), (std::vector<std::string>{ "b", "a" }));
    flat_target["c"] = 4;
    EXPECT_EQ(keys_of(flat_target), (std::vector<std::string>{ "b", "a", "c" }));
    EXPECT_EQ(keys_of(flat), (std::vector<std::string>{ "b", "a" }));
}

TEST(dictionary_test, moves_keep_the_order_and_the_source_starts_again)
{
    dross::dictionary original = package();
    dross::dictionary moved(std::move(original));
    EXPECT_EQ(keys_of(moved), package_keys());

    original["z"] = 1;
    original["a"] = 2;
    EXPECT_EQ(keys_of(original), (std::vector<std::string>{ "z", "a" }));

    original = std::move(moved);
    EXPECT_EQ(keys_of(original), package_keys());
    moved["y"] = 1;
    moved["b"] = 2;
    EXPECT_EQ(keys_of(moved), (std::vector<std::string>{ "y", "b" }));
}

TEST(dictionary_test, copies_nested_deeper_than_the_recursion_keep_the_order)
{
    constexpr int kDepth = 200;
    dross::dictionary outer = package();
    for (int i = 0; i < kDepth; ++i) {
        dross::dictionary wrapper;
        wrapper["z"] = i;
        wrapper["inner"] = std::move(outer);
        wrapper["a"] = i;
        outer = std::move(wrapper);
    }

    const dross::dictionary copied(outer);
    EXPECT_EQ(copied, outer);
    const dross::dictionary* level = &copied;
    for (int i = 0; i < kDepth; ++i) {
        ASSERT_EQ(keys_of(*level), (std::vector<std::string>{ "z", "inner", "a" })) << i;
        level = (*level)["inner"].get_if<dross::dictionary>();
        ASSERT_NE(level, nullptr);
    }
    EXPECT_EQ(keys_of(*level), package_keys());
}

TEST(dictionary_test, adding_keeps_references_and_iterators_valid)
{
    dross::dictionary entries;
    dross::value& first = entries["m"];
    first = 1;
    auto position = entries.begin();
    for (int i = 0; i < 1000; ++i) {
        entries["key" + std::to_string(i)] = i;
    }
    EXPECT_EQ(&first, &entries["m"]);
    EXPECT_EQ((*position).first, "m");
    ++position;
    EXPECT_EQ((*position).first, "key0");
}

TEST(dictionary_test, comparing_ignores_the_order_but_not_the_entries)
{
    dross::dictionary lhs;
    lhs["a"] = 1;
    lhs["b"] = 2;
    dross::dictionary rhs;
    rhs["b"] = 2;
    rhs["a"] = 1;
    EXPECT_EQ(lhs, rhs);
    rhs["a"] = 3;
    EXPECT_NE(lhs, rhs);
    rhs["a"] = 1;
    rhs["c"] = 1;
    EXPECT_NE(lhs, rhs);
}
