#pragma once

#include "dross/type/boolean.h"
#include "dross/type/data.h"
#include "dross/type/error.h"
#include "dross/type/number.h"
#include "dross/type/string.h"
#include "dross/type/timestamp.h"

#include <charconv>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <type_traits>
#include <utility>

namespace dross {

class boolean;
class number;
class string;
class array;
class dictionary;
class timestamp;
class data;
class value;

template <typename T>
struct value_traits;

/**
 * @brief A type that value_traits converts to and from a dross::value.
 */
template <typename T>
concept value_convertible_type = requires(const T& object, const value& held) {
    { value_traits<T>::to_value(object) } -> std::same_as<value>;
    { value_traits<T>::from_value(held) } -> std::same_as<std::expected<T, error>>;
};

/**
 * @brief The types a value holds as they are.
 */
template <typename T>
concept value_kind_type = std::same_as<T, boolean> || std::same_as<T, number> || std::same_as<T, string>
                          || std::same_as<T, array> || std::same_as<T, dictionary> || std::same_as<T, timestamp>
                          || std::same_as<T, data>;

/**
 * @brief Character types, which value does not read as numbers.
 *
 * Whether 'a' means a character or its code is not clear from the call, so
 * value asks for number or string to be named.
 */
template <typename T>
concept character_type = std::same_as<T, char> || std::same_as<T, wchar_t> || std::same_as<T, char8_t>
                         || std::same_as<T, char16_t> || std::same_as<T, char32_t>;

/**
 * @brief Arithmetic types that value holds as a number: all but bool and characters.
 *
 * signed char and unsigned char (std::int8_t, std::uint8_t) are numbers, not characters.
 */
template <typename T>
concept value_number_type = number_type<T> && (! std::same_as<T, bool>) && (! character_type<T>);

/**
 * @brief Polymorphic value type that can hold any supported dross type.
 *
 * The value class provides a type-safe polymorphic container that can hold
 * any of the core dross types (boolean, number, string, array, dictionary, timestamp, data). It uses
 * std::variant internally for type safety and performance, and provides
 * convenient construction and conversion methods.
 *
 * Key features:
 * - Type-safe polymorphic storage using std::variant
 * - Value semantics (copyable and assignable)
 * - Convenient construction from any supported type
 * - Template-based type checking and casting
 * - Thread-safe for read operations
 *
 * Supported types:
 * - boolean: True/false values with logical operations
 * - number: Arbitrary precision arithmetic
 * - string: UTF-8 text held as bytes
 * - array: Dynamic arrays of values
 * - dictionary: Key-value mappings
 * - timestamp: Date and time values with timezone support
 * - data: Binary data with encoding and I/O capabilities
 * - Arithmetic types (automatically converted to number)
 * - String types (automatically converted to string)
 *
 * Performance characteristics:
 * - Construction: O(1) for simple types, O(n) for complex types
 * - Type checking: O(1) compile-time and runtime checks
 * - Converting with as<T>(): O(n), a copy of what is held
 * - Reading with get_if<T>(): O(1), without copying
 * - Memory usage: Size of largest possible type plus small overhead
 *
 * Nesting:
 * - Values can nest to any depth: copying, assigning, comparing and
 *   destroying them does not use more of the stack the deeper they go
 *
 * Thread safety:
 * - Const operations are thread-safe
 * - Non-const operations require external synchronization
 *
 * @code
 * // Basic usage with different types
 * dross::value bool_val = dross::boolean{true};
 * dross::value num = dross::number{42};
 * dross::value str = dross::string{"hello"};
 * dross::value arr = dross::array{dross::value{1}, dross::value{2}, dross::value{3}};
 *
 * // Automatic type conversion
 * dross::value int_val = 123;      // Creates number
 * dross::value flag = true;        // Creates boolean
 * dross::value str_val = "text";   // Creates string
 *
 * // Converting back, which fails when the value holds something else
 * if (const auto n = num.as<dross::number>()) {
 *     dross::number doubled = *n + *n;
 * }
 *
 * // Reading what an array or a dictionary holds
 * dross::value first = arr[0];
 *
 * // Braces hold the value they enclose; a list is built as an array
 * dross::value one = dross::value{dross::number{42}};
 * dross::value list_val = dross::array{dross::value{1}, dross::value{"two"}, dross::value{3.0}};
 * @endcode
 */
class value final {
public:
    /**
     * @brief Default constructor creating a null value.
     */
    value();

    /**
     * @brief Copy constructor.
     * @param other The value to copy from
     */
    value(const value& other);

    /**
     * @brief Move constructor.
     * @param other The value to move from
     */
    value(value&& other) noexcept;

    /**
     * @brief Construct from a boolean.
     * @param bool_val The boolean to store
     */
    value(const boolean& bool_val);

    /**
     * @brief Construct from a number.
     * @param num The number to store
     */
    value(const number& num);

    /**
     * @brief Construct from a string.
     * @param str The string to store
     */
    value(const string& str);

    /**
     * @brief Construct from a string, taking its contents.
     * @param str The string to move from
     */
    value(string&& str);

    /**
     * @brief Construct from an array.
     * @param arr The array to store
     */
    value(const array& arr);

    /**
     * @brief Construct from an array, taking its contents.
     * @param arr The array to move from
     */
    value(array&& arr);

    /**
     * @brief Construct from a dictionary.
     * @param dict The dictionary to store
     */
    value(const dictionary& dict);

    /**
     * @brief Construct from a dictionary, taking its contents.
     * @param dict The dictionary to move from
     */
    value(dictionary&& dict);

    /**
     * @brief Construct from a timestamp.
     * @param ts The timestamp to store
     */
    value(const timestamp& ts);

    /**
     * @brief Construct from data.
     * @param d The data to store
     */
    value(const data& d);

    /**
     * @brief Construct from data, taking its contents.
     * @param d The data to move from
     */
    value(data&& d);

    /**
     * @brief Destructor.
     */
    ~value();

    /**
     * @brief Construct from an arithmetic type other than bool or a character.
     * @param n The arithmetic value to convert to number
     *
     * Automatically converts arithmetic types to number for convenient usage.
     * A character is not accepted: name number or string instead.
     */
    template <value_number_type T>
    value(const T n)
        : value(number(n))
    {
    }

    /**
     * @brief Construct from bool, holding a boolean.
     * @param b The bool to hold
     *
     * Only bool itself is accepted, so an integer is held as a number.
     */
    template <std::same_as<bool> B>
    value(const B b)
        : value(boolean(b))
    {
    }

    /**
     * @brief Refuses a character: name number or string instead.
     */
    template <character_type T>
    value(T) = delete;

    /**
     * @brief Construct from any string-like type.
     * @param s The string value to convert to string
     *
     * Automatically converts string types to string for convenient usage.
     */
    template <string_type T>
    value(const T s)
        : value(string(s))
    {
    }

    /**
     * @brief Test equality with another value.
     * @param other The value to compare with
     * @return true if both values contain the same type and data
     *
     * Performs deep comparison considering both type and content.
     */
    [[nodiscard]] bool equals(const value& other) const;

    /**
     * @brief Equality comparison operator.
     * @param other The value to compare with
     * @return true if values are equal
     */
    bool operator==(const value& other) const;

    /**
     * @brief Inequality comparison operator.
     * @param other The value to compare with
     * @return true if values are not equal
     */
    bool operator!=(const value& other) const;

    /**
     * @brief Test whether the value holds anything.
     * @return false if the value is null, true otherwise
     *
     * This is a null test, not the truth of what is held: a value holding
     * boolean(false), number(0) or an empty string, array or dictionary is
     * true. Ask the held type for its own value or emptiness.
     */
    explicit operator bool() const;

    /**
     * @brief Assignment from nullptr (creates null value).
     * @return Reference to this value
     */
    value& operator=(std::nullptr_t);

    /**
     * @brief Copy assignment operator.
     * @param other The value to assign from
     * @return Reference to this value
     */
    value& operator=(const value& other);

    /**
     * @brief Move assignment operator.
     * @param other The value to move from
     * @return Reference to this value
     *
     * Do not move a value into something it holds: the memory is never
     * freed. Copy it there instead.
     */
    value& operator=(value&& other) noexcept;

    /**
     * @brief Assignment from boolean.
     * @param bool_val The boolean to assign
     * @return Reference to this value
     */
    value& operator=(const boolean& bool_val);

    /**
     * @brief Assignment from number.
     * @param num The number to assign
     * @return Reference to this value
     */
    value& operator=(const number& num);

    /**
     * @brief Assignment from string.
     * @param str The string to assign
     * @return Reference to this value
     */
    value& operator=(const string& str);

    /**
     * @brief Assignment from string, taking its contents.
     * @param str The string to move from
     * @return Reference to this value
     */
    value& operator=(string&& str);

    /**
     * @brief Assignment from array.
     * @param arr The array to assign
     * @return Reference to this value
     */
    value& operator=(const array& arr);

    /**
     * @brief Assignment from array, taking its contents.
     * @param arr The array to move from
     * @return Reference to this value
     *
     * Do not move an array into one of its own elements, as
     * a[0] = std::move(a) does: the memory is never freed. Copy it there
     * instead, with a[0] = a.
     */
    value& operator=(array&& arr);

    /**
     * @brief Assignment from dictionary.
     * @param dict The dictionary to assign
     * @return Reference to this value
     */
    value& operator=(const dictionary& dict);

    /**
     * @brief Assignment from dictionary, taking its contents.
     * @param dict The dictionary to move from
     * @return Reference to this value
     *
     * Do not move a dictionary into one of its own entries, as
     * d["k"] = std::move(d) does: the memory is never freed. Copy it there
     * instead, with d["k"] = d.
     */
    value& operator=(dictionary&& dict);

    /**
     * @brief Assign a timestamp to this value.
     * @param ts The timestamp to assign
     * @return Reference to this value
     */
    value& operator=(const timestamp& ts);

    /**
     * @brief Assign data to this value.
     * @param d The data to assign
     * @return Reference to this value
     */
    value& operator=(const data& d);

    /**
     * @brief Assignment from data, taking its contents.
     * @param d The data to move from
     * @return Reference to this value
     */
    value& operator=(data&& d);

    /**
     * @brief Assignment from an arithmetic type other than bool or a character.
     * @param n The arithmetic value to assign as a number
     * @return Reference to this value
     */
    template <value_number_type T>
    value& operator=(const T n)
    {
        return *this = number(n);
    }

    /**
     * @brief Assignment from bool, holding a boolean.
     * @param b The bool to assign
     * @return Reference to this value
     */
    template <std::same_as<bool> B>
    value& operator=(const B b)
    {
        return *this = boolean(b);
    }

    /**
     * @brief Refuses a character: name number or string instead.
     */
    template <character_type T>
    value& operator=(T) = delete;

    /**
     * @brief Assignment from any string-like type.
     * @param s The string value to assign
     * @return Reference to this value
     */
    template <string_type T>
    value& operator=(const T s)
    {
        return *this = string(s);
    }

    /**
     * @brief Check if the value contains a specific type.
     * @tparam T The type to check for
     * @return true if the value contains type T, false otherwise
     *
     * Supports checking for boolean, number, string, array, dictionary, timestamp, and data types.
     */
    template <class T>
    [[nodiscard]] bool is() const noexcept;

    /**
     * @brief Convert the value to a type it can hold, or to any other type
     * that has a conversion.
     * @tparam T The type to convert to
     * @return The T, or the error that says why there is none:
     *         value_errc::kind_mismatch when the value holds another type
     *         or is null, and what value_traits<T>::from_value() reports
     *
     * A T other than the types a value holds, such as int, std::string or
     * std::vector<int>, is converted by value_traits<T>.
     *
     * The result converts to bool as true when there is a T, also when that
     * T is false: compare it, or give a default with value_or().
     *
     * What is held is copied: use get_if<T>() to read without copying.
     *
     * @code
     * dross::dictionary config;
     * config["port"] = 8080;
     * config["debug"] = false;
     *
     * const int port = config["port"].as<int>().value_or(80);
     * const bool debug = config["debug"].as<bool>().value_or(false);
     * if (const auto name = config["name"].as<std::string>(); ! name) {
     *     std::cerr << name.error() << std::endl;
     * }
     * @endcode
     */
    template <value_convertible_type T>
    [[nodiscard]] std::expected<T, error> as() const
    {
        return value_traits<T>::from_value(*this);
    }

    /**
     * @brief Read the held object without copying it.
     * @tparam T The type to read
     * @return A pointer to the held object, or nullptr when the value holds
     *         another type
     *
     * The pointer stays valid until this value is assigned to or destroyed.
     * A temporary value is refused, as the pointer would outlive it.
     *
     * @code
     * dross::value val = dross::array{ 1, 2 };
     * if (const auto* items = val.get_if<dross::array>()) {
     *     std::size_t count = items->length();
     * }
     * @endcode
     */
    template <class T>
    [[nodiscard]] const T* get_if() const& noexcept;

    template <class T>
    [[nodiscard]] const T* get_if() const&& = delete;

    /**
     * @brief Read what a dictionary holds under a key.
     * @param key The key to read
     * @return The value under the key, or a null value when there is no such
     *         key or this value is not a dictionary
     *
     * So a path through nested values is read in one expression, and its end
     * tells whether all of it was there. It adds no entry.
     *
     * The reference stays valid until this value is changed or destroyed. A
     * temporary value is refused, as the reference would outlive it.
     *
     * @code
     * dross::dictionary server;
     * server["ports"] = dross::array{ 8001, 8002 };
     * const dross::value config = server;
     *
     * const auto port = config["ports"][0].as<int>();
     * const auto host = config["host"]["name"].as<std::string>();  // an error
     * @endcode
     */
    [[nodiscard]] const value& value_for(const std::string& key) const&;
    [[nodiscard]] const value& value_for(const std::string& key) const&& = delete;

    /**
     * @brief Read what an array holds at an index.
     * @param index The index to read
     * @return The value at the index, or a null value when the index is out
     *         of bounds or this value is not an array
     *
     * The reference stays valid as that of value_for() does.
     */
    [[nodiscard]] const value& value_at(std::size_t index) const&;
    [[nodiscard]] const value& value_at(std::size_t index) const&& = delete;

    /**
     * @brief Refuses a character or a bool, which is likely a mistaken key.
     */
    template <typename T>
        requires character_type<T> || std::same_as<T, bool>
    [[nodiscard]] const value& value_at(T) const = delete;

    /**
     * @brief Read what a dictionary holds under a key, as value_for() does.
     * @param key The key to read
     * @return The value under the key, or a null value
     */
    const value& operator[](const std::string& key) const&;
    const value& operator[](const std::string& key) const&& = delete;

    /**
     * @brief Read what an array holds at an index, as value_at() does.
     * @param index The index to read
     * @return The value at the index, or a null value
     */
    const value& operator[](std::size_t index) const&;
    const value& operator[](std::size_t index) const&& = delete;

    /**
     * @brief Refuses a character or a bool: write a key as v["x"], not v['x'].
     */
    template <typename T>
        requires character_type<T> || std::same_as<T, bool>
    const value& operator[](T) const = delete;

private:
    class storage;
    std::unique_ptr<storage> _store;
};

/**
 * @brief Why value_traits<T>::from_value() could not make a T.
 */
enum class value_errc : std::uint8_t {
    kind_mismatch = 1,  ///< The value holds another kind, such as a string where a number is wanted
    out_of_range,       ///< The number does not fit the type, or has a fraction where an integer is wanted
};

/**
 * @brief Get the category of value_errc, named "dross.value".
 * @return The one category object, the same on every call
 */
const std::error_category& value_category() noexcept;

/**
 * @brief Make an error code from a value_errc.
 * @param e The value
 * @return An error code of value_category()
 */
std::error_code make_error_code(value_errc e) noexcept;

}  // namespace dross

template <>
struct std::is_error_code_enum<dross::value_errc> : std::true_type { };

namespace dross {

/**
 * @brief How a T becomes a dross::value and comes back from one.
 *
 * It is not defined for any type by default. A type is given a conversion by
 * specializing it in namespace dross with two static functions:
 *
 * @code
 * struct point {
 *     int x;
 *     int y;
 * };
 *
 * template <>
 * struct dross::value_traits<point> {
 *     static dross::value to_value(const point& p)
 *     {
 *         dross::dictionary d;
 *         d["x"] = p.x;
 *         d["y"] = p.y;
 *         return d;
 *     }
 *
 *     static std::expected<point, dross::error> from_value(const dross::value& v)
 *     {
 *         const auto x = v["x"].as<int>();
 *         const auto y = v["y"].as<int>();
 *         if (! x || ! y) {
 *             return std::unexpected(! x ? x.error() : y.error());
 *         }
 *         return point{ *x, *y };
 *     }
 * };
 *
 * int main()
 * {
 *     const dross::value held = dross::value_traits<point>::to_value(point{ 1, 2 });
 *     const auto back = dross::value_traits<point>::from_value(held);
 *     return back ? 0 : 1;
 * }
 * @endcode
 *
 * to_value() always succeeds. from_value() returns an error when the value
 * does not have the shape the type needs, since a value received from
 * elsewhere can be anything; value_errc names the reasons dross itself
 * reports.
 *
 * dross gives a conversion to:
 * - dross::value itself, and the kinds it holds: boolean, number, string,
 *   array, dictionary, timestamp and data
 * - bool, integer and floating-point types; character types have none, as
 *   dross::value does not take them as numbers
 * - std::string
 * - std::optional, std::vector, and std::map and std::unordered_map keyed by
 *   std::string, of any type that has a conversion. The one of std::vector
 *   is in dross/type/array.h, and those of the maps are in
 *   dross/type/dictionary.h
 *
 * @tparam T The type to convert
 */
template <typename T>
struct value_traits;

/**
 * @brief The conversion of dross::value itself, which keeps the value as it is.
 */
template <>
struct value_traits<value> {
    static value to_value(const value& object)
    {
        return object;
    }

    static std::expected<value, error> from_value(const value& held)
    {
        return held;
    }
};

/**
 * @brief The conversion of a kind dross::value holds: boolean, number,
 * string, array, dictionary, timestamp or data.
 *
 * from_value() fails with value_errc::kind_mismatch when the value holds
 * another kind, or is null.
 */
template <value_kind_type T>
struct value_traits<T> {
    static value to_value(const T& object)
    {
        return object;
    }

    static std::expected<T, error> from_value(const value& held)
    {
        if (const T* const found = held.get_if<T>()) {
            return *found;
        }
        return std::unexpected(value_errc::kind_mismatch);
    }
};

/**
 * @brief The conversion of bool, held as a boolean.
 */
template <>
struct value_traits<bool> {
    static value to_value(const bool object)
    {
        return boolean{ object };
    }

    static std::expected<bool, error> from_value(const value& held)
    {
        if (const auto* const found = held.get_if<boolean>()) {
            return found->value();
        }
        return std::unexpected(value_errc::kind_mismatch);
    }
};

/**
 * @brief The conversion of an integer type, held as a number.
 *
 * from_value() fails with value_errc::kind_mismatch when the value is not a
 * number, and with value_errc::out_of_range when the number is NaN, has a
 * fraction, or does not fit T. A number made as floating point with no
 * fraction, such as 2.0, gives the integer.
 */
template <value_number_type T>
    requires std::integral<T>
struct value_traits<T> {
    static value to_value(const T object)
    {
        return number{ object };
    }

    static std::expected<T, error> from_value(const value& held)
    {
        const auto* const found = held.get_if<number>();
        if (found == nullptr) {
            return std::unexpected(value_errc::kind_mismatch);
        }
        if (! found->is_integer()) {
            return std::unexpected(value_errc::out_of_range);
        }
        // An integer number's text is its digits alone, with a sign when negative.
        const std::string text = static_cast<std::string>(*found);
        T result{};
        const auto [end, code] = std::from_chars(text.data(), text.data() + text.size(), result);
        if ((code != std::errc{}) || (end != text.data() + text.size())) {
            return std::unexpected(value_errc::out_of_range);
        }
        return result;
    }
};

/**
 * @brief The conversion of a floating-point type, held as a number.
 *
 * to_value() makes an infinity NaN, as number does. from_value() rounds the
 * number to the nearest value of double, and then of T; a long double gets
 * no more precision than double. It fails with value_errc::kind_mismatch
 * when the value is not a number, and with value_errc::out_of_range when the
 * number is too large in magnitude to round to a finite value of T.
 */
template <std::floating_point T>
struct value_traits<T> {
    static value to_value(const T object)
    {
        return number{ object };
    }

    static std::expected<T, error> from_value(const value& held)
    {
        const auto* const found = held.get_if<number>();
        if (found == nullptr) {
            return std::unexpected(value_errc::kind_mismatch);
        }
        if (found->is_nan()) {
            return std::numeric_limits<T>::quiet_NaN();
        }
        static const number kOverflow = rounds_to_infinity();
        static const number kNegativeOverflow = number{} - kOverflow;
        if ((*found >= kOverflow) || (*found <= kNegativeOverflow)) {
            return std::unexpected(value_errc::out_of_range);
        }
        const T result = static_cast<T>(static_cast<double>(*found));
        // Rounding to double and then to T can still reach infinity just below
        // the bound.
        if (std::isinf(result)) {
            return std::unexpected(value_errc::out_of_range);
        }
        return result;
    }

private:
    // The number goes through double, so a wider T is bounded as double is.
    using bound_type = std::conditional_t<(sizeof(T) > sizeof(double)), double, T>;

    // The least magnitude that rounds to infinity in bound_type, every digit
    // of it: halfway between the largest finite value and the next power of
    // two, (2^(digits + 1) - 1) * 2^(max_exponent - digits - 1).
    static number rounds_to_infinity()
    {
        using limits = std::numeric_limits<bound_type>;
        number result{ (std::uint64_t{ 1 } << static_cast<unsigned int>(limits::digits + 1)) - 1 };
        const number two{ 2 };
        for (int i = 0; i < limits::max_exponent - limits::digits - 1; ++i) {
            result = result * two;
        }
        return result;
    }
};

/**
 * @brief The conversion of std::string, held as a string.
 *
 * from_value() fails with value_errc::kind_mismatch when the value holds
 * another kind, or is null.
 */
template <>
struct value_traits<std::string> {
    static value to_value(const std::string& object)
    {
        return string{ object };
    }

    static std::expected<std::string, error> from_value(const value& held)
    {
        if (const auto* const found = held.get_if<string>()) {
            return static_cast<std::string>(*found);
        }
        return std::unexpected(value_errc::kind_mismatch);
    }
};

/**
 * @brief The conversion of std::optional, held as null when it is empty.
 *
 * A null value comes back as an empty optional, so a T that is itself held
 * as null, such as an empty optional inside an optional, comes back as an
 * empty optional too.
 */
template <value_convertible_type T>
struct value_traits<std::optional<T>> {
    static value to_value(const std::optional<T>& object)
    {
        if (! object) {
            return value{};
        }
        return value_traits<T>::to_value(*object);
    }

    static std::expected<std::optional<T>, error> from_value(const value& held)
    {
        if (! held) {
            return std::optional<T>{};
        }
        auto converted = value_traits<T>::from_value(held);
        if (! converted) {
            return std::unexpected(std::move(converted).error());
        }
        return std::optional<T>{ std::move(*converted) };
    }
};

}  // namespace dross
