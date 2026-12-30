#pragma once

#include "../type/data.h"
#include "../type/error.h"
#include "../type/value.h"
#include "../type/value_traits.h"

#include <concepts>
#include <expected>

namespace dross::cbor {

/**
 * @brief CBOR (RFC 8949) reader and writer.
 *
 * CBOR is a binary format with the kinds JSON has, and also bytes, times and
 * numbers of any size, so every kind a dross::value holds has a place in it.
 * dross writes what other CBOR libraries read, and reads what they write as
 * far as a dross::value can hold it.
 *
 * Kinds:
 * - null and boolean ↔ the simple values null, true and false
 * - number ↔ an integer, a bignum, a float or a decimal fraction
 * - string ↔ a text string
 * - data ↔ a byte string
 * - array ↔ an array
 * - dictionary ↔ a map whose keys are text strings
 * - timestamp ↔ a date and time
 *
 * Any type with a dross::value_traits is written and read as well, through
 * the value it becomes:
 * @code
 * #include <dross/format/cbor.h>
 *
 * #include <map>
 * #include <string>
 *
 * int main()
 * {
 *     const std::map<std::string, int> stock{ { "apple", 3 }, { "pear", 5 } };
 *     const auto bytes = dross::cbor::serialize(stock);
 *     if (! bytes) {
 *         return 1;
 *     }
 *     const auto back = dross::cbor::deserialize<std::map<std::string, int>>(*bytes);
 *     return (back && (*back == stock)) ? 0 : 1;
 * }
 * @endcode
 */

/**
 * @brief Write a value as one CBOR data item.
 * @param input The value to write
 * @return The bytes of the item, or an error with
 *         std::errc::operation_not_supported whose detail() says why, such
 *         as "a string is not valid UTF-8"
 *
 * What is written:
 * - An integer takes the fewest bytes, and is a bignum (tags 2 and 3)
 *   beyond 64 bits
 * - A floating-point number (number::is_floating_point()) is the shortest
 *   of a half, single and double precision float that holds the double
 *   nearest to it, when deserialize() makes the same number from that:
 *   1.5 takes 3 bytes and 0.1 takes 9
 * - Any other floating-point number, such as the 34 digits of 1.0 / 3.0 by
 *   number, is a decimal fraction (tag 4), so no digit is lost. Not every
 *   CBOR library reads one as a number. For one that does not, round the
 *   number first: dross::number{ static_cast<double>(n) }
 * - NaN is the half precision NaN
 * - A timestamp is an RFC 3339 string (tag 0), with its offset and
 *   fractional seconds
 * - Arrays, maps and strings are written with their length. The entries of
 *   a dictionary are in the order it gives them
 *
 * What is refused is what deserialize() does not read back:
 * - A string or a key that is not valid UTF-8. dross::data holds any bytes
 * - Arrays and dictionaries nested deeper than 128
 * - A number of more than 4096 digits from its first nonzero digit to its
 *   last, or with more than 4096 digits after the decimal point
 * - Decimal fractions that, written out, have more than 16777216 zeros in
 *   all at the end of whole numbers and at the start of fractions
 */
std::expected<data, error> serialize(const value& input);

/**
 * @brief Read one CBOR data item as a value.
 * @param input The bytes of exactly one item
 * @return The value, or an error with std::errc::invalid_argument whose
 *         detail() names a byte, counted from 0, and what was wrong, such as
 *         "byte 4: a map key appears twice". The byte is where the last data
 *         item read starts: the one refused, or the last one read inside it
 *
 * It reads what serialize() writes, and also:
 * - Integers, lengths and floats that are not in the fewest bytes
 * - Floats of each width. A single and a double are read as the shortest
 *   text that gives the same float or double, so a single holding 0.1 is
 *   0.1; a half is read as its exact value
 * - A number of seconds from 1970 (tag 1), as a UTC timestamp; a float is
 *   rounded to the nanosecond
 * - Strings, arrays and maps of indefinite length
 * - undefined, as null
 * - An array of 8-bit unsigned integers (tag 64), as data, which is how
 *   some JavaScript libraries write a Uint8Array
 * - A map marked as a JavaScript Map (tag 259)
 * - An item marked as CBOR (tag 55799), without the mark
 *
 * It does not read yet, for want of a dross type to hold it:
 * - Infinity
 * - A map key that is not a text string, such as an integer
 * - Any other tag, such as a UUID (tag 37), and any other simple value
 *
 * It refuses:
 * - Input that ends inside an item, or has bytes after it
 * - A text string that is not valid UTF-8
 * - A map key that appears twice
 * - Arrays and maps nested deeper than 128
 * - Numbers beyond the limits serialize() has
 * - A date and time outside the years 0 to 9999, or that does not exist
 *
 * The memory a value takes is bounded by the size of the input, apart from
 * the zeros of decimal fractions: an array of empty maps, a byte each, takes
 * the most, over a hundred times its size. The time a bignum takes grows
 * with the square of its length, which the limit on digits bounds. Limit the
 * size of input that comes from others.
 */
std::expected<value, error> deserialize(const data& input);

/**
 * @brief Write an object as one CBOR data item.
 * @tparam T A type with a dross::value_traits
 * @param object The object to write
 * @return What serialize(const value&) returns for the value it becomes
 */
template <value_convertible_type T>
    requires(! std::same_as<T, value>)
std::expected<data, error> serialize(const T& object)
{
    return serialize(value_traits<T>::to_value(object));
}

/**
 * @brief Read one CBOR data item as an object.
 * @tparam T A type with a dross::value_traits
 * @param input The bytes of exactly one item
 * @return The object, or an error: the one deserialize(const data&) gives
 *         when the bytes are not read, and the one value_traits<T> gives,
 *         such as value_errc::kind_mismatch, when the value read is not a T
 */
template <value_convertible_type T>
std::expected<T, error> deserialize(const data& input)
{
    return deserialize(input).and_then([](const value& held) {
        return value_traits<T>::from_value(held);
    });
}

}  // namespace dross::cbor
