#include "dross/type.h"
#include "dross/type/boolean.h"

#include <gtest/gtest.h>

#include <compare>
#include <cstddef>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>

// =============================================================================
// Basic Construction and Properties
// =============================================================================

TEST(boolean_test, default_constructor)
{
    const dross::boolean b;
    EXPECT_FALSE(b.value());
    EXPECT_EQ(b, false);
    EXPECT_EQ(static_cast<std::string>(b), "false");
}

TEST(boolean_test, bool_constructor)
{
    const dross::boolean b_true{ true };
    const dross::boolean b_false{ false };

    EXPECT_TRUE(b_true.value());
    EXPECT_FALSE(b_false.value());
    EXPECT_EQ(b_true, true);
    EXPECT_EQ(b_false, false);
}

TEST(boolean_test, int_constructor)
{
    const dross::boolean b_zero{ 0 };
    const dross::boolean b_one{ 1 };
    const dross::boolean b_negative{ -42 };
    const dross::boolean b_large{ 999999 };

    EXPECT_FALSE(b_zero.value());
    EXPECT_TRUE(b_one.value());
    EXPECT_TRUE(b_negative.value());  // Non-zero is true
    EXPECT_TRUE(b_large.value());     // Non-zero is true
}

TEST(boolean_test, string_constructor)
{
    // Case variations
    const dross::boolean b_true1{ "true" };
    const dross::boolean b_true2{ "TRUE" };
    const dross::boolean b_true3{ "True" };
    const dross::boolean b_true4{ "1" };

    const dross::boolean b_false1{ "false" };
    const dross::boolean b_false2{ "FALSE" };
    const dross::boolean b_false3{ "False" };
    const dross::boolean b_false4{ "0" };

    // All true variations
    EXPECT_TRUE(b_true1.value());
    EXPECT_TRUE(b_true2.value());
    EXPECT_TRUE(b_true3.value());
    EXPECT_TRUE(b_true4.value());

    // All false variations
    EXPECT_FALSE(b_false1.value());
    EXPECT_FALSE(b_false2.value());
    EXPECT_FALSE(b_false3.value());
    EXPECT_FALSE(b_false4.value());
}

TEST(boolean_test, string_constructor_invalid)
{
    // Invalid strings default to false
    const dross::boolean b1{ "yes" };
    const dross::boolean b2{ "no" };
    const dross::boolean b3{ "invalid" };
    const dross::boolean b4{ "" };
    const dross::boolean b5{ "2" };

    EXPECT_FALSE(b1.value());
    EXPECT_FALSE(b2.value());
    EXPECT_FALSE(b3.value());
    EXPECT_FALSE(b4.value());
    EXPECT_FALSE(b5.value());
}

TEST(boolean_test, const_char_constructor)
{
    const dross::boolean b_true{ "true" };
    const dross::boolean b_false{ "false" };

    EXPECT_TRUE(b_true.value());
    EXPECT_FALSE(b_false.value());
}

namespace {

template <typename L, typename R>
concept compares_with_type = requires(const L l, const R r) { l == r; };

template <typename T>
concept checks_equality_with_type = requires(const dross::boolean b, const T t) { b.equals(t); };

}  // namespace

// Text and integers are read only when named; bool alone converts implicitly,
// so a C string cannot reach the bool constructor as "not null".
TEST(boolean_test, only_bool_converts_implicitly)
{
    static_assert(std::is_convertible_v<bool, dross::boolean>);
    static_assert(! std::is_convertible_v<const char*, dross::boolean>);
    static_assert(! std::is_convertible_v<std::string, dross::boolean>);
    static_assert(! std::is_convertible_v<int, dross::boolean>);
    static_assert(! std::is_convertible_v<dross::boolean, bool>);

    EXPECT_FALSE(dross::boolean{ "false" }.value());
    EXPECT_TRUE(dross::boolean{ 2 }.value());
}

// An integer of any width is read whole, not cut to an int.
TEST(boolean_test, integers_are_read_whole)
{
    static_assert(! std::is_constructible_v<dross::boolean, double>);

    const long long wide = 0x1'0000'0000;
    const std::size_t size = 0x1'0000'0000;
    EXPECT_TRUE(dross::boolean(wide).value());
    EXPECT_TRUE(dross::boolean(size).value());
    EXPECT_FALSE(dross::boolean(0L).value());
    EXPECT_TRUE(static_cast<bool>(dross::boolean{ true }));
}

// A pointer would convert to bool and read as "not null". Construction refuses
// any pointer but a C string, which it parses; assignment and comparison have
// no string reading, so they refuse a C string as well.
TEST(boolean_test, pointers_are_refused)
{
    static_assert(! std::is_constructible_v<dross::boolean, int*>);
    static_assert(! std::is_constructible_v<dross::boolean, const void*>);
    static_assert(! std::is_assignable_v<dross::boolean&, int*>);
    static_assert(! std::is_assignable_v<dross::boolean&, const char*>);
    static_assert(! compares_with_type<dross::boolean, int*>);
    static_assert(! compares_with_type<dross::boolean, const char*>);
    static_assert(! checks_equality_with_type<int*>);
    static_assert(! std::is_constructible_v<dross::boolean, std::nullptr_t>);
    static_assert(! std::is_assignable_v<dross::boolean&, std::nullptr_t>);
    static_assert(! compares_with_type<dross::boolean, std::nullptr_t>);
    static_assert(! checks_equality_with_type<std::nullptr_t>);
    static_assert(compares_with_type<dross::boolean, bool>);
    static_assert(checks_equality_with_type<bool>);

    std::string buffer = "false";
    const dross::boolean from_buffer(buffer.data());
    EXPECT_FALSE(from_buffer.value());

    // A literal 0 also converts to std::nullptr_t; refusing nullptr must not
    // take 0 away from the bool overloads.
    dross::boolean flag(true);
    flag = 0;  // NOLINT(modernize-use-bool-literals,readability-implicit-bool-conversion): the literal 0 is what is tested
    EXPECT_FALSE(flag.value());
    EXPECT_TRUE(flag.equals(0));
}

TEST(boolean_test, copy_constructor)
{
    const dross::boolean original{ true };
    dross::boolean copy(original);

    EXPECT_EQ(original, copy);
    EXPECT_TRUE(copy.value());

    // Verify deep copy
    copy = false;
    EXPECT_NE(original, copy);
    EXPECT_TRUE(original.value());
    EXPECT_FALSE(copy.value());
}

TEST(boolean_test, move_construction_takes_the_value)
{
    dross::boolean original{ true };
    const dross::boolean moved(std::move(original));

    EXPECT_TRUE(moved.value());
    EXPECT_FALSE(original.value());
}

// The target holds the other value first, so a source that kept what it was
// handed back would show it.
TEST(boolean_test, move_assignment_takes_the_value)
{
    for (const bool value : { true, false }) {
        SCOPED_TRACE(value);
        dross::boolean original{ value };
        dross::boolean target{ ! value };
        target = std::move(original);

        EXPECT_EQ(target.value(), value);
        EXPECT_FALSE(original.value());
    }
}

TEST(boolean_test, moving_cannot_throw)
{
    EXPECT_TRUE(std::is_nothrow_move_constructible_v<dross::boolean>);
    EXPECT_TRUE(std::is_nothrow_move_assignable_v<dross::boolean>);
}

TEST(boolean_test, move_assigning_to_itself_keeps_the_value)
{
    dross::boolean b{ true };
    dross::boolean& same = b;
    b = std::move(same);

    EXPECT_TRUE(b.value());
}

// Every operation with no precondition has to work on a moved-from boolean.
TEST(boolean_test, moved_from_can_be_used_as_false)
{
    dross::boolean original{ true };
    const dross::boolean moved(std::move(original));

    EXPECT_EQ(original, false);
    original = true;
    EXPECT_TRUE(original.value());
}

// =============================================================================
// String Conversion
// =============================================================================

TEST(boolean_test, string_conversion)
{
    const dross::boolean b_true{ true };
    const dross::boolean b_false{ false };

    // Implicit string conversion
    const std::string s_true = b_true;
    const std::string s_false = b_false;
    EXPECT_EQ(s_true, "true");
    EXPECT_EQ(s_false, "false");

    // Explicit string conversion
    EXPECT_EQ(static_cast<std::string>(b_true), "true");
    EXPECT_EQ(static_cast<std::string>(b_false), "false");
}

// =============================================================================
// Equality and Comparison
// =============================================================================

TEST(boolean_test, equals_method)
{
    const dross::boolean b1{ true };
    const dross::boolean b2{ true };
    const dross::boolean b3{ false };

    EXPECT_TRUE(b1.equals(b2));
    EXPECT_FALSE(b1.equals(b3));
    EXPECT_TRUE(b1.equals(true));
    EXPECT_FALSE(b1.equals(false));
    EXPECT_TRUE(b3.equals(false));
    EXPECT_FALSE(b3.equals(true));
}

TEST(boolean_test, equality_operators)
{
    const dross::boolean b_true{ true };
    const dross::boolean b_false{ false };

    EXPECT_TRUE(b_true == b_true);
    EXPECT_TRUE(b_false == b_false);
    EXPECT_FALSE(b_true == b_false);
    EXPECT_FALSE(b_false == b_true);

    EXPECT_FALSE(b_true != b_true);
    EXPECT_FALSE(b_false != b_false);
    EXPECT_TRUE(b_true != b_false);
    EXPECT_TRUE(b_false != b_true);
}

TEST(boolean_test, equality_with_bool)
{
    const dross::boolean b_true{ true };
    const dross::boolean b_false{ false };

    EXPECT_TRUE(b_true == true);
    EXPECT_FALSE(b_true == false);
    EXPECT_TRUE(b_false == false);
    EXPECT_FALSE(b_false == true);

    EXPECT_FALSE(b_true != true);
    EXPECT_TRUE(b_true != false);
    EXPECT_FALSE(b_false != false);
    EXPECT_TRUE(b_false != true);
}

TEST(boolean_test, three_way_comparison)
{
    const dross::boolean b_true{ true };
    const dross::boolean b_false{ false };

    // false < true
    EXPECT_LT(b_false, b_true);
    EXPECT_GT(b_true, b_false);
    EXPECT_LE(b_false, b_true);
    EXPECT_GE(b_true, b_false);

    // Equal values
    EXPECT_GE(b_true, b_true);
    EXPECT_LE(b_true, b_true);
    EXPECT_GE(b_false, b_false);
    EXPECT_LE(b_false, b_false);

    // Spaceship operator
    EXPECT_EQ(b_false <=> b_true, std::strong_ordering::less);
    EXPECT_EQ(b_true <=> b_false, std::strong_ordering::greater);
    EXPECT_EQ(b_true <=> b_true, std::strong_ordering::equal);
    EXPECT_EQ(b_false <=> b_false, std::strong_ordering::equal);
}

// =============================================================================
// Assignment Operations
// =============================================================================

TEST(boolean_test, assignment_operators)
{
    dross::boolean b;

    // Assign from boolean
    const dross::boolean b_true{ true };
    b = b_true;
    EXPECT_TRUE(b.value());
    EXPECT_EQ(b, b_true);

    // Assign from bool
    b = false;
    EXPECT_FALSE(b.value());
    EXPECT_EQ(b, false);

    b = true;
    EXPECT_TRUE(b.value());
    EXPECT_EQ(b, true);
}

// =============================================================================
// Logical Operations
// =============================================================================

TEST(boolean_test, logical_not)
{
    const dross::boolean b_true{ true };
    const dross::boolean b_false{ false };

    EXPECT_EQ(! b_true, false);
    EXPECT_EQ(! b_false, true);
    EXPECT_EQ(! ! b_true, true);
    EXPECT_EQ(! ! b_false, false);
}

TEST(boolean_test, logical_and)
{
    const dross::boolean t{ true };
    const dross::boolean f{ false };

    EXPECT_EQ(t && t, true);
    EXPECT_EQ(t && f, false);
    EXPECT_EQ(f && t, false);
    EXPECT_EQ(f && f, false);
}

TEST(boolean_test, logical_or)
{
    const dross::boolean t{ true };
    const dross::boolean f{ false };

    EXPECT_EQ(t || t, true);
    EXPECT_EQ(t || f, true);
    EXPECT_EQ(f || t, true);
    EXPECT_EQ(f || f, false);
}

TEST(boolean_test, complex_logical_expressions)
{
    const dross::boolean a{ true };
    const dross::boolean b{ false };
    const dross::boolean c{ true };

    // (a && b) || c
    EXPECT_EQ((a && b) || c, true);

    // a && (b || c)
    EXPECT_EQ(a && (b || c), true);

    // !(a && b)
    EXPECT_EQ(! (a && b), true);

    // !a || !b
    EXPECT_EQ(! a || ! b, true);
}

// =============================================================================
// Type Conversions
// =============================================================================

TEST(boolean_test, bool_conversion)
{
    const dross::boolean b_true{ true };
    const dross::boolean b_false{ false };

    // Implicit conversion in conditionals
    if (b_true) {
        SUCCEED();
    } else {
        FAIL() << "True boolean should evaluate to true in conditional";
    }

    if (! b_false) {
        SUCCEED();
    } else {
        FAIL() << "False boolean should evaluate to false in conditional";
    }

    // Explicit conversion
    const bool native_true = static_cast<bool>(b_true);
    const bool native_false = static_cast<bool>(b_false);

    EXPECT_TRUE(native_true);
    EXPECT_FALSE(native_false);
}

// =============================================================================
// Edge Cases
// =============================================================================

TEST(boolean_test, self_assignment)
{
    dross::boolean b{ true };
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wself-assign-overloaded"
#endif
    b = b;  // Self-assignment
#ifdef __clang__
#pragma clang diagnostic pop
#endif
    EXPECT_TRUE(b.value());
}

TEST(boolean_test, chain_operations)
{
    dross::boolean a{ true };
    dross::boolean b{ false };
    const dross::boolean c{ true };

    // Chain assignments
    a = b = c;
    EXPECT_TRUE(a.value());
    EXPECT_TRUE(b.value());
    EXPECT_TRUE(c.value());
}

// =============================================================================
// Stream Output
// =============================================================================

TEST(boolean_test, stream_output)
{
    const dross::boolean b_true{ true };
    const dross::boolean b_false{ false };

    std::ostringstream oss_true;
    oss_true << b_true;
    EXPECT_EQ(oss_true.str(), "true");

    std::ostringstream oss_false;
    oss_false << b_false;
    EXPECT_EQ(oss_false.str(), "false");

    // Multiple values
    std::ostringstream oss_multiple;
    oss_multiple << b_true << " and " << b_false;
    EXPECT_EQ(oss_multiple.str(), "true and false");
}

// =============================================================================
// STL-style to_string Function
// =============================================================================

TEST(boolean_test, stl_style_to_string)
{
    using dross::to_string;  // ADL demonstration

    const dross::boolean b_true{ true };
    const dross::boolean b_false{ false };

    // STL-style conversion
    EXPECT_EQ(to_string(b_true), "true");
    EXPECT_EQ(to_string(b_false), "false");

    // With explicit namespace
    EXPECT_EQ(dross::to_string(b_true), "true");
    EXPECT_EQ(dross::to_string(b_false), "false");
}
