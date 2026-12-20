#pragma once

#include "dross/type/boolean.h"
#include "dross/type/data.h"
#include "dross/type/number.h"
#include "dross/type/string.h"
#include "dross/type/timestamp.h"

#include <concepts>
#include <memory>

namespace dross {

class boolean;
class number;
class string;
class array;
class dictionary;
class timestamp;
class data;
class value;

/**
 * @brief Cast a value to a specific type.
 * @tparam T The target type to cast to
 * @param val The value to cast from
 * @return The contained object of type T
 *
 * When the value holds another type this returns a default-constructed T
 * rather than the contained object, so call value.is<T>() first. It does
 * not throw.
 * Supported types: boolean, number, string, array, dictionary, timestamp, data.
 *
 * @code
 * dross::value val = dross::number{42};
 * if (val.is<dross::number>()) {
 *     dross::number n = dross::value_cast<dross::number>(val);
 * }
 * @endcode
 */
template <class T>
T value_cast(const value& val) noexcept;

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
 * - Casting with as<T>() or value_cast: O(n), a copy of what is held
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
 * // Type checking and casting
 * if (num.is<dross::number>()) {
 *     dross::number n = dross::value_cast<dross::number>(num);
 * }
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
     * Use this before casting: as<T>() hands back a default-constructed T
     * when the value holds something else.
     * Supports checking for boolean, number, string, array, dictionary, timestamp, and data types.
     */
    template <class T>
    [[nodiscard]] bool is() const noexcept;

    /**
     * @brief Cast the value to a specific type.
     * @tparam T The type to cast to
     * @return The value as the specified type
     *
     * This is a convenience method that delegates to value_cast, and it
     * copies what is held: use get_if<T>() to read without copying.
     * When the value holds another type this returns a default-constructed
     * T rather than the contained object, so call is<T>() first. It does
     * not throw.
     */
    template <class T>
    [[nodiscard]] T as() const noexcept;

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

private:
    template <class T>
    friend T value_cast(const value&) noexcept;

    class storage;
    std::unique_ptr<storage> _store;
};

}  // namespace dross
