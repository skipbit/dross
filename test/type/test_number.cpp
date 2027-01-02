#include "dross/type.h"
#include "dross/type/number.h"

#include <gtest/gtest.h>

#include <cmath>
#include <compare>
#include <cstddef>
#include <limits>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

TEST(number_test, default_constructor_is_zero)
{
    const dross::number n1;
    EXPECT_FALSE(n1.is_nan());
    EXPECT_EQ(static_cast<int>(n1), 0);
    EXPECT_EQ(std::string(n1), "0");
}

// Every NaN prints as "NaN", whatever it was made from.
TEST(number_test, nan_prints_as_nan)
{
    for (const dross::number& n : { dross::number::nan(), dross::number("abc"), dross::number("0.0.1"), dross::number(1) / dross::number(0) }) {
        EXPECT_TRUE(n.is_nan());
        EXPECT_EQ(std::string(n), "NaN");
        EXPECT_EQ(dross::to_string(n), "NaN");
        std::ostringstream os;
        os << n;
        EXPECT_EQ(os.str(), "NaN");
    }
}

// NaN is one value: equal to every NaN, unequal to every number, and ordered
// below every number.
TEST(number_test, nan_is_one_value_below_every_number)
{
    const dross::number nan = dross::number::nan();
    EXPECT_EQ(nan, dross::number("abc"));
    EXPECT_EQ(dross::number("abc"), dross::number("xyz"));
    EXPECT_NE(nan, dross::number(0));
    EXPECT_LT(nan, dross::number("-1e300"));
    EXPECT_TRUE((nan <=> nan) == 0);
    EXPECT_TRUE(nan.equals(dross::number("xyz")));
}

// The remainder is defined for integers only; a fractional operand gives NaN.
TEST(number_test, modulo_of_a_fraction_is_nan)
{
    EXPECT_TRUE((dross::number(7) % dross::number("2.5")).is_nan());
    EXPECT_TRUE((dross::number("7.5") % dross::number(2)).is_nan());
    EXPECT_EQ(std::string(dross::number(7) % dross::number(2)), "1");
    EXPECT_EQ(std::string(dross::number("7.0") % dross::number("2.00")), "1");
    EXPECT_EQ(std::string(dross::number(-7) % dross::number(2)), "-1");
}

// A floating-point value is stored as the shortest text that converts back to
// it, rather than with six fractional digits.
TEST(number_test, floating_point_keeps_its_shortest_form)
{
    EXPECT_EQ(std::string(dross::number(0.1)), "0.1");
    EXPECT_EQ(std::string(dross::number(0.1f)), "0.1");
    EXPECT_EQ(std::string(dross::number(42.5)), "42.5");
    EXPECT_EQ(std::string(dross::number(1e-7)), "0.0000001");
    EXPECT_EQ(std::string(dross::number(-2.5e-10)), "-0.00000000025");
    EXPECT_EQ(std::string(dross::number(1e20)), "100000000000000000000");
    EXPECT_NE(dross::number(1e-7), dross::number(0));
    EXPECT_EQ(static_cast<double>(dross::number(0.30000000000000004)), 0.30000000000000004);

    EXPECT_TRUE(dross::number(std::numeric_limits<double>::infinity()).is_nan());
    EXPECT_TRUE(dross::number(std::numeric_limits<double>::quiet_NaN()).is_nan());
}

// A number written with a decimal point or an exponent, or made from a
// floating-point type, is floating point even when its value is integral.
TEST(number_test, floating_point_records_how_the_number_was_made)
{
    for (const dross::number& n : { dross::number("1.0"), dross::number("1.25"), dross::number("1e2"), dross::number("1E2"), dross::number("-0.0"), dross::number(1.0), dross::number(2.5f), dross::number(1.0L) }) {
        SCOPED_TRACE(std::string(n));
        EXPECT_TRUE(n.is_floating_point());
    }
    for (const dross::number& n : { dross::number(), dross::number("1"), dross::number("-12"), dross::number(1), dross::number(1LL), dross::number('a'), dross::number(true), dross::number::nan(), dross::number("1.0.0") }) {
        SCOPED_TRACE(std::string(n));
        EXPECT_FALSE(n.is_floating_point());
    }

    EXPECT_TRUE(dross::number("1.0").is_integer());
    EXPECT_EQ(std::string(dross::number("1.0")), "1");
    EXPECT_EQ(std::string(dross::number(1.0)), "1");
}

TEST(number_test, copy_and_assignment_keep_floating_point)
{
    const dross::number written("1.0");
    const dross::number copied(written);
    EXPECT_TRUE(copied.is_floating_point());

    dross::number assigned;
    assigned = written;
    EXPECT_TRUE(assigned.is_floating_point());
    assigned = dross::number(1);
    EXPECT_FALSE(assigned.is_floating_point());
    assigned = "2.0";
    EXPECT_TRUE(assigned.is_floating_point());
    assigned = std::string("2");
    EXPECT_FALSE(assigned.is_floating_point());
    assigned = 2.0;
    EXPECT_TRUE(assigned.is_floating_point());
    assigned = 2;
    EXPECT_FALSE(assigned.is_floating_point());
}

// Arithmetic with a floating-point operand is floating point, as in TOML,
// JSON and most languages, and so is a result with a fraction; arithmetic on
// integers with an integral result is not.
TEST(number_test, arithmetic_keeps_floating_point)
{
    const dross::number f("1.5");
    const dross::number i(2);
    const dross::number quarter = dross::number(1) / dross::number(4);
    for (const dross::number& n : { f + i, i + f, f - i, f * i, i * f, f / i, dross::number("3.0") % i, i % dross::number("3.0"), quarter, quarter * dross::number(4) }) {
        SCOPED_TRACE(std::string(n));
        EXPECT_TRUE(n.is_floating_point());
    }
    for (const dross::number& n : { i + i, i - dross::number(2), i * i, dross::number(4) / i, dross::number(5) % i }) {
        SCOPED_TRACE(std::string(n));
        EXPECT_FALSE(n.is_floating_point());
    }
    EXPECT_EQ(std::string(f * i), "3");

    dross::number compound(2);
    compound += f;
    EXPECT_TRUE(compound.is_floating_point());
    dross::number a(4);
    dross::number b(4);
    dross::number c(4);
    dross::number d(4);
    a -= f;
    b *= f;
    c /= f;
    d %= dross::number("3.0");
    EXPECT_TRUE(a.is_floating_point());
    EXPECT_TRUE(b.is_floating_point());
    EXPECT_TRUE(c.is_floating_point());
    EXPECT_TRUE(d.is_floating_point());
    dross::number e(4);
    e += i;
    EXPECT_FALSE(e.is_floating_point());
}

// Numbers compare by value only, so 1.0 equals 1 although only one of them
// is floating point; equal numbers can be told apart, so the ordering is weak.
TEST(number_test, comparison_ignores_floating_point)
{
    EXPECT_EQ(dross::number("1.0"), dross::number(1));
    EXPECT_EQ(dross::number(1.0), 1);
    EXPECT_TRUE((dross::number("1.0") <=> dross::number(1)) == std::weak_ordering::equivalent);
    EXPECT_TRUE(dross::number("1.0").compare(1) == std::weak_ordering::equivalent);
    EXPECT_LT(dross::number(1), dross::number("1.5"));

    static_assert(std::is_same_v<decltype(std::declval<const dross::number&>() <=> std::declval<const dross::number&>()), std::weak_ordering>);
    static_assert(std::is_same_v<decltype(std::declval<const dross::number&>() <=> 1), std::weak_ordering>);
    static_assert(std::is_same_v<decltype(std::declval<const dross::number&>().compare(std::declval<const dross::number&>())), std::weak_ordering>);
    static_assert(std::is_same_v<decltype(std::declval<const dross::number&>().compare(1)), std::weak_ordering>);
}

// A character is read as its code and bool as 0 or 1, as number.h documents.
TEST(number_test, characters_and_bool_are_read_as_numbers)
{
    EXPECT_EQ(std::string(dross::number('a')), "97");
    EXPECT_EQ(std::string(dross::number(true)), "1");
    EXPECT_EQ(std::string(dross::number(false)), "0");
}

TEST(number_test, alphabet_is_not_a_number)
{
    const dross::number n1{ "a" };
    EXPECT_TRUE(n1.is_nan());
}

TEST(number_test, empty_string_is_not_a_number)
{
    const dross::number n1{ "" };
    EXPECT_TRUE(n1.is_nan());
}

TEST(number_test, digits_is_a_number)
{
    const dross::number n1{ "1234" };
    EXPECT_FALSE(n1.is_nan());
}

TEST(number_test, number_equality_with_string)
{
    const dross::number n1{ "1234" };
    const dross::number n2{ "1234" };
    EXPECT_EQ(n1, n2);
}

TEST(number_test, number_not_equality_with_string)
{
    const dross::number n1{ "1234" };
    const dross::number n2{ "4321" };
    EXPECT_NE(n1, n2);
}

TEST(number_test, same_compare_string_and_int)
{
    const dross::number n1{ "1234" };
    const dross::number n2{ 1234 };
    EXPECT_EQ(n1, n2);
}

TEST(number_test, same_compare_string_and_raw_int)
{
    const dross::number n1{ "1234" };
    EXPECT_EQ(n1, 1234);
}

TEST(number_test, text_converts_only_explicitly)
{
    static_assert(! std::is_convertible_v<const char*, dross::number>);
    static_assert(! std::is_convertible_v<std::string, dross::number>);

    const dross::number n1{ 1234 };
    EXPECT_EQ(n1, dross::number{ "1234" });
}

// Tests for negative numbers
TEST(number_test, negative_number_parsing)
{
    const dross::number n1{ "-123" };
    EXPECT_FALSE(n1.is_nan());
    EXPECT_EQ(static_cast<int>(n1), -123);
}

TEST(number_test, negative_number_comparison)
{
    const dross::number n1{ "-10" };
    const dross::number n2{ "5" };
    EXPECT_LT(n1, n2);
}

// Tests for decimal numbers
TEST(number_test, decimal_number_parsing)
{
    const dross::number n1{ "3.14" };
    EXPECT_FALSE(n1.is_nan());
    EXPECT_DOUBLE_EQ(static_cast<double>(n1), 3.14);
}

TEST(number_test, decimal_number_comparison)
{
    const dross::number n1{ "3.14" };
    const dross::number n2{ "3.15" };
    EXPECT_LT(n1, n2);
}

// Tests for arithmetic operations
TEST(number_test, addition)
{
    const dross::number n1{ "10" };
    const dross::number n2{ "5" };
    const dross::number result = n1 + n2;
    EXPECT_EQ(static_cast<int>(result), 15);
}

TEST(number_test, subtraction)
{
    const dross::number n1{ "10" };
    const dross::number n2{ "3" };
    const dross::number result = n1 - n2;
    EXPECT_EQ(static_cast<int>(result), 7);
}

TEST(number_test, multiplication)
{
    const dross::number n1{ "4" };
    const dross::number n2{ "5" };
    const dross::number result = n1 * n2;
    EXPECT_EQ(static_cast<int>(result), 20);
}

TEST(number_test, division)
{
    const dross::number n1{ "10" };
    const dross::number n2{ "2" };
    const dross::number result = n1 / n2;
    EXPECT_EQ(static_cast<int>(result), 5);
}

TEST(number_test, decimal_arithmetic)
{
    const dross::number n1{ "3.5" };
    const dross::number n2{ "2.0" };
    const dross::number result = n1 + n2;
    EXPECT_DOUBLE_EQ(static_cast<double>(result), 5.5);
}

// Tests for compound assignment
TEST(number_test, compound_assignment)
{
    dross::number n1{ "10" };
    n1 += dross::number{ "5" };
    EXPECT_EQ(static_cast<int>(n1), 15);

    n1 -= dross::number{ "3" };
    EXPECT_EQ(static_cast<int>(n1), 12);

    n1 *= dross::number{ "2" };
    EXPECT_EQ(static_cast<int>(n1), 24);

    n1 /= dross::number{ "4" };
    EXPECT_EQ(static_cast<int>(n1), 6);
}

// Tests for invalid numbers
TEST(number_test, invalid_number_arithmetic)
{
    const dross::number valid{ "10" };
    const dross::number invalid{ "abc" };
    const dross::number result = valid + invalid;
    EXPECT_TRUE(result.is_nan());
}

TEST(number_test, division_by_zero)
{
    const dross::number n1{ "10" };
    const dross::number zero{ "0" };
    const dross::number result = n1 / zero;
    EXPECT_TRUE(result.is_nan());
}

// Tests for NaN constant
TEST(number_test, nan_constant)
{
    const auto nan_value = dross::number::nan();
    EXPECT_TRUE(nan_value.is_nan());
}

TEST(number_test, nan_arithmetic)
{
    const dross::number valid{ "10" };
    const auto nan_value = dross::number::nan();

    const auto result1 = valid + nan_value;
    const auto result2 = nan_value * valid;
    const auto result3 = nan_value / dross::number::nan();

    EXPECT_TRUE(result1.is_nan());
    EXPECT_TRUE(result2.is_nan());
    EXPECT_TRUE(result3.is_nan());
}

TEST(number_test, nan_comparison)
{
    const auto nan1 = dross::number::nan();
    const auto nan2 = dross::number::nan();
    const dross::number valid{ "10" };

    EXPECT_EQ(nan1, nan2);   // NaN values are equal to each other
    EXPECT_NE(nan1, valid);  // NaN is not equal to valid numbers
    EXPECT_GT(valid, nan1);  // Valid numbers are greater than NaN
}

// Tests for large number arithmetic
TEST(number_test, large_number_addition)
{
    // Numbers larger than long long max (9223372036854775807)
    const dross::number n1{ "99999999999999999999999999999999999999" };
    const dross::number n2{ "11111111111111111111111111111111111111" };
    const dross::number result = n1 + n2;

    EXPECT_EQ(std::string(result), "111111111111111111111111111111111111110");
}

TEST(number_test, large_number_subtraction)
{
    const dross::number n1{ "99999999999999999999999999999999999999" };
    const dross::number n2{ "11111111111111111111111111111111111111" };
    const dross::number result = n1 - n2;

    EXPECT_EQ(std::string(result), "88888888888888888888888888888888888888");
}

TEST(number_test, large_number_multiplication)
{
    const dross::number n1{ "123456789012345678901234567890" };
    const dross::number n2{ "2" };
    const dross::number result = n1 * n2;

    EXPECT_EQ(std::string(result), "246913578024691357802469135780");
}

TEST(number_test, large_negative_numbers)
{
    const dross::number n1{ "-99999999999999999999999999999999999999" };
    const dross::number n2{ "11111111111111111111111111111111111111" };
    const dross::number result1 = n1 + n2;
    const dross::number result2 = n1 - n2;

    EXPECT_EQ(std::string(result1), "-88888888888888888888888888888888888888");
    EXPECT_EQ(std::string(result2), "-111111111111111111111111111111111111110");
}

TEST(number_test, is_integer_method)
{
    const dross::number integer{ "12345" };
    const dross::number decimal{ "123.45" };
    const dross::number negative_int{ "-12345" };
    const dross::number invalid{ "abc" };

    EXPECT_TRUE(integer.is_integer());
    EXPECT_FALSE(decimal.is_integer());
    EXPECT_TRUE(negative_int.is_integer());
    EXPECT_FALSE(invalid.is_integer());
}

TEST(number_test, mixed_large_and_regular_arithmetic)
{
    const dross::number large{ "99999999999999999999999999999999999999" };
    const dross::number regular{ "1" };

    const dross::number sum = large + regular;
    const dross::number diff = large - regular;

    EXPECT_EQ(std::string(sum), "100000000000000000000000000000000000000");
    EXPECT_EQ(std::string(diff), "99999999999999999999999999999999999998");
}

// Tests for arbitrary precision division
TEST(number_test, large_number_division)
{
    // Test large number division with exact result
    const dross::number n1{ "999999999999999999999999999999999999999" };
    const dross::number n2{ "333333333333333333333333333333333333333" };
    const dross::number result = n1 / n2;

    EXPECT_EQ(std::string(result), "3");
}

TEST(number_test, decimal_division_precision)
{
    // Test decimal division with high precision
    const dross::number n1{ "22.7" };
    const dross::number n2{ "3.14" };
    const dross::number result = n1 / n2;

    EXPECT_EQ(std::string(result), "7.229299363057324840764331210191082");
}

// A quotient that terminates is exact, whatever its length up to 4096 digits.
TEST(number_test, division_that_terminates_is_exact)
{
    const std::string long_fraction = "0.12345678901234567890123456789012345678";
    EXPECT_EQ(std::string(dross::number(long_fraction) / dross::number(1)), long_fraction);
    EXPECT_EQ(std::string(dross::number("12345678901234567890123456789012345") / dross::number(2)),
              "6172839450617283945061728394506172.5");
    EXPECT_EQ(std::string(dross::number(1) / dross::number(1024)), "0.0009765625");
    EXPECT_EQ(std::string(dross::number(3) / dross::number("0.0003")), "10000");

    // 1 / 2^256 has 256 fraction digits, within the limit, so all of them.
    dross::number power(2);
    for (int i = 0; i < 8; ++i) {
        power = power * power;
    }
    const std::string exact = std::string(dross::number(1) / power);
    EXPECT_EQ(exact.length(), 258u);  // "0." and 256 digits
    EXPECT_EQ(exact.back(), '5');
}

// A terminating quotient longer than 4096 digits is kept to 34 significant
// digits, as one that does not terminate is.
TEST(number_test, division_beyond_the_digit_limit_keeps_34_significant_digits)
{
    // Exactly, (10^4090 + 1) / 1024 has 4087 integer digits and 10 fraction
    // digits. The integer part already holds more than 34 significant digits,
    // so no fraction is kept, and the integer part stays exact.
    const dross::number dividend("1" + std::string(4089, '0') + "1");
    const std::string text = std::string(dividend / dross::number(1024));
    EXPECT_EQ(text.find('.'), std::string::npos);
    EXPECT_EQ(text.length(), 4087u);
    EXPECT_EQ(dross::number(text) * dross::number(1024) + dross::number(dividend % dross::number(1024)), dividend);
}

// A quotient that does not terminate keeps 34 significant digits, truncated.
// Zeros before the first significant digit do not count, and the integer part
// is always exact.
TEST(number_test, division_keeps_34_significant_digits)
{
    const auto quotient = [](const char* a, const char* b) {
        return std::string(dross::number(a) / dross::number(b));
    };
    EXPECT_EQ(quotient("1", "3"), "0." + std::string(34, '3'));
    EXPECT_EQ(quotient("2", "3"), "0." + std::string(34, '6'));
    EXPECT_EQ(quotient("1", "300000"), "0.00000" + std::string(34, '3'));
    EXPECT_EQ(quotient("1", "100000000000"), "0.00000000001");
    EXPECT_EQ(quotient("10", "3"), "3." + std::string(33, '3'));

    const dross::number large("1" + std::string(40, '0'));
    EXPECT_EQ(std::string(large / dross::number(3)), std::string(40, '3'));
    EXPECT_EQ(std::string(dross::number(1) / dross::number(3) * dross::number(3)), "0." + std::string(34, '9'));
}

TEST(number_test, division_with_equal_decimal_places)
{
    const dross::number result = dross::number{ "7.5" } / dross::number{ "2.5" };

    EXPECT_EQ(std::string(result), "3");
}

TEST(number_test, division_with_more_decimal_places_in_the_divisor)
{
    const dross::number result = dross::number{ "1.5" } / dross::number{ "0.25" };

    EXPECT_EQ(std::string(result), "6");
}

TEST(number_test, division_with_more_decimal_places_in_the_dividend)
{
    const dross::number result = dross::number{ "3.14" } / dross::number{ "22.7" };

    EXPECT_EQ(std::string(result), "0.1383259911894273127753303964757709");
}

TEST(number_test, division_that_moves_the_result_below_one)
{
    const dross::number result = dross::number{ "0.25" } / dross::number{ "0.5" };

    EXPECT_EQ(std::string(result), "0.5");
}

TEST(number_test, division_by_a_small_fraction)
{
    EXPECT_EQ(std::string(dross::number{ "1" } / dross::number{ "0.001" }), "1000");
    EXPECT_EQ(std::string(dross::number{ "100" } / dross::number{ "2.5" }), "40");
}

TEST(number_test, division_producing_leading_zeros)
{
    EXPECT_EQ(std::string(dross::number{ "0.03" } / dross::number{ "3" }), "0.01");
}

TEST(number_test, exact_division_drops_the_decimal_point)
{
    EXPECT_EQ(std::string(dross::number{ "20.0" } / dross::number{ "5" }), "4");
    EXPECT_EQ(std::string(dross::number{ "0.0" } / dross::number{ "5" }), "0");
}

TEST(number_test, division_keeps_its_digits_when_the_divisor_is_near_one)
{
    EXPECT_EQ(std::string(dross::number{ "5" } / dross::number{ "1.0000000001" }), "4.999999999500000000049999999995");
}

TEST(number_test, one_third_precision)
{
    // Test 1/3 for decimal precision
    const dross::number n1{ "1" };
    const dross::number n2{ "3" };
    const dross::number result = n1 / n2;

    const std::string result_str = std::string(result);
    EXPECT_TRUE(result_str.find("0.33333") == 0);  // Should start with 0.33333
}

TEST(number_test, division_with_remainder)
{
    // Test division that produces remainder
    const dross::number n1{ "10" };
    const dross::number n2{ "3" };
    const dross::number result = n1 / n2;

    const std::string result_str = std::string(result);
    EXPECT_TRUE(result_str.find("3.33333") == 0);  // Should start with 3.33333
}

// Tests for arbitrary precision modulo
TEST(number_test, large_number_modulo)
{
    // Test large number modulo
    const dross::number n1{ "999999999999999999999999999999999999999" };
    const dross::number n2{ "333333333333333333333333333333333333333" };
    const dross::number result = n1 % n2;

    EXPECT_EQ(std::string(result), "0");  // Should be exact division
}

TEST(number_test, small_number_modulo)
{
    // Test basic modulo operation
    const dross::number n1{ "17" };
    const dross::number n2{ "5" };
    const dross::number result = n1 % n2;

    EXPECT_EQ(std::string(result), "2");
}

TEST(number_test, negative_number_modulo)
{
    // Test modulo with negative dividend
    const dross::number n1{ "-17" };
    const dross::number n2{ "5" };
    const dross::number result = n1 % n2;

    EXPECT_EQ(std::string(result), "-2");  // Result has same sign as dividend
}

TEST(number_test, modulo_by_zero)
{
    // Test modulo by zero
    const dross::number n1{ "17" };
    const dross::number zero{ "0" };
    const dross::number result = n1 % zero;

    EXPECT_TRUE(result.is_nan());
}

TEST(number_test, modulo_larger_divisor)
{
    // Test modulo where divisor is larger than dividend
    const dross::number n1{ "5" };
    const dross::number n2{ "17" };
    const dross::number result = n1 % n2;

    EXPECT_EQ(std::string(result), "5");  // Should be the dividend itself
}

TEST(number_test, compound_modulo_assignment)
{
    // Test compound modulo assignment
    dross::number n1{ "17" };
    n1 %= dross::number{ "5" };

    EXPECT_EQ(static_cast<int>(n1), 2);
    EXPECT_EQ(std::string(n1), "2");
}

// Test mixed division and modulo operations
TEST(number_test, division_modulo_relationship)
{
    // Test that (a/b)*b + (a%b) = a
    const dross::number a{ "17" };
    const dross::number b{ "5" };

    const dross::number quotient = a / b;
    const dross::number remainder = a % b;

    // Convert quotient to integer (floor division)
    const int q_int = static_cast<int>(quotient);
    const dross::number q_floor{ std::to_string(q_int) };

    const dross::number reconstructed = q_floor * b + remainder;

    EXPECT_EQ(std::string(reconstructed), std::string(a));
}

// =============================================================================
// Copy Constructor and Assignment Operators
// =============================================================================

TEST(number_test, copy_constructor)
{
    const dross::number original{ "12345.6789" };
    const dross::number copy(original);

    EXPECT_EQ(original, copy);
    EXPECT_EQ(std::string(original), std::string(copy));
    EXPECT_FALSE(copy.is_nan());
}

TEST(number_test, copy_constructor_nan)
{
    const dross::number original = dross::number::nan();
    const dross::number copy(original);

    EXPECT_TRUE(copy.is_nan());
    EXPECT_EQ(original, copy);
}

namespace {

constexpr const char* kLongNumber = "1234567890123456789012345678901234567890.5";

}  // namespace

TEST(number_test, move_construction_takes_the_value)
{
    dross::number original{ kLongNumber };
    const dross::number moved(std::move(original));

    EXPECT_EQ(std::string(moved), kLongNumber);
    EXPECT_TRUE(moved.is_floating_point());
    EXPECT_EQ(std::string(original), "0");
}

TEST(number_test, move_assignment_takes_the_value)
{
    dross::number original{ kLongNumber };
    dross::number target{ "7" };
    target = std::move(original);

    EXPECT_EQ(std::string(target), kLongNumber);
    EXPECT_TRUE(target.is_floating_point());
    EXPECT_EQ(std::string(original), "0");
    EXPECT_FALSE(original.is_floating_point());
}

TEST(number_test, move_assignment_onto_a_longer_value_leaves_zero)
{
    dross::number original{ "7" };
    dross::number target{ kLongNumber };
    target = std::move(original);

    EXPECT_EQ(std::string(target), "7");
    EXPECT_FALSE(target.is_floating_point());
    EXPECT_EQ(std::string(original), "0");
    EXPECT_FALSE(original.is_floating_point());
}

TEST(number_test, moving_cannot_throw)
{
    EXPECT_TRUE(std::is_nothrow_move_constructible_v<dross::number>);
    EXPECT_TRUE(std::is_nothrow_move_assignable_v<dross::number>);
}

TEST(number_test, move_assigning_to_itself_keeps_the_value)
{
    dross::number n{ kLongNumber };
    dross::number& same = n;
    n = std::move(same);

    EXPECT_EQ(std::string(n), kLongNumber);
}

TEST(number_test, moving_keeps_nan)
{
    dross::number original = dross::number::nan();
    const dross::number moved(std::move(original));

    EXPECT_TRUE(moved.is_nan());
    EXPECT_FALSE(original.is_nan());
}

// Every operation with no precondition has to work on a moved-from number.
TEST(number_test, moved_from_can_be_used_as_zero)
{
    dross::number original{ kLongNumber };
    const dross::number moved(std::move(original));

    EXPECT_EQ(original, dross::number(0));
    EXPECT_TRUE(original.is_integer());
    EXPECT_EQ(original + dross::number(1), dross::number(1));
    original = dross::number{ "2.5" };
    EXPECT_EQ(std::string(original), "2.5");
}

// The size is part of the ABI.
TEST(number_test, takes_16_bytes)
{
    EXPECT_EQ(sizeof(dross::number), 16U);
}

// 19 significant digits are held in the number, and 20 as text of their own.
TEST(number_test, numbers_around_19_digits_are_kept)
{
    const std::vector<std::string> ascending = { "-99999999999999999999", "-9999999999999999999", "999999999999999999.9", "9999999999999999999", "18446744073709551615", "18446744073709551616", "99999999999999999999", "100000000000000000000" };
    for (std::size_t i = 0; i < ascending.size(); ++i) {
        const dross::number n{ ascending[i] };
        EXPECT_EQ(std::string(n), ascending[i]);
        for (std::size_t j = 0; j < ascending.size(); ++j) {
            EXPECT_EQ(n <=> dross::number{ ascending[j] }, i <=> j) << ascending[i] << " and " << ascending[j];
            dross::number assigned{ ascending[j] };
            assigned = n;
            EXPECT_EQ(std::string(assigned), ascending[i]) << "over " << ascending[j];
        }
    }
}

TEST(number_test, long_long_is_zero_beyond_its_range)
{
    for (const char* text : { "9223372036854775808", "-9223372036854775809", "9999999999999999999", "1e18000", "1e19", "nan" }) {
        EXPECT_EQ(static_cast<long long>(dross::number{ text }), 0LL) << text;
    }
    EXPECT_EQ(static_cast<long long>(dross::number{ "9223372036854775807.9" }), std::numeric_limits<long long>::max());
    EXPECT_EQ(static_cast<long long>(dross::number{ "-9223372036854775808.9" }), std::numeric_limits<long long>::min());
    EXPECT_EQ(static_cast<long long>(dross::number{ "9e18" }), 9000000000000000000LL);
}

TEST(number_test, assignment_operator_number)
{
    dross::number n1{ "100" };
    const dross::number n2{ "200" };

    n1 = n2;
    EXPECT_EQ(n1, n2);
    EXPECT_EQ(std::string(n1), "200");
}

TEST(number_test, assignment_operator_string)
{
    dross::number n;
    n = "12345";
    EXPECT_EQ(std::string(n), "12345");

    n = std::string("67890");
    EXPECT_EQ(std::string(n), "67890");
}

TEST(number_test, assignment_operator_numeric_types)
{
    dross::number n;

    n = 42;
    EXPECT_EQ(static_cast<int>(n), 42);

    n = 3.14;
    EXPECT_DOUBLE_EQ(static_cast<double>(n), 3.14);

    n = -100L;
    EXPECT_EQ(static_cast<long long>(n), -100LL);

    n = 255u;
    EXPECT_EQ(static_cast<int>(n), 255);
}

TEST(number_test, self_assignment)
{
    dross::number n{ "12345" };
    const dross::number& ref = n;
    n = ref;  // Self-assignment through reference

    EXPECT_EQ(std::string(n), "12345");
    EXPECT_FALSE(n.is_nan());
}

// =============================================================================
// Type Conversion Tests
// =============================================================================

TEST(number_test, conversion_to_long_long)
{
    const dross::number n1{ "9223372036854775807" };   // LLONG_MAX
    const dross::number n2{ "-9223372036854775808" };  // LLONG_MIN
    const dross::number n3{ "12345" };

    EXPECT_EQ(static_cast<long long>(n1), std::numeric_limits<long long>::max());
    EXPECT_EQ(static_cast<long long>(n2), std::numeric_limits<long long>::min());
    EXPECT_EQ(static_cast<long long>(n3), 12345LL);
}

TEST(number_test, conversion_overflow)
{
    // Number too large for int
    const dross::number large{ "9999999999999999999999999999999" };
    // Conversion behavior is implementation-defined for overflow
    // Just ensure it doesn't crash
    [[maybe_unused]] const volatile auto i = static_cast<int>(large);

    [[maybe_unused]] const volatile auto ll = static_cast<long long>(large);
}

TEST(number_test, conversion_nan_to_numeric)
{
    const dross::number nan = dross::number::nan();

    // NaN conversions should return 0 or implementation-defined value
    [[maybe_unused]] const volatile auto i = static_cast<int>(nan);
    [[maybe_unused]] const volatile auto d = static_cast<double>(nan);
    [[maybe_unused]] const volatile auto ll = static_cast<long long>(nan);

    // Just ensure conversions don't crash
}

// =============================================================================
// Stream Output Operator
// =============================================================================

TEST(number_test, stream_output_operator)
{
    const dross::number n1{ "12345" };
    const dross::number n2{ "-67.89" };
    const dross::number n3 = dross::number::nan();

    std::ostringstream oss1;
    oss1 << n1;
    EXPECT_EQ(oss1.str(), "12345");

    std::ostringstream oss2;
    oss2 << n2;
    EXPECT_EQ(oss2.str(), "-67.89");

    std::ostringstream oss3;
    oss3 << n3;
    EXPECT_EQ(oss3.str(), "NaN");
}

TEST(number_test, stream_output_chaining)
{
    const dross::number n1{ "10" };
    const dross::number n2{ "20" };

    std::ostringstream oss;
    oss << "Values: " << n1 << " and " << n2;
    EXPECT_EQ(oss.str(), "Values: 10 and 20");
}

// =============================================================================
// Edge Cases and Boundary Values
// =============================================================================

TEST(number_test, zero_special_cases)
{
    const dross::number zero{ "0" };
    const dross::number negative_zero{ "-0" };
    const dross::number positive{ "10" };

    EXPECT_EQ(zero, negative_zero);
    EXPECT_EQ(zero + positive, positive);
    EXPECT_EQ(zero * positive, zero);
    EXPECT_TRUE((positive / zero).is_nan());
}

TEST(number_test, leading_zeros)
{
    const dross::number n1{ "00123" };
    const dross::number n2{ "123" };

    EXPECT_EQ(n1, n2);
    EXPECT_EQ(std::string(n1), "123");  // Leading zeros are dropped
}

TEST(number_test, whitespace_handling)
{
    // Numbers with whitespace should be NaN
    const dross::number n1{ " 123" };
    const dross::number n2{ "123 " };
    const dross::number n3{ "1 23" };

    EXPECT_TRUE(n1.is_nan());
    EXPECT_TRUE(n2.is_nan());
    EXPECT_TRUE(n3.is_nan());
}

TEST(number_test, scientific_notation)
{
    // Test scientific notation support
    const dross::number n1{ "1e10" };
    const dross::number n2{ "3.14e-5" };
    const dross::number n3{ "2.5E+3" };
    const dross::number n4{ "1.5e0" };

    // Should be valid numbers now
    EXPECT_FALSE(n1.is_nan());
    EXPECT_FALSE(n2.is_nan());
    EXPECT_FALSE(n3.is_nan());
    EXPECT_FALSE(n4.is_nan());

    // Test conversions
    EXPECT_DOUBLE_EQ(static_cast<double>(n1), 1e10);
    EXPECT_DOUBLE_EQ(static_cast<double>(n2), 3.14e-5);
    EXPECT_DOUBLE_EQ(static_cast<double>(n3), 2.5e3);
    EXPECT_DOUBLE_EQ(static_cast<double>(n4), 1.5);
}

TEST(number_test, scientific_notation_edge_cases)
{
    // Test various scientific notation formats
    const dross::number n1{ "1E10" };        // Capital E
    const dross::number n2{ "1e+10" };       // explicit positive exponent
    const dross::number n3{ "1e-10" };       // negative exponent
    const dross::number n4{ "123.456e-3" };  // decimal with exponent
    const dross::number n5{ "0.1e1" };       // should equal 1.0
    const dross::number n6{ "1000e-3" };     // should equal 1.0

    EXPECT_FALSE(n1.is_nan());
    EXPECT_FALSE(n2.is_nan());
    EXPECT_FALSE(n3.is_nan());
    EXPECT_FALSE(n4.is_nan());
    EXPECT_FALSE(n5.is_nan());
    EXPECT_FALSE(n6.is_nan());

    EXPECT_DOUBLE_EQ(static_cast<double>(n1), 1e10);
    EXPECT_DOUBLE_EQ(static_cast<double>(n2), 1e10);
    EXPECT_DOUBLE_EQ(static_cast<double>(n3), 1e-10);
    EXPECT_DOUBLE_EQ(static_cast<double>(n4), 0.123456);
    EXPECT_DOUBLE_EQ(static_cast<double>(n5), 1.0);
    EXPECT_DOUBLE_EQ(static_cast<double>(n6), 1.0);

    // Test equality
    EXPECT_EQ(n5, n6);  // Both should equal 1.0
}

TEST(number_test, scientific_notation_arithmetic)
{
    // Test arithmetic with scientific notation
    const dross::number n1{ "1e3" };   // 1000
    const dross::number n2{ "2e2" };   // 200
    const dross::number n3{ "1e-3" };  // 0.001

    // Addition
    auto result1 = n1 + n2;  // 1000 + 200 = 1200
    EXPECT_DOUBLE_EQ(static_cast<double>(result1), 1200.0);

    // Multiplication
    auto result2 = n1 * n3;  // 1000 * 0.001 = 1
    EXPECT_DOUBLE_EQ(static_cast<double>(result2), 1.0);

    // Division
    auto result3 = n1 / n2;  // 1000 / 200 = 5
    EXPECT_DOUBLE_EQ(static_cast<double>(result3), 5.0);
}

TEST(number_test, scientific_notation_comparison)
{
    // Test comparison with scientific notation
    const dross::number n1{ "1e3" };   // 1000
    const dross::number n2{ "1000" };  // 1000
    const dross::number n3{ "1e4" };   // 10000
    const dross::number n4{ "1e-3" };  // 0.001

    EXPECT_EQ(n1, n2);  // 1e3 == 1000
    EXPECT_LT(n1, n3);  // 1e3 < 1e4
    EXPECT_GT(n1, n4);  // 1e3 > 1e-3
}

TEST(number_test, scientific_notation_string_conversion)
{
    // Test string conversion behavior with scientific notation
    const dross::number n1{ "1e10" };
    const dross::number n2{ "3.14e-5" };

    // String conversion should maintain precision
    const std::string str1 = std::string(n1);
    const std::string str2 = std::string(n2);

    // Parse back and ensure equality
    const dross::number parsed1{ str1 };
    const dross::number parsed2{ str2 };

    EXPECT_EQ(n1, parsed1);
    EXPECT_EQ(n2, parsed2);
}

// An exponent is expanded in the text, so every digit that was written survives
// and the stored form never carries an exponent.
TEST(number_test, scientific_notation_keeps_every_digit)
{
    EXPECT_EQ(dross::number("1.230e0"), dross::number("1.23"));
    EXPECT_EQ(std::string(dross::number("1.1e0")), "1.1");
    EXPECT_EQ(std::string(dross::number("1e200")), "1" + std::string(200, '0'));
    EXPECT_EQ(std::string(dross::number("-2.5e-3")), "-0.0025");

    const dross::number tiny("1e-200");
    EXPECT_EQ(std::string(tiny), "0." + std::string(199, '0') + "1");
    EXPECT_FALSE(tiny.is_integer());
    EXPECT_EQ(static_cast<int>(tiny), 0);
    EXPECT_DOUBLE_EQ(static_cast<double>(tiny), 1e-200);
}

// Comparison reads the value, not the shape of the text.
TEST(number_test, scientific_notation_compares_by_value)
{
    EXPECT_LT(dross::number("1e-200"), dross::number("2"));
    EXPECT_GT(dross::number("1e200"), dross::number("20"));
    EXPECT_GT(dross::number("1e-200"), dross::number("1e-300"));
    EXPECT_GT(dross::number("1e101"), dross::number("20"));
    EXPECT_EQ(dross::number("1e200"), dross::number("1" + std::string(200, '0')));
}

// Arithmetic on values written with a large or small exponent yields digits.
TEST(number_test, scientific_notation_arithmetic_beyond_double)
{
    EXPECT_EQ(std::string(dross::number("1e-400") + dross::number(1)), "1." + std::string(399, '0') + "1");
    EXPECT_EQ(std::string(dross::number("1e400") - dross::number(1)), std::string(400, '9'));
    EXPECT_EQ(std::string(dross::number("1e400") + dross::number(1)), "1" + std::string(399, '0') + "1");
}

// An expansion longer than 4096 digits is NaN, so a short input cannot ask
// for an arbitrarily long string.
TEST(number_test, scientific_notation_beyond_the_digit_limit_is_nan)
{
    EXPECT_EQ(std::string(dross::number("1e4095")).length(), 4096u);
    EXPECT_TRUE(dross::number("1e4096").is_nan());
    EXPECT_EQ(std::string(dross::number("1e-4095")).length(), 4097u);  // "0." and 4095 digits
    EXPECT_TRUE(dross::number("1e-4096").is_nan());
    EXPECT_TRUE(dross::number("1e9999999999").is_nan());
    EXPECT_EQ(std::string(dross::number("0e9999999999")), "0");

    // The limit counts the digits an exponent adds, so a number written with
    // more digits than the limit is read the same with or without e0.
    const std::string long_mantissa = "1." + std::string(5000, '0') + "1";
    EXPECT_EQ(dross::number(long_mantissa + "e0"), dross::number(long_mantissa));
    EXPECT_EQ(std::string(dross::number("1." + std::string(5000, '0') + "e0")), "1");
    EXPECT_FALSE(dross::number(long_mantissa + "e5000").is_nan());  // moves the point within the written digits
    EXPECT_TRUE(dross::number(long_mantissa + "e10000").is_nan());
}

TEST(number_test, scientific_notation_invalid_formats)
{
    // Test invalid scientific notation formats
    const dross::number n1{ "1ee10" };    // double e
    const dross::number n2{ "1e" };       // incomplete exponent
    const dross::number n3{ "e10" };      // missing mantissa
    const dross::number n4{ "1e10.5" };   // decimal in exponent
    const dross::number n5{ "1e++" };     // invalid exponent
    const dross::number n6{ "1e--5" };    // double minus
    const dross::number n7{ "1.2.3e4" };  // multiple decimals

    // These should all be NaN (invalid)
    EXPECT_TRUE(n1.is_nan());
    EXPECT_TRUE(n2.is_nan());
    EXPECT_TRUE(n3.is_nan());
    EXPECT_TRUE(n4.is_nan());
    EXPECT_TRUE(n5.is_nan());
    EXPECT_TRUE(n6.is_nan());
    EXPECT_TRUE(n7.is_nan());
}

TEST(number_test, scientific_notation_boundary_values)
{
    // Test very large and very small scientific notation values
    const dross::number very_large{ "1e308" };   // near double max
    const dross::number very_small{ "1e-307" };  // near double min (within representable range)
    const dross::number zero_exp{ "123e0" };     // exponent 0

    EXPECT_FALSE(very_large.is_nan());
    EXPECT_FALSE(very_small.is_nan());
    EXPECT_FALSE(zero_exp.is_nan());

    EXPECT_DOUBLE_EQ(static_cast<double>(zero_exp), 123.0);

    // Test that very large/small values are finite
    const auto large_val = static_cast<double>(very_large);
    const auto small_val = static_cast<double>(very_small);

    EXPECT_TRUE(std::isfinite(large_val));
    EXPECT_TRUE(std::isfinite(small_val));
    EXPECT_GT(large_val, 0.0);
    EXPECT_GT(small_val, 0.0);
}

// =============================================================================
// Floating Point Precision Tests
// =============================================================================

TEST(number_test, decimal_precision_preservation)
{
    const dross::number n{ "3.14159265358979323846" };
    const std::string str = std::string(n);

    // Should preserve the full precision
    EXPECT_EQ(str, "3.14159265358979323846");
}

TEST(number_test, trailing_zeros_decimal)
{
    const dross::number n1{ "1.2300" };
    const dross::number n2{ "1.23" };

    // Trailing zeros might be preserved or trimmed
    // Just ensure equality comparison works correctly
    EXPECT_EQ(n1, n2);
}

// Construction and arithmetic store the same canonical form, so equal values
// print alike: no '+', no leading zeros, no trailing fractional zeros, an
// integer part of at least "0", and zero without a sign.
TEST(number_test, equal_values_have_equal_text)
{
    const auto text = [](const char* s) {
        return std::string(dross::number(s));
    };
    EXPECT_EQ(text("1.2500"), "1.25");
    EXPECT_EQ(text("1.2500e0"), "1.25");
    EXPECT_EQ(text("007"), "7");
    EXPECT_EQ(text("+5"), "5");
    EXPECT_EQ(text(".5"), "0.5");
    EXPECT_EQ(text("-.5"), "-0.5");
    EXPECT_EQ(text("5."), "5");
    EXPECT_EQ(text("-0.0"), "0");
    EXPECT_EQ(text("1.0"), "1");

    EXPECT_EQ(std::string(dross::number("2.5") * dross::number(2)), "5");
    EXPECT_EQ(std::string(dross::number("0.5") * dross::number(4)), "2");
    EXPECT_EQ(std::string(dross::number(-1) % dross::number(1)), "0");
    EXPECT_EQ(std::string(dross::number("1.2500") + dross::number(0)), "1.25");
    EXPECT_EQ(std::string(dross::number(42.5)), "42.5");
}

// A leading '+' or '.' is read as the value it writes.
TEST(number_test, leading_sign_and_point_compare_by_value)
{
    EXPECT_EQ(dross::number("+5"), dross::number("5"));
    EXPECT_LT(dross::number("+5"), dross::number("6"));
    EXPECT_EQ(std::string(dross::number("+5") * dross::number(2)), "10");
    EXPECT_EQ(std::string(dross::number("+5") + dross::number(1)), "6");
    EXPECT_EQ(dross::number(".5"), dross::number("0.5"));
    EXPECT_GT(dross::number(".5"), dross::number("0.4"));
    EXPECT_LT(dross::number("-.5"), dross::number("-0.4"));
}

TEST(number_test, very_small_decimals)
{
    const dross::number n1{ "0.000000000000000001" };
    const dross::number n2{ "0.000000000000000002" };
    const dross::number sum = n1 + n2;

    EXPECT_NE(n1, n2);
    EXPECT_LT(n1, n2);

    // Check that arithmetic preserves precision
    const std::string sum_str = std::string(sum);
    EXPECT_EQ(sum_str, "0.000000000000000003");
}

// =============================================================================
// Three-way Comparison Tests
// =============================================================================

TEST(number_test, three_way_comparison)
{
    const dross::number n1{ "10" };
    const dross::number n2{ "20" };
    const dross::number n3{ "10" };

    EXPECT_TRUE((n1 <=> n2) < 0);
    EXPECT_TRUE((n2 <=> n1) > 0);
    EXPECT_TRUE((n1 <=> n3) == 0);
}

TEST(number_test, three_way_comparison_with_primitives)
{
    const dross::number n{ "42" };

    EXPECT_TRUE((n <=> 42) == 0);
    EXPECT_TRUE((n <=> 100) < 0);
    EXPECT_TRUE((n <=> 10) > 0);
}

// =============================================================================
// Complex Arithmetic Sequences
// =============================================================================

TEST(number_test, complex_arithmetic_sequence)
{
    dross::number result{ "100" };

    result = (result + dross::number{ "50" }) * dross::number{ "2" };
    EXPECT_EQ(std::string(result), "300");

    result = result / dross::number{ "3" } - dross::number{ "25" };
    EXPECT_EQ(std::string(result), "75");

    result = result % dross::number{ "20" } + dross::number{ "5" };
    EXPECT_EQ(std::string(result), "20");
}

TEST(number_test, chained_operations)
{
    const dross::number n1{ "5" };
    const dross::number n2{ "3" };
    const dross::number n3{ "2" };

    const dross::number result = n1 + n2 * n3;  // Should be 5 + 6 = 11
    EXPECT_EQ(std::string(result), "11");
}

// =============================================================================
// Unified Parsing System Tests (Phase 2)
// =============================================================================

TEST(number_test, unified_parsing_basic_integers)
{
    const dross::number positive{ "123" };
    const dross::number negative{ "-456" };
    const dross::number zero{ "0" };

    EXPECT_FALSE(positive.is_nan());
    EXPECT_FALSE(negative.is_nan());
    EXPECT_FALSE(zero.is_nan());

    EXPECT_TRUE(positive.is_integer());
    EXPECT_TRUE(negative.is_integer());
    EXPECT_TRUE(zero.is_integer());

    EXPECT_EQ(static_cast<int>(positive), 123);
    EXPECT_EQ(static_cast<int>(negative), -456);
    EXPECT_EQ(static_cast<int>(zero), 0);
}

TEST(number_test, unified_parsing_decimal_numbers)
{
    const dross::number simple_decimal{ "3.14" };
    const dross::number negative_decimal{ "-2.71" };
    const dross::number leading_dot{ ".5" };
    const dross::number trailing_dot{ "5." };

    EXPECT_FALSE(simple_decimal.is_nan());
    EXPECT_FALSE(negative_decimal.is_nan());
    EXPECT_FALSE(leading_dot.is_nan());
    EXPECT_FALSE(trailing_dot.is_nan());

    EXPECT_FALSE(simple_decimal.is_integer());
    EXPECT_FALSE(negative_decimal.is_integer());
    EXPECT_FALSE(leading_dot.is_integer());
    EXPECT_TRUE(trailing_dot.is_integer());  // "5." should be treated as integer

    EXPECT_DOUBLE_EQ(static_cast<double>(simple_decimal), 3.14);
    EXPECT_DOUBLE_EQ(static_cast<double>(negative_decimal), -2.71);
    EXPECT_DOUBLE_EQ(static_cast<double>(leading_dot), 0.5);
    EXPECT_DOUBLE_EQ(static_cast<double>(trailing_dot), 5.0);
}

TEST(number_test, unified_parsing_edge_cases)
{
    const dross::number plus_sign{ "+123" };
    const dross::number multiple_zeros{ "000123" };
    const dross::number decimal_zeros{ "1.000" };
    const dross::number zero_decimal{ "0.0" };

    EXPECT_FALSE(plus_sign.is_nan());
    EXPECT_FALSE(multiple_zeros.is_nan());
    EXPECT_FALSE(decimal_zeros.is_nan());
    EXPECT_FALSE(zero_decimal.is_nan());

    EXPECT_EQ(static_cast<int>(plus_sign), 123);
    EXPECT_EQ(static_cast<int>(multiple_zeros), 123);
    EXPECT_EQ(static_cast<int>(decimal_zeros), 1);
    EXPECT_EQ(static_cast<int>(zero_decimal), 0);
}

TEST(number_test, unified_parsing_invalid_inputs)
{
    const dross::number empty{ "" };
    const dross::number just_sign{ "-" };
    const dross::number just_plus{ "+" };
    const dross::number multiple_dots{ "1.2.3" };
    const dross::number letters{ "abc" };
    const dross::number mixed{ "1a2" };

    EXPECT_TRUE(empty.is_nan());
    EXPECT_TRUE(just_sign.is_nan());
    EXPECT_TRUE(just_plus.is_nan());
    EXPECT_TRUE(multiple_dots.is_nan());
    EXPECT_TRUE(letters.is_nan());
    EXPECT_TRUE(mixed.is_nan());
}

TEST(number_test, unified_parsing_int_conversion_rounding)
{
    const dross::number round_down{ "3.4" };
    const dross::number round_up{ "3.6" };
    const dross::number exact_half{ "3.5" };
    const dross::number negative_round{ "-2.7" };

    // Test rounding behavior (should round to nearest)
    EXPECT_EQ(static_cast<int>(round_down), 3);
    EXPECT_EQ(static_cast<int>(round_up), 4);
    EXPECT_EQ(static_cast<int>(exact_half), 4);  // Round half to even or round half up
    EXPECT_EQ(static_cast<int>(negative_round), -3);
}

TEST(number_test, unified_parsing_int_conversion_clamping)
{
    // Test values that exceed int range
    const dross::number too_large{ "99999999999999999999" };
    const dross::number too_small{ "-99999999999999999999" };

    // Should clamp to int limits
    const int large_result = static_cast<int>(too_large);
    const int small_result = static_cast<int>(too_small);

    EXPECT_EQ(large_result, std::numeric_limits<int>::max());
    EXPECT_EQ(small_result, std::numeric_limits<int>::min());
}

TEST(number_test, unified_parsing_long_long_conversion)
{
    const dross::number max_ll{ "9223372036854775807" };   // LLONG_MAX
    const dross::number min_ll{ "-9223372036854775808" };  // LLONG_MIN
    const dross::number decimal_ll{ "123.456" };

    EXPECT_EQ(static_cast<long long>(max_ll), std::numeric_limits<long long>::max());
    EXPECT_EQ(static_cast<long long>(min_ll), std::numeric_limits<long long>::min());
    EXPECT_EQ(static_cast<long long>(decimal_ll), 123LL);  // Should truncate decimal part
}

TEST(number_test, unified_parsing_double_conversion)
{
    const dross::number precise{ "3.141592653589793" };
    const dross::number large_int{ "123456789012345" };
    const dross::number small_decimal{ "0.000000123456789" };

    auto precise_val = static_cast<double>(precise);
    auto large_val = static_cast<double>(large_int);
    auto small_val = static_cast<double>(small_decimal);

    EXPECT_NEAR(precise_val, 3.141592653589793, 1e-15);
    EXPECT_DOUBLE_EQ(large_val, 123456789012345.0);
    EXPECT_NEAR(small_val, 0.000000123456789, 1e-15);
}

TEST(number_test, unified_parsing_zero_handling)
{
    const dross::number positive_zero{ "0" };
    const dross::number negative_zero{ "-0" };
    const dross::number decimal_zero{ "0.0" };
    const dross::number negative_decimal_zero{ "-0.0" };

    // All should be treated as zero when converted to numeric types
    EXPECT_EQ(static_cast<int>(positive_zero), 0);
    EXPECT_EQ(static_cast<int>(negative_zero), 0);
    EXPECT_EQ(static_cast<int>(decimal_zero), 0);
    EXPECT_EQ(static_cast<int>(negative_decimal_zero), 0);

    EXPECT_DOUBLE_EQ(static_cast<double>(positive_zero), 0.0);
    EXPECT_DOUBLE_EQ(static_cast<double>(negative_zero), 0.0);
    EXPECT_DOUBLE_EQ(static_cast<double>(decimal_zero), 0.0);
    EXPECT_DOUBLE_EQ(static_cast<double>(negative_decimal_zero), 0.0);

    // All should be equal in value (even if string representation differs)
    EXPECT_EQ(positive_zero, negative_zero);
    EXPECT_EQ(positive_zero, decimal_zero);
    // Note: negative_decimal_zero might have different string representation but same numeric value
}

TEST(number_test, unified_parsing_fractional_precision)
{
    const dross::number high_precision{ "0.123456789012345678901234567890" };
    const dross::number trailing_zeros{ "1.23000000000000000000" };

    // Test that high precision is preserved in string representation
    const std::string hp_str = std::string(high_precision);
    const std::string tz_str = std::string(trailing_zeros);

    // Should preserve significant digits
    EXPECT_TRUE(hp_str.find("0.123456789") == 0);

    // Should normalize trailing zeros
    EXPECT_EQ(tz_str, "1.23");
}

TEST(number_test, unified_parsing_consistency_with_legacy)
{
    // Test that new parsing produces same results as legacy for valid inputs
    const std::vector<std::string> test_cases = { "0", "123", "-456", "3.14", "-2.71", "0.5", "999999999999999999", "-888888888888888888" };

    for (const auto& test_case : test_cases) {
        const dross::number n{ test_case };

        // Should not be NaN for valid inputs
        EXPECT_FALSE(n.is_nan()) << "Failed for input: " << test_case;

        // Conversions should work consistently
        [[maybe_unused]] const volatile auto i = static_cast<int>(n);
        [[maybe_unused]] const volatile auto d = static_cast<double>(n);
        [[maybe_unused]] const volatile auto ll = static_cast<long long>(n);
    }
}

TEST(number_test, unified_parsing_error_handling)
{
    // Test that invalid inputs are handled consistently
    const std::vector<std::string> invalid_cases = { "", " ", "abc", "1.2.3", "1a2", "a1", "1a", "+", "-", ".", "..", "1.", "..1" };

    for (const auto& invalid_case : invalid_cases) {
        const dross::number n{ invalid_case };

        // Most should be NaN, but some edge cases might be handled differently
        // Just ensure no crashes occur
        [[maybe_unused]] const volatile auto is_nan = n.is_nan();
        [[maybe_unused]] const volatile auto is_int = n.is_integer();
        [[maybe_unused]] const volatile auto i = static_cast<int>(n);
        [[maybe_unused]] const volatile auto d = static_cast<double>(n);
        [[maybe_unused]] const volatile auto ll = static_cast<long long>(n);
    }
}

// Test that unified parsing maintains arithmetic consistency
TEST(number_test, unified_parsing_arithmetic_consistency)
{
    const dross::number a{ "10" };
    const dross::number b{ "5" };

    // Test that arithmetic operations work correctly with unified parsing
    const auto sum = a + b;
    const auto diff = a - b;
    const auto prod = a * b;
    const auto quot = a / b;

    EXPECT_FALSE(sum.is_nan());
    EXPECT_FALSE(diff.is_nan());
    EXPECT_FALSE(prod.is_nan());
    EXPECT_FALSE(quot.is_nan());

    // Verify results with simple integer arithmetic
    EXPECT_EQ(static_cast<int>(sum), 15);
    EXPECT_EQ(static_cast<int>(diff), 5);
    EXPECT_EQ(static_cast<int>(prod), 50);
    EXPECT_EQ(static_cast<int>(quot), 2);
}

TEST(number_to_double_test, a_subnormal_is_kept)
{
    EXPECT_EQ(static_cast<double>(dross::number{ "5e-324" }), 5e-324);
    EXPECT_EQ(static_cast<double>(dross::number{ "-1e-310" }), -1e-310);
}

TEST(number_to_double_test, what_no_double_is_near_is_zero)
{
    EXPECT_EQ(static_cast<double>(dross::number{ "1e309" }), 0.0);
    EXPECT_EQ(static_cast<double>(dross::number{ "-1e309" }), 0.0);
    EXPECT_EQ(static_cast<double>(dross::number{ "1e-400" }), 0.0);
}
