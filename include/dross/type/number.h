#pragma once

#include <array>
#include <charconv>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>

namespace dross {

/**
 * @brief Concept that defines arithmetic types suitable for number construction.
 *
 * Accepts every arithmetic type. A character is read as its code and bool as
 * 0 or 1: number('a') is 97 and number(true) is 1.
 */
template <typename T>
concept number_type = std::is_arithmetic_v<T>;

/**
 * @brief Arbitrary precision decimal number.
 *
 * The number class provides arbitrary precision arithmetic operations on
 * decimal digits. This allows handling numbers of any
 * size without overflow concerns, making it suitable for financial calculations,
 * cryptographic operations, and scientific computing where precision is critical.
 *
 * Key features:
 * - Arbitrary precision arithmetic (no overflow); a quotient that does not
 *   terminate within 4096 digits keeps 34 significant digits
 * - Every decimal digit is kept
 * - Support for integers and floating-point numbers
 * - Full set of arithmetic and comparison operators
 * - Conversion to/from standard arithmetic types
 * - NaN (Not a Number) support for error handling
 * - Value semantics (copyable and assignable)
 * - Thread-safe for read operations
 *
 * Performance characteristics:
 * - Construction: O(n) where n is the number of digits
 * - Arithmetic operations: O(max(m,n)) for addition/subtraction, O(m*n) for multiplication
 * - Comparisons: O(min(m,n)) for most cases
 * - Memory usage: 16 bytes up to 19 significant digits, and proportional to
 *   the significant digits beyond. The zeros an exponent stands for take none
 *
 * Error handling:
 * - Invalid operations return NaN instead of throwing exceptions
 * - Division by zero results in NaN
 * - Invalid string representations result in NaN
 * - A last nonzero digit more than 2^31 places from the decimal point results
 *   in NaN
 *
 * Thread safety:
 * - Const operations are thread-safe
 * - Non-const operations require external synchronization
 *
 * @code
 * // Basic usage
 * dross::number a{"123456789012345678901234567890"};
 * dross::number b{42};
 * dross::number result = a * b;  // No overflow!
 *
 * // Arithmetic operations
 * dross::number sum = dross::number{"999999999999999999"} + dross::number{"1"};
 *
 * // Comparisons
 * if (dross::number{"3.14159"} > dross::number{"3.14"}) {
 *     // Handle greater value
 * }
 *
 * // Conversion
 * double d = static_cast<double>(dross::number{"123.456"});
 * std::string s = static_cast<std::string>(dross::number{42});
 * @endcode
 */
class number {
public:
    /**
     * @brief Default constructor creating a number with value 0.
     */
    number();

    /**
     * @brief Copy constructor.
     * @param other The number to copy from
     */
    number(const number& other);

    /**
     * @brief Move constructor.
     * @param other The number to move from
     */
    number(number&& other) noexcept;

    /**
     * @brief Construct from C-style string.
     * @param str Null-terminated string representation of the number
     *
     * Accepts decimal numbers in standard notation (e.g., "123", "-45.67", "1.23e-4").
     * An exponent keeps every digit: "1e3" is 1000. A number that is longer
     * than 4096 digits without its exponent, and longer than it was written,
     * results in NaN, as do invalid strings. A decimal
     * point or an exponent in the text makes a floating-point number.
     */
    explicit number(const char* str);

    /**
     * @brief Construct from std::string.
     * @param str String representation of the number
     *
     * Accepts decimal numbers in standard notation (e.g., "123", "-45.67", "1.23e-4").
     * An exponent keeps every digit: "1e3" is 1000. A number that is longer
     * than 4096 digits without its exponent, and longer than it was written,
     * results in NaN, as do invalid strings. A decimal
     * point or an exponent in the text makes a floating-point number.
     */
    explicit number(const std::string& str);

    /**
     * @brief Construct from any arithmetic type.
     * @param n The arithmetic value to convert
     *
     * Converts standard arithmetic types (int, float, double, etc.) to number.
     * A float or double is written as the shortest text that converts back to
     * the same value, so 0.1 is stored as 0.1 and 1e-7 as 0.0000001. A long
     * double follows the standard library's std::to_chars, which in libc++
     * writes it at double precision. A value whose expansion is longer than
     * 4096 digits, or that is not finite, results in NaN. A character is read
     * as its code and bool as 0 or 1. A float, double or long double makes a
     * floating-point number.
     */
    template <number_type T>
    number(const T n)
        : number(arithmetic_text(n), std::is_floating_point_v<T>)
    {
    }

    /**
     * @brief Destructor.
     */
    ~number();

    /**
     * @brief Check if this number represents NaN (Not a Number).
     * @return true if the number is NaN, false otherwise
     *
     * NaN results from invalid operations like division by zero,
     * invalid string parsing, or arithmetic errors.
     */
    [[nodiscard]] bool is_nan() const;

    /**
     * @brief Check if this number represents an integer value.
     * @return true if the number has no fractional part, false otherwise
     *
     * Returns false for NaN values.
     */
    [[nodiscard]] bool is_integer() const;

    /**
     * @brief Check if this number was made as a floating-point number.
     * @return true if the number is floating point, false otherwise
     *
     * A number is floating point when its text has a decimal point or an
     * exponent, when it is made from a floating-point type, or when it is the
     * result of arithmetic with a floating-point operand or with a fraction,
     * such as 1 / 4. Unlike is_integer(), this does not depend on the value:
     * 1.0 is both. Comparisons ignore it.
     * Returns false for NaN values.
     */
    [[nodiscard]] bool is_floating_point() const;

    /**
     * @brief Test equality with another number.
     * @param other The number to compare with
     * @return true if both numbers represent the same value, false otherwise
     *
     * NaN is one value: every NaN equals every other NaN and no number.
     */
    [[nodiscard]] bool equals(const number& other) const;

    /**
     * @brief Test equality with an arithmetic value.
     * @param n The arithmetic value to compare with
     * @return true if this number equals the arithmetic value, false otherwise
     */
    template <number_type T>
    [[nodiscard]] bool equals(const T n) const
    {
        return equals(number(n));
    }

    /**
     * @brief Three-way comparison with another number.
     * @param other The number to compare with
     * @return std::weak_ordering result (less, equivalent or greater)
     *
     * NaN is one value, ordered below every number, so numbers that hold NaN
     * can be sorted and used as keys. Numbers of the same value are
     * equivalent whether or not they are floating point.
     */
    [[nodiscard]] std::weak_ordering compare(const number& other) const noexcept;

    /**
     * @brief Three-way comparison with an arithmetic value.
     * @param n The arithmetic value to compare with
     * @return std::weak_ordering result (less, equivalent or greater)
     */
    template <number_type T>
    [[nodiscard]] std::weak_ordering compare(const T n) const noexcept
    {
        return compare(number(n));
    }

    /**
     * @brief Equality comparison operator.
     * @param other The number to compare with
     * @return true if both numbers are equal, false otherwise
     */
    bool operator==(const number& other) const;

    /**
     * @brief Inequality comparison operator.
     * @param other The number to compare with
     * @return true if numbers are not equal, false otherwise
     */
    bool operator!=(const number& other) const;

    /**
     * @brief Three-way comparison operator (spaceship operator).
     * @param other The number to compare with
     * @return std::weak_ordering result for use with comparison operators
     */
    std::weak_ordering operator<=>(const number& other) const noexcept;

    /**
     * @brief Equality comparison with arithmetic types.
     * @param n The arithmetic value to compare with
     * @return true if this number equals the arithmetic value
     */
    template <number_type T>
    bool operator==(const T n) const
    {
        return equals(n);
    }

    /**
     * @brief Inequality comparison with arithmetic types.
     * @param n The arithmetic value to compare with
     * @return true if this number does not equal the arithmetic value
     */
    template <number_type T>
    bool operator!=(const T n) const
    {
        return (! equals(n));
    }

    /**
     * @brief Three-way comparison with arithmetic types.
     * @param n The arithmetic value to compare with
     * @return std::weak_ordering result for use with comparison operators
     */
    template <number_type T>
    std::weak_ordering operator<=>(const T n) const noexcept
    {
        return compare(n);
    }

    /**
     * @brief Copy assignment operator.
     * @param other The number to assign from
     * @return Reference to this number
     */
    number& operator=(const number& other);

    /**
     * @brief Move assignment operator.
     * @param other The number to move from
     * @return Reference to this number
     */
    number& operator=(number&& other) noexcept;

    /**
     * @brief Assignment from C-style string.
     * @param str Null-terminated string representation
     * @return Reference to this number
     *
     * The number is floating point if the text has a decimal point or an
     * exponent, and not otherwise.
     */
    number& operator=(const char* str);

    /**
     * @brief Assignment from std::string.
     * @param str String representation of the number
     * @return Reference to this number
     *
     * The number is floating point if the text has a decimal point or an
     * exponent, and not otherwise.
     */
    number& operator=(const std::string& str);

    /**
     * @brief Assignment from arithmetic types.
     * @param n The arithmetic value to assign
     * @return Reference to this number
     */
    template <number_type T>
    number& operator=(const T n)
    {
        operator=(number(n));
        return *this;
    }

    /**
     * @brief Convert to string representation.
     * @return String representation of the number
     *
     * Returns "NaN" for NaN values. The string format preserves
     * the full precision of the number.
     */
    operator std::string() const;

    /**
     * @brief Convert to int.
     * @return Rounded integer, clamped to the range of int
     *
     * Does not throw. A NaN yields 0, a value outside the range of int is
     * clamped to the nearest bound, and a fractional value is rounded to
     * nearest rather than truncated.
     */
    explicit operator int() const;

    /**
     * @brief Convert to double.
     * @return Double-precision floating-point representation
     *
     * Does not throw. A NaN, or a value beyond the range of a double,
     * yields 0.0. May lose precision for very large numbers or numbers with
     * many decimal places.
     */
    explicit operator double() const;

    /**
     * @brief Convert to long long.
     * @return Long long built from the integer part, discarding any fraction
     *
     * Does not throw. A NaN, or a value that overflows long long, yields 0.
     */
    explicit operator long long() const;

    /**
     * @brief Addition operator.
     * @param other The number to add
     * @return Result of addition
     *
     * Returns NaN if either operand is NaN.
     */
    number operator+(const number& other) const;

    /**
     * @brief Subtraction operator.
     * @param other The number to subtract
     * @return Result of subtraction
     *
     * Returns NaN if either operand is NaN.
     */
    number operator-(const number& other) const;

    /**
     * @brief Multiplication operator.
     * @param other The number to multiply by
     * @return Result of multiplication
     *
     * Returns NaN if either operand is NaN.
     */
    number operator*(const number& other) const;

    /**
     * @brief Division operator.
     * @param other The divisor
     * @return Result of division
     *
     * Returns NaN if either operand is NaN or if dividing by zero.
     * A quotient that terminates within 4096 digits is exact: 1 / 1024 is
     * 0.0009765625. Any other keeps 34 significant digits, as IEEE decimal128
     * does, and the digits after them are truncated:
     * 1 / 3 is 0.3333333333333333333333333333333333. The integer part is
     * always exact.
     */
    number operator/(const number& other) const;

    /**
     * @brief Modulo operator.
     * @param other The divisor for modulo operation
     * @return Remainder after division
     *
     * Returns NaN if either operand is NaN, if the divisor is zero,
     * or if either operand is not an integer.
     */
    number operator%(const number& other) const;

    /**
     * @brief Addition assignment operator.
     * @param other The number to add
     * @return Reference to this number after addition
     */
    number& operator+=(const number& other);

    /**
     * @brief Subtraction assignment operator.
     * @param other The number to subtract
     * @return Reference to this number after subtraction
     */
    number& operator-=(const number& other);

    /**
     * @brief Multiplication assignment operator.
     * @param other The number to multiply by
     * @return Reference to this number after multiplication
     */
    number& operator*=(const number& other);

    /**
     * @brief Division assignment operator.
     * @param other The divisor
     * @return Reference to this number after division
     */
    number& operator/=(const number& other);

    /**
     * @brief Modulo assignment operator.
     * @param other The divisor for modulo operation
     * @return Reference to this number after modulo operation
     */
    number& operator%=(const number& other);

    /**
     * @brief Create a NaN (Not a Number) value.
     * @return A number representing NaN
     *
     * Use this to create NaN values for error conditions or
     * to test against NaN using is_nan().
     */
    static number nan();

private:
    // Holds NaN or digits * 10^exponent. The digits end in no zero, so equal
    // values are held alike. An integer of up to 19 digits is held in place,
    // and more digits as text of their own.
    class storage {
    public:
        // The most digits that every std::uint64_t has room for
        static constexpr std::size_t kDigitsInPlace = 19;

        // Room for the digits held in place, as text
        using digit_buffer = std::array<char, kDigitsInPlace>;

        // Zero
        storage() noexcept;

        // The digits have no zero at either end, and are empty for zero.
        storage(std::string_view digits, std::int32_t exponent, bool negative, bool floating_point);

        storage(const storage& other);
        storage(storage&& other) noexcept;
        ~storage();

        storage& operator=(const storage& other);
        storage& operator=(storage&& other) noexcept;

        static storage nan() noexcept;

        [[nodiscard]] bool is_nan() const noexcept;
        [[nodiscard]] bool is_zero() const noexcept;
        [[nodiscard]] bool is_negative() const noexcept;
        [[nodiscard]] bool is_floating_point() const noexcept;
        [[nodiscard]] std::int32_t exponent() const noexcept;

        // The digits, written to buffer when they are held in place. They are
        // empty for zero.
        [[nodiscard]] std::string_view digits(digit_buffer& buffer) const noexcept;

    private:
        enum class form : std::uint8_t {
            nan,
            in_place,
            text
        };

        void take(storage& other) noexcept;
        void clear() noexcept;

        // Which member is in use is for storage to know, and to destroy.
        union digit_holder {
            digit_holder() noexcept;
            digit_holder(const digit_holder&) = delete;
            digit_holder(digit_holder&&) = delete;
            ~digit_holder();

            digit_holder& operator=(const digit_holder&) = delete;
            digit_holder& operator=(digit_holder&&) = delete;

            std::uint64_t integer;
            std::unique_ptr<const std::string> text;
        };

        // The members after the first keep this to 16 bytes.
        digit_holder _digits;
        std::int32_t _exponent{ 0 };
        form _form{ form::in_place };
        bool _negative{ false };
        bool _floating_point{ false };
    };

    explicit number(storage store) noexcept;
    number(const std::string& text, bool floating_point);

    static storage read(const std::string& text, bool floating_point);

    [[nodiscard]] std::string text() const;
    [[nodiscard]] number calculate(const number& other, char op) const;

    template <number_type T>
    static std::string arithmetic_text(const T n)
    {
        if constexpr (std::is_floating_point_v<T>) {
            std::array<char, 64> buffer{};
            const auto written = std::to_chars(buffer.data(), buffer.data() + buffer.size(), n);
            return (written.ec == std::errc{}) ? std::string(buffer.data(), written.ptr) : std::string();
        } else {
            return std::to_string(n);
        }
    }

    storage _store;
};

/**
 * @brief Stream output operator for number.
 * @param os The output stream
 * @param n The number to output
 * @return Reference to the output stream
 *
 * Outputs the string representation of the number to the stream.
 * For NaN values, outputs "NaN".
 */
std::ostream& operator<<(std::ostream& os, const number& n);

}  // namespace dross
