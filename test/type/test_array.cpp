#include "dross/type/array.h"
#include "dross/type/number.h"
#include "dross/type/string.h"
#include "dross/type/value.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <iterator>
#include <ranges>
#include <stdexcept>
#include <type_traits>
#include <utility>

// =============================================================================
// Basic Construction and Properties
// =============================================================================

TEST(array_test, default_constructor)
{
    const dross::array a;
    EXPECT_TRUE(a.empty());
    EXPECT_EQ(a.length(), 0);
}

TEST(array_test, initializer_list_constructor)
{
    const dross::array a = { 1, 2, 3, 4, 5 };
    EXPECT_FALSE(a.empty());
    EXPECT_EQ(a.length(), 5);
}

TEST(array_test, copy_constructor)
{
    const dross::array a = { 1, 2, 3 };
    dross::array b(a);
    EXPECT_EQ(a, b);
    EXPECT_EQ(b.length(), 3);

    // Verify deep copy
    b.append(4);
    EXPECT_NE(a, b);
    EXPECT_EQ(a.length(), 3);
    EXPECT_EQ(b.length(), 4);
}

TEST(array_test, empty_initializer_list)
{
    const dross::array a = {};
    EXPECT_TRUE(a.empty());
    EXPECT_EQ(a.length(), 0);
}

// =============================================================================
// Equality and Comparison
// =============================================================================

TEST(array_test, equals_method)
{
    const dross::array a = { 1, 2, 3 };
    const dross::array b = { 1, 2, 3 };
    const dross::array c = { 1, 2, 4 };
    const dross::array d = { 1, 2 };

    EXPECT_TRUE(a.equals(b));
    EXPECT_FALSE(a.equals(c));
    EXPECT_FALSE(a.equals(d));
}

TEST(array_test, equality_operators)
{
    const dross::array a = { 1, 2, 3 };
    const dross::array b = { 1, 2, 3 };
    const dross::array c = { 1, 2, 4 };

    EXPECT_TRUE(a == b);
    EXPECT_FALSE(a == c);
    EXPECT_FALSE(a != b);
    EXPECT_TRUE(a != c);
}

TEST(array_test, assignment_operator)
{
    const dross::array a = { 1, 2, 3 };
    dross::array b = { 4, 5 };

    b = a;
    EXPECT_EQ(a, b);
    EXPECT_EQ(b.length(), 3);

    // Verify deep copy
    b.append(6);
    EXPECT_NE(a, b);
}

TEST(array_test, self_assignment)
{
    dross::array a = { 1, 2, 3 };
    const dross::array& ref = a;
    a = ref;  // Self-assignment through reference
    EXPECT_EQ(a.length(), 3);
    EXPECT_EQ(a[0], dross::value(1));
}

// =============================================================================
// Element Access
// =============================================================================

TEST(array_test, subscript_operator_const)
{
    const dross::array a = { 10, 20, 30 };
    EXPECT_EQ(a[0], dross::value(10));
    EXPECT_EQ(a[1], dross::value(20));
    EXPECT_EQ(a[2], dross::value(30));
}

TEST(array_test, subscript_operator_mutable)
{
    dross::array a = { 10, 20, 30 };
    a[1] = dross::value(25);
    EXPECT_EQ(a[1], dross::value(25));
}

TEST(array_test, value_at_method)
{
    dross::array a = { 100, 200, 300 };
    EXPECT_EQ(a.value_at(0), dross::value(100));
    EXPECT_EQ(a.value_at(1), dross::value(200));
    EXPECT_EQ(a.value_at(2), dross::value(300));
}

TEST(array_test, a_const_array_gives_const_references)
{
    static_assert(std::is_same_v<decltype(std::declval<const dross::array&>().value_at(0)), const dross::value&>);
    static_assert(std::is_same_v<decltype(std::declval<const dross::array&>()[0]), const dross::value&>);
    static_assert(std::is_same_v<decltype(std::declval<dross::array&>().value_at(0)), dross::value&>);
    static_assert(std::is_same_v<decltype(std::declval<dross::array&>()[0]), dross::value&>);

    dross::array a{ 1, 2 };
    a.value_at(1) = dross::value(8);
    a[0] = dross::value(9);
    EXPECT_EQ(std::as_const(a).value_at(0), dross::value(9));
    EXPECT_EQ(std::as_const(a)[1], dross::value(8));
}

TEST(array_test, index_of_found)
{
    const dross::array a = { 10, 20, 30, 20, 40 };
    EXPECT_EQ(a.index_of(dross::value(10)), 0);
    EXPECT_EQ(a.index_of(dross::value(20)), 1);  // First occurrence
    EXPECT_EQ(a.index_of(dross::value(30)), 2);
    EXPECT_EQ(a.index_of(dross::value(40)), 4);
}

TEST(array_test, index_of_not_found)
{
    const dross::array a = { 10, 20, 30 };
    EXPECT_EQ(a.index_of(dross::value(50)), static_cast<size_t>(-1));
    EXPECT_EQ(a.index_of(dross::value(0)), static_cast<size_t>(-1));
}

TEST(array_test, index_of_empty_array)
{
    const dross::array a;
    EXPECT_EQ(a.index_of(dross::value(10)), static_cast<size_t>(-1));
}

// =============================================================================
// Element Modification
// =============================================================================

TEST(array_test, append_single_value)
{
    dross::array a;
    a.append(dross::value(1));
    EXPECT_EQ(a.length(), 1);
    EXPECT_EQ(a[0], dross::value(1));

    a.append(dross::value(2));
    a.append(dross::value(3));
    EXPECT_EQ(a.length(), 3);
    EXPECT_EQ(a[2], dross::value(3));
}

TEST(array_test, append_iterator_range)
{
    dross::array a = { 1, 2, 3 };
    dross::array b = { 4, 5, 6 };

    a.append(b.begin(), b.end());
    EXPECT_EQ(a.length(), 6);
    EXPECT_EQ(a[3], dross::value(4));
    EXPECT_EQ(a[5], dross::value(6));
}

TEST(array_test, append_const_iterator_range)
{
    dross::array a = { 1, 2, 3 };
    const dross::array b = { 4, 5, 6 };

    a.append(b.begin(), b.end());
    EXPECT_EQ(a.length(), 6);
    EXPECT_EQ(a[3], dross::value(4));
    EXPECT_EQ(a[5], dross::value(6));
}

TEST(array_test, append_empty_range)
{
    dross::array a = { 1, 2, 3 };
    dross::array b;

    a.append(b.begin(), b.end());
    EXPECT_EQ(a.length(), 3);
}

TEST(array_test, remove_existing_value)
{
    dross::array a = { 1, 2, 3, 2, 4 };
    a.remove(dross::value(2));

    EXPECT_EQ(a.length(), 3);
    EXPECT_EQ(a[0], dross::value(1));
    EXPECT_EQ(a[1], dross::value(3));
    EXPECT_EQ(a[2], dross::value(4));
}

TEST(array_test, remove_non_existing_value)
{
    dross::array a = { 1, 2, 3 };
    a.remove(dross::value(10));

    EXPECT_EQ(a.length(), 3);
}

TEST(array_test, remove_from_empty_array)
{
    dross::array a;
    a.remove(dross::value(1));

    EXPECT_TRUE(a.empty());
}

TEST(array_test, remove_all_elements)
{
    dross::array a = { 1, 1, 1 };
    a.remove(dross::value(1));

    EXPECT_TRUE(a.empty());
}

// =============================================================================
// Iterator Tests
// =============================================================================

TEST(array_test, iterator_basic)
{
    dross::array a = { 10, 20, 30 };
    auto it = a.begin();

    EXPECT_EQ(*it, dross::value(10));
    ++it;
    EXPECT_EQ(*it, dross::value(20));
    ++it;
    EXPECT_EQ(*it, dross::value(30));
    ++it;
    EXPECT_EQ(it, a.end());
}

TEST(array_test, const_iterator_basic)
{
    const dross::array a = { 10, 20, 30 };
    auto it = a.begin();

    EXPECT_EQ(*it, dross::value(10));
    ++it;
    EXPECT_EQ(*it, dross::value(20));
}

TEST(array_test, cbegin_cend)
{
    const dross::array a = { 5, 10, 15 };
    auto it = a.cbegin();

    EXPECT_EQ(*it, dross::value(5));
    ++it;
    EXPECT_EQ(*it, dross::value(10));
    ++it;
    EXPECT_EQ(*it, dross::value(15));
    ++it;
    EXPECT_EQ(it, a.cend());
}

TEST(array_test, iterator_comparison)
{
    dross::array a = { 1, 2, 3 };
    auto it1 = a.begin();
    auto it2 = a.begin();
    auto it3 = a.end();

    EXPECT_TRUE(it1 == it2);
    EXPECT_FALSE(it1 != it2);
    EXPECT_FALSE(it1 == it3);
    EXPECT_TRUE(it1 != it3);
}

TEST(array_test, empty_array_iterators)
{
    dross::array a;
    EXPECT_EQ(a.begin(), a.end());
    EXPECT_EQ(a.cbegin(), a.cend());
}

TEST(array_test, iterator_copy)
{
    dross::array a = { 1, 2, 3 };
    auto it1 = a.begin();
    ++it1;
    auto it2 = it1;  // Copy constructor

    EXPECT_EQ(it1, it2);
    EXPECT_EQ(*it1, *it2);
}

static_assert(std::forward_iterator<dross::array::iterator>);
static_assert(std::forward_iterator<dross::array::const_iterator>);
static_assert(std::ranges::forward_range<dross::array>);
static_assert(std::ranges::forward_range<const dross::array>);

// An iterator converts to a const_iterator, and the two compare in either order.
static_assert(std::is_convertible_v<dross::array::iterator, dross::array::const_iterator>);
static_assert(std::equality_comparable_with<dross::array::iterator, dross::array::const_iterator>);

TEST(array_test, iterators_compare_with_const_iterators)
{
    dross::array a{ 1, 2 };

    const dross::array::const_iterator converted = a.begin();
    EXPECT_EQ(converted, a.cbegin());
    EXPECT_TRUE(a.begin() == a.cbegin());
    EXPECT_TRUE(a.cbegin() == a.begin());
    EXPECT_TRUE(a.begin() != a.cend());
    EXPECT_TRUE(a.cend() != a.begin());
}

TEST(array_test, iterators_assign_and_post_increment)
{
    dross::array a{ 1, 2, 3 };

    auto it = a.begin();
    auto previous = it++;
    EXPECT_EQ(*previous, dross::value(1));
    EXPECT_EQ(*it, dross::value(2));
    it = a.end();
    EXPECT_EQ(it, a.end());
    EXPECT_EQ(dross::array::iterator(), dross::array::iterator());

    const dross::array& c = a;
    auto cit = c.begin();
    auto cprevious = cit++;
    EXPECT_EQ(*cprevious, dross::value(1));
    cit = c.end();
    EXPECT_EQ(cit, c.end());
    EXPECT_EQ(dross::array::const_iterator(), dross::array::const_iterator());
}

static_assert(std::is_nothrow_move_constructible_v<dross::array::iterator>);
static_assert(std::is_nothrow_move_assignable_v<dross::array::iterator>);
static_assert(std::is_nothrow_move_constructible_v<dross::array::const_iterator>);
static_assert(std::is_nothrow_move_assignable_v<dross::array::const_iterator>);

// A moved-from iterator stays usable: the move constructor leaves it
// default-constructed, and the move assignment leaves the target's position.
TEST(array_test, moved_from_iterators_stay_usable)
{
    dross::array a{ 1, 2, 3 };

    auto source = std::next(a.begin());
    const auto moved(std::move(source));
    EXPECT_EQ(*moved, dross::value(2));
    EXPECT_EQ(source, dross::array::iterator());
    source = a.begin();
    auto target = a.end();
    target = std::move(source);
    EXPECT_EQ(target, a.begin());
    EXPECT_EQ(source, a.end());

    const dross::array& c = a;
    auto csource = std::next(c.begin());
    const auto cmoved(std::move(csource));
    EXPECT_EQ(cmoved, std::next(c.begin()));
    EXPECT_EQ(csource, dross::array::const_iterator());
    csource = c.begin();
    auto ctarget = c.end();
    ctarget = std::move(csource);
    EXPECT_EQ(ctarget, c.begin());
    EXPECT_EQ(csource, c.end());
}

// =============================================================================
// Range-based for Loop Tests
// =============================================================================

TEST(array_test, range_for_mutable)
{
    dross::array a = { 1, 2, 3 };

    for (auto& val : a) {
        val = dross::value_cast<dross::number>(val) + dross::number(10);
    }

    EXPECT_EQ(a, (dross::array{ 11, 12, 13 }));
}

TEST(array_test, range_for_const)
{
    const dross::array a = { 10, 20, 30 };
    int sum = 0;

    for (const auto& val : a) {
        sum += static_cast<int>(dross::value_cast<dross::number>(val));
    }

    EXPECT_EQ(sum, 60);
}

TEST(array_test, ranges_algorithms_accept_an_array)
{
    dross::array a{ 1, 2, 3 };

    EXPECT_EQ(std::ranges::count(a, dross::value(2)), 1);
    EXPECT_EQ(*std::ranges::find(std::as_const(a), dross::value(3)), dross::value(3));
}

// =============================================================================
// Mixed Type Arrays
// =============================================================================

TEST(array_test, mixed_types)
{
    dross::array a;
    a.append(dross::value(42));
    a.append(dross::value(dross::string("hello")));
    a.append(dross::value(3.14));

    EXPECT_EQ(a.length(), 3);
    EXPECT_TRUE(a[0].is<dross::number>());
    EXPECT_TRUE(a[1].is<dross::string>());
    EXPECT_TRUE(a[2].is<dross::number>());
}

TEST(array_test, nested_arrays)
{
    const dross::array inner = { 1, 2, 3 };
    dross::array outer;
    outer.append(dross::value(inner));
    outer.append(dross::value(100));

    EXPECT_EQ(outer.length(), 2);
    EXPECT_TRUE(outer[0].is<dross::array>());
    EXPECT_TRUE(outer[1].is<dross::number>());

    auto nested = dross::value_cast<dross::array>(outer[0]);
    EXPECT_EQ(nested.length(), 3);
}

// =============================================================================
// Boundary and Error Cases
// =============================================================================

TEST(array_test, out_of_bounds_access_subscript)
{
    dross::array a = { 1, 2, 3 };

    EXPECT_THROW(a[3], std::out_of_range);
    EXPECT_THROW(a[100], std::out_of_range);

    const dross::array b = { 1, 2, 3 };
    EXPECT_THROW(b[3], std::out_of_range);
}

TEST(array_test, out_of_bounds_value_at)
{
    dross::array a = { 1, 2, 3 };

    EXPECT_THROW(a.value_at(3), std::out_of_range);
    EXPECT_THROW(a.value_at(100), std::out_of_range);
}

TEST(array_test, empty_array_access)
{
    dross::array a;

    EXPECT_THROW(a[0], std::out_of_range);
    EXPECT_THROW(a.value_at(0), std::out_of_range);
}

// =============================================================================
// Performance and Stress Tests
// =============================================================================

TEST(array_test, large_array)
{
    dross::array a;
    const size_t size = 10000;

    for (size_t i = 0; i < size; ++i) {
        a.append(dross::value(static_cast<int>(i)));
    }

    EXPECT_EQ(a.length(), size);
    EXPECT_EQ(a[0], dross::value(0));
    EXPECT_EQ(a[size - 1], dross::value(static_cast<int>(size - 1)));
}

TEST(array_test, many_operations)
{
    dross::array a;

    // Append many elements
    for (int i = 0; i < 100; ++i) {
        a.append(dross::value(i));
    }

    // Remove half of them
    for (int i = 0; i < 100; i += 2) {
        a.remove(dross::value(i));
    }

    EXPECT_EQ(a.length(), 50);

    // Verify remaining elements
    for (size_t i = 0; i < a.length(); ++i) {
        const int val = static_cast<int>(dross::value_cast<dross::number>(a[i]));
        EXPECT_EQ(val % 2, 1);  // Only odd numbers remain
    }
}

namespace {

dross::array three_elements()
{
    return dross::array{ dross::value(dross::number(1)), dross::value(dross::string("two")), dross::value(dross::number(3)) };
}

}  // namespace

TEST(array_test, move_construction_takes_the_elements)
{
    dross::array original = three_elements();
    const dross::array moved(std::move(original));
    EXPECT_EQ(moved, three_elements());
    EXPECT_TRUE(original.empty());
}

TEST(array_test, move_assignment_takes_the_elements)
{
    dross::array original = three_elements();
    dross::array target{ dross::value(dross::number(0)) };
    target = std::move(original);
    EXPECT_EQ(target, three_elements());
    EXPECT_TRUE(original.empty());
}

TEST(array_test, moving_cannot_throw)
{
    EXPECT_TRUE(std::is_nothrow_move_constructible_v<dross::array>);
    EXPECT_TRUE(std::is_nothrow_move_assignable_v<dross::array>);
}

TEST(array_test, move_assigning_to_itself_keeps_the_elements)
{
    dross::array a = three_elements();
    dross::array& same = a;
    a = std::move(same);
    EXPECT_EQ(a, three_elements());
}

// Every operation with no precondition has to work on a moved-from array.
TEST(array_test, moved_from_can_be_used_as_an_empty_array)
{
    dross::array original = three_elements();
    const dross::array moved(std::move(original));

    EXPECT_EQ(original.length(), 0u);
    EXPECT_TRUE(original.empty());
    EXPECT_EQ(original.begin(), original.end());
    EXPECT_EQ(dross::array(original), dross::array());
    EXPECT_EQ(original, dross::array());
}

TEST(array_test, appending_a_temporary_takes_its_contents)
{
    dross::value element{ three_elements() };
    dross::array a;
    a.append(std::move(element));
    EXPECT_EQ(a[0], dross::value(three_elements()));
    EXPECT_EQ(element, dross::value());
}

TEST(array_test, appending_a_named_value_leaves_it_alone)
{
    const dross::value expected{ three_elements() };
    dross::value element{ three_elements() };
    dross::array a;
    a.append(element);
    EXPECT_EQ(element, expected);
    element = 4;
    EXPECT_EQ(a[0], expected);
}

TEST(array_test, moved_from_can_be_assigned_and_filled_again)
{
    dross::array original = three_elements();
    dross::array moved(std::move(original));

    original.append(dross::value(dross::number(4)));
    EXPECT_EQ(original.length(), 1u);
    original = three_elements();
    EXPECT_EQ(original, three_elements());

    dross::array emptied;
    moved = std::move(emptied);
    EXPECT_TRUE(moved.empty());
    emptied = std::move(moved);
    EXPECT_TRUE(emptied.empty());
}

TEST(array_test, iterators_follow_the_elements_to_the_target_of_a_move)
{
    dross::array original = three_elements();
    const auto first = original.begin();
    dross::array moved(std::move(original));
    EXPECT_EQ(first, moved.begin());
}
