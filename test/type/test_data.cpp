#include "dross/type.h"
#include "dross/type/data.h"
#include "dross/type/error.h"
#include "dross/type/value.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <sstream>
#include <string>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

using namespace dross;

// Construction Tests
TEST(data_test, default_construction)
{
    data d;
    EXPECT_TRUE(d.empty());
    EXPECT_EQ(d.size(), 0u);
    EXPECT_FALSE(d.bytes().has_value());
}

TEST(data_test, initializer_list_construction)
{
    data d{ 0x48, 0x65, 0x6C, 0x6C, 0x6F };
    EXPECT_FALSE(d.empty());
    EXPECT_EQ(d.size(), 5u);
    EXPECT_EQ(d[0], 0x48);
    EXPECT_EQ(d[4], 0x6F);
}

TEST(data_test, vector_construction)
{
    const std::vector<uint8_t> hello_bytes = { 0x48, 0x65, 0x6C, 0x6C, 0x6F };
    data d{ hello_bytes };
    EXPECT_FALSE(d.empty());
    EXPECT_EQ(d.size(), 5u);
    EXPECT_EQ(d[0], 0x48);
    EXPECT_EQ(d[4], 0x6F);
}

TEST(data_test, buffer_construction)
{
    const std::array<uint8_t, 5> buffer{ 0x48, 0x65, 0x6C, 0x6C, 0x6F };
    data d{ buffer.data(), buffer.size() };
    EXPECT_FALSE(d.empty());
    EXPECT_EQ(d.size(), 5u);
    EXPECT_EQ(d[0], 0x48);
    EXPECT_EQ(d[4], 0x6F);
}

TEST(data_test, string_construction)
{
    data d{ "Hello" };
    EXPECT_FALSE(d.empty());
    EXPECT_EQ(d.size(), 5u);
    EXPECT_EQ(d[0], 'H');
    EXPECT_EQ(d[4], 'o');
}

TEST(data_test, cstring_construction)
{
    const char* str = "Hello";
    data d{ str };
    EXPECT_FALSE(d.empty());
    EXPECT_EQ(d.size(), 5u);
    EXPECT_EQ(d[0], 'H');
    EXPECT_EQ(d[4], 'o');
}

TEST(data_test, copy_construction)
{
    data original{ "Hello" };
    data copy{ original };
    EXPECT_EQ(copy.size(), 5u);
    EXPECT_EQ(copy, original);
    ASSERT_TRUE(copy.bytes().has_value());
    ASSERT_TRUE(original.bytes().has_value());
    EXPECT_NE(copy.bytes().value(), original.bytes().value());  // Different memory locations
}

TEST(data_test, move_construction)
{
    data original{ "Hello" };
    const data moved{ std::move(original) };
    EXPECT_EQ(moved.size(), 5u);
    EXPECT_EQ(to_string(moved), "Hello");
    EXPECT_TRUE(original.empty());
}

// Moved-from state: every operation with no precondition has to work on a
// moved-from data.
TEST(data_test, moved_from_has_a_size)
{
    data original{ "Hello" };
    const data moved{ std::move(original) };
    EXPECT_EQ(original.size(), 0u);
}

TEST(data_test, moved_from_is_empty)
{
    data original{ "Hello" };
    const data moved{ std::move(original) };
    EXPECT_TRUE(original.empty());
}

TEST(data_test, moved_from_can_be_copied)
{
    data original{ "Hello" };
    const data moved{ std::move(original) };
    const data copy{ original };
    EXPECT_TRUE(copy.empty());
    EXPECT_EQ(copy, original);
}

TEST(data_test, moved_from_can_be_copy_assigned_from)
{
    data original{ "Hello" };
    const data moved{ std::move(original) };
    data target{ "World" };
    target = original;
    EXPECT_TRUE(target.empty());
}

TEST(data_test, moved_from_can_be_move_assigned_from)
{
    data original{ "Hello" };
    const data moved{ std::move(original) };
    data target{ "World" };
    target = std::move(original);
    EXPECT_TRUE(target.empty());
}

TEST(data_test, moved_from_can_be_assigned_a_new_value)
{
    data original{ "Hello" };
    const data moved{ std::move(original) };
    original = data{ "World" };
    EXPECT_EQ(to_string(original), "World");
}

TEST(data_test, moved_from_is_destructible)
{
    const data survivor{ "Hello" };
    {
        data original{ "Hello" };
        const data taken{ std::move(original) };
        EXPECT_EQ(taken.size(), 5u);
        EXPECT_TRUE(original.empty());
    }
    EXPECT_EQ(survivor.size(), 5u);
}

TEST(data_test, moved_from_survives_every_accessor)
{
    data original{ "Hello" };
    const data moved{ std::move(original) };

    EXPECT_EQ(original.size(), 0u);
    EXPECT_TRUE(original.empty());
    EXPECT_GT(original.max_size(), 0u);
    EXPECT_FALSE(original.bytes().has_value());
    EXPECT_FALSE(original.at(0).has_value());
    EXPECT_EQ(to_string(original), "");
    EXPECT_EQ(original.begin(), original.end());

    size_t visited = 0;
    for ([[maybe_unused]] const auto byte : original) {
        ++visited;
    }
    EXPECT_EQ(visited, 0u);

    EXPECT_EQ(original <=> data{}, std::strong_ordering::equal);

    original.reserve(16);
    original.append({ 0x01, 0x02 });
    EXPECT_EQ(original.size(), 2u);
    original.resize(4, 0xFF);
    EXPECT_EQ(original.size(), 4u);
    original.clear();
    EXPECT_TRUE(original.empty());
}

// Access Tests
TEST(data_test, index_access)
{
    data d{ "Hello" };
    EXPECT_EQ(d[0], 'H');
    EXPECT_EQ(d[1], 'e');
    EXPECT_EQ(d[2], 'l');
    EXPECT_EQ(d[3], 'l');
    EXPECT_EQ(d[4], 'o');
}

TEST(data_test, at_access)
{
    data d{ "Hello" };

    auto at0 = d.at(0);
    EXPECT_TRUE(at0.has_value());
    EXPECT_EQ(at0.value().get(), 'H');

    auto at4 = d.at(4);
    EXPECT_TRUE(at4.has_value());
    EXPECT_EQ(at4.value().get(), 'o');

    auto at5 = d.at(5);
    EXPECT_FALSE(at5.has_value());
    EXPECT_TRUE(at5.error() == std::errc::result_out_of_range);
}

TEST(data_test, bytes_access)
{
    data d{ "Hello" };
    auto bytes_opt = d.bytes();
    ASSERT_TRUE(bytes_opt.has_value());
    const uint8_t* bytes = bytes_opt.value();
    EXPECT_EQ(bytes[0], 'H');
    EXPECT_EQ(bytes[4], 'o');

    data empty;
    EXPECT_FALSE(empty.bytes().has_value());
}

TEST(data_test, bytes_operator)
{
    const data d{ "Hello" };
    static_assert(! std::is_convertible_v<data, const uint8_t*>);
    const auto* bytes = static_cast<const uint8_t*>(d);
    EXPECT_NE(bytes, nullptr);
    EXPECT_EQ(bytes[0], 'H');
    EXPECT_EQ(bytes[4], 'o');
}

// Modification Tests

TEST(data_test, append_data)
{
    data d1{ "Hello" };
    const data d2{ ", World!" };
    d1.append(d2);
    EXPECT_EQ(d1.size(), 13u);
    EXPECT_EQ(to_string(d1), "Hello, World!");
}

TEST(data_test, append_buffer)
{
    data d{ "Hello" };
    const std::array<uint8_t, 8> buffer{ ',', ' ', 'W', 'o', 'r', 'l', 'd', '!' };
    d.append(buffer.data(), buffer.size());
    EXPECT_EQ(d.size(), 13u);
    EXPECT_EQ(to_string(d), "Hello, World!");
}

TEST(data_test, append_initializer_list)
{
    data d{ "Hello" };
    d.append({ ',', ' ', 'W', 'o', 'r', 'l', 'd', '!' });
    EXPECT_EQ(d.size(), 13u);
    EXPECT_EQ(to_string(d), "Hello, World!");
}

TEST(data_test, clear)
{
    data d{ "Hello" };
    EXPECT_FALSE(d.empty());
    d.clear();
    EXPECT_TRUE(d.empty());
    EXPECT_EQ(d.size(), 0u);
}

TEST(data_test, resize)
{
    data d{ "Hello" };

    // Resize to larger size with default fill
    d.resize(10);
    EXPECT_EQ(d.size(), 10u);
    EXPECT_EQ(d[4], 'o');
    EXPECT_EQ(d[5], 0);

    // Resize to larger size with custom fill
    d.resize(12, 'X');
    EXPECT_EQ(d.size(), 12u);
    EXPECT_EQ(d[10], 'X');
    EXPECT_EQ(d[11], 'X');

    // Resize to smaller size
    d.resize(3);
    EXPECT_EQ(d.size(), 3u);
    EXPECT_EQ(to_string(d), "Hel");
}

TEST(data_test, reserve)
{
    data d;
    d.reserve(100);
    // Hard to test capacity directly, but should not crash
    EXPECT_TRUE(d.empty());
}

// Comparison Tests
TEST(data_test, equality)
{
    const data d1{ "Hello" };
    const data d2{ "Hello" };
    const data d3{ "World" };
    const data empty1;
    const data empty2;

    EXPECT_TRUE(d1.equals(d2));
    EXPECT_FALSE(d1.equals(d3));
    EXPECT_TRUE(empty1.equals(empty2));

    EXPECT_EQ(d1, d2);
    EXPECT_NE(d1, d3);
    EXPECT_EQ(empty1, empty2);
}

TEST(data_test, three_way_comparison)
{
    const data d1{ "Hello" };
    const data d2{ "Hello" };
    const data d3{ "World" };

    EXPECT_EQ(d1 <=> d2, std::strong_ordering::equal);
    EXPECT_EQ(d1 <=> d3, std::strong_ordering::less);
    EXPECT_EQ(d3 <=> d1, std::strong_ordering::greater);
}

// Operations Tests
TEST(data_test, concatenation)
{
    const data d1{ "Hello" };
    const data d2{ ", World!" };
    const data result = d1 + d2;

    EXPECT_EQ(result.size(), 13u);
    EXPECT_EQ(to_string(result), "Hello, World!");

    // Original data unchanged
    EXPECT_EQ(to_string(d1), "Hello");
    EXPECT_EQ(to_string(d2), ", World!");
}

TEST(data_test, concatenation_assignment)
{
    data d1{ "Hello" };
    const data d2{ ", World!" };
    d1 += d2;

    EXPECT_EQ(d1.size(), 13u);
    EXPECT_EQ(to_string(d1), "Hello, World!");
    EXPECT_EQ(to_string(d2), ", World!");  // d2 unchanged
}

// Assignment Tests
TEST(data_test, copy_assignment)
{
    data d1{ "Hello" };
    data d2{ "World" };
    d2 = d1;

    EXPECT_EQ(to_string(d2), "Hello");
    EXPECT_EQ(d1, d2);
    ASSERT_TRUE(d1.bytes().has_value());
    ASSERT_TRUE(d2.bytes().has_value());
    EXPECT_NE(d1.bytes().value(), d2.bytes().value());  // Different memory
}

TEST(data_test, move_assignment)
{
    data d1{ "Hello" };
    data d2{ "World" };
    d2 = std::move(d1);

    EXPECT_EQ(to_string(d2), "Hello");
    EXPECT_TRUE(d1.empty());
    EXPECT_EQ(d1.size(), 0u);
}

TEST(data_test, self_move_assignment)
{
    data d{ "Hello" };
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wself-move"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wself-move"
#endif
    d = std::move(d);  // Should leave the value alone
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
    EXPECT_EQ(to_string(d), "Hello");
}

TEST(data_test, self_assignment)
{
    data d{ "Hello" };
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wself-assign-overloaded"
#endif
    d = d;  // Should not crash
#ifdef __clang__
#pragma clang diagnostic pop
#endif
    EXPECT_EQ(to_string(d), "Hello");
}

// Conversion Tests
TEST(data_test, string_conversion)
{
    const data d{ "Hello, 世界!" };
    const std::string str = to_string(d);
    EXPECT_EQ(str, "Hello, 世界!");

    // Implicit conversion
    const std::string implicit = d;
    EXPECT_EQ(implicit, "Hello, 世界!");
}

TEST(data_test, empty_string_conversion)
{
    const data d;
    EXPECT_EQ(to_string(d), "");

    const std::string implicit = d;
    EXPECT_EQ(implicit, "");
}

// Iterator Tests
TEST(data_test, iterator_basic)
{
    data d{ "Hello" };
    auto it = d.begin();
    EXPECT_EQ(*it, 'H');
    ++it;
    EXPECT_EQ(*it, 'e');
    it++;
    EXPECT_EQ(*it, 'l');
}

TEST(data_test, iterator_range_based_for)
{
    const data d{ "Hello" };
    std::string result;
    for (const auto& byte : d) {
        result += static_cast<char>(byte);
    }
    EXPECT_EQ(result, "Hello");
}

TEST(data_test, iterator_empty)
{
    data d;
    EXPECT_EQ(d.begin(), d.end());
    EXPECT_EQ(d.cbegin(), d.cend());
}

TEST(data_test, iterator_stl_algorithms)
{
    data d{ 0x05, 0x01, 0x04, 0x02, 0x03 };

    // Sort using STL algorithm
    std::sort(d.begin(), d.end());

    EXPECT_EQ(d[0], 0x01);
    EXPECT_EQ(d[1], 0x02);
    EXPECT_EQ(d[2], 0x03);
    EXPECT_EQ(d[3], 0x04);
    EXPECT_EQ(d[4], 0x05);

    // Find using STL algorithm
    auto it = std::find(d.begin(), d.end(), 0x03);
    EXPECT_NE(it, d.end());
    EXPECT_EQ(*it, 0x03);
}

// An iterator compares with a const_iterator, and subtracts from one, in
// either order.
static_assert(std::totally_ordered_with<data::iterator, data::const_iterator>);
static_assert(std::sized_sentinel_for<data::const_iterator, data::iterator>);

// Iterators of either kind compare three-way among themselves, and a
// difference of two never throws.
static_assert(std::three_way_comparable<data::iterator>);
static_assert(std::three_way_comparable<data::const_iterator>);
static_assert(noexcept(std::declval<const data::iterator&>() - std::declval<const data::iterator&>()));
static_assert(noexcept(std::declval<const data::const_iterator&>() - std::declval<const data::const_iterator&>()));

TEST(data_test, iterators_compare_with_const_iterators)
{
    data d{ "Hello" };

    EXPECT_TRUE(d.begin() == d.cbegin());
    EXPECT_TRUE(d.cbegin() == d.begin());
    EXPECT_TRUE(d.begin() != d.cend());
    EXPECT_TRUE(d.begin() < d.cend());
    EXPECT_TRUE(d.cbegin() < d.end());
    EXPECT_TRUE(d.begin() <= d.cbegin());
    EXPECT_TRUE(d.end() > d.cbegin());
    EXPECT_TRUE(d.cend() >= d.end());
    EXPECT_EQ(d.cend() - d.begin(), 5);
    EXPECT_EQ(d.begin() - d.cend(), -5);
}

TEST(data_test, const_iterator)
{
    const data d{ "Hello" };

    auto it = d.begin();
    EXPECT_EQ(*it, 'H');

    auto cit = d.cbegin();
    EXPECT_EQ(*cit, 'H');

    // Range-based for with const data
    std::string result;
    for (const auto& byte : d) {
        result += static_cast<char>(byte);
    }
    EXPECT_EQ(result, "Hello");
}

// Value Integration Tests
TEST(data_test, value_integration)
{
    const data d{ "Hello" };
    const value v = d;

    EXPECT_TRUE(v.is<data>());
    EXPECT_FALSE(v.is<string>());

    auto retrieved = v.as<data>().value();
    EXPECT_EQ(to_string(retrieved), "Hello");
    EXPECT_EQ(retrieved, d);
}

TEST(data_test, value_assignment)
{
    const data d{ "Hello" };
    value v;
    v = d;

    EXPECT_TRUE(v.is<data>());

    auto retrieved = v.as<data>().value();
    EXPECT_EQ(to_string(retrieved), "Hello");
}

// Size and Capacity Tests
TEST(data_test, size_properties)
{
    data d;
    EXPECT_TRUE(d.empty());
    EXPECT_GT(d.max_size(), 0u);

    d.append({ 'A' });
    EXPECT_EQ(d.size(), 1u);
    EXPECT_FALSE(d.empty());
}

// Stream Output Tests
TEST(data_test, stream_output)
{
    const data d{ "Hello" };
    std::ostringstream oss;
    oss << d;
    EXPECT_EQ(oss.str(), "Hello");
}

TEST(data_test, stream_output_empty)
{
    const data d;
    std::ostringstream oss;
    oss << d;
    EXPECT_EQ(oss.str(), "");
}

// Binary Data Tests
TEST(data_test, binary_data)
{
    data d{ 0x00, 0xFF, 0x80, 0x7F, 0x01 };

    EXPECT_EQ(d.size(), 5u);
    EXPECT_EQ(d[0], 0x00);
    EXPECT_EQ(d[1], 0xFF);
    EXPECT_EQ(d[2], 0x80);
    EXPECT_EQ(d[3], 0x7F);
    EXPECT_EQ(d[4], 0x01);
}

// Edge Cases Tests
TEST(data_test, large_data)
{
    const std::vector<uint8_t> large_data(10000, 0xAB);
    data d{ large_data };

    EXPECT_EQ(d.size(), 10000u);
    EXPECT_EQ(d[0], 0xAB);
    EXPECT_EQ(d[9999], 0xAB);
}

TEST(data_test, unicode_string)
{
    const data d{ "Hello, 世界! 🌍" };
    const std::string str = to_string(d);
    EXPECT_EQ(str, "Hello, 世界! 🌍");
    EXPECT_GT(d.size(), 12u);  // More bytes than characters due to UTF-8
}

// Memory Safety Tests
TEST(data_test, memory_safety)
{
    data d{ "Hello" };

    // Add more data to potentially trigger reallocation
    d.append({ ',', ' ', 'W', 'o', 'r', 'l', 'd', '!' });

    // Data should still be correct after potential reallocation
    EXPECT_EQ(to_string(d), "Hello, World!");
    EXPECT_EQ(d.size(), 13u);
}