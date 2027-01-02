#pragma once

#include "../type/data.h"
#include "../type/dictionary.h"
#include "../type/error.h"
#include "../type/value.h"

#include <cstddef>
#include <expected>

namespace dross::json {

/**
 * @namespace dross::json
 *
 * @brief JSON (RFC 8259) reader and writer.
 *
 * Kinds:
 * - null, boolean and string ↔ the same in JSON
 * - number ↔ a number, with every digit it has
 * - array ↔ an array
 * - dictionary ↔ an object, with its members in the same order
 *
 * JSON has no form for a timestamp, for data or for NaN. They are refused
 * rather than written as something that reads back as another kind; put a
 * string in their place to write them. dross::cbor has a form for each.
 *
 * Any type with a dross::value_traits is written and read as well, through
 * the value it becomes:
 * @code
 * #include <dross/format/json.h>
 *
 * #include <map>
 * #include <string>
 *
 * int main()
 * {
 *     const std::map<std::string, int> stock{ { "apple", 3 }, { "pear", 5 } };
 *     const auto text = dross::json::serialize(stock);  // {"apple":3,"pear":5}
 *     if (! text) {
 *         return 1;
 *     }
 *     const auto back = dross::json::deserialize<std::map<std::string, int>>(*text);
 *     return (back && (*back == stock)) ? 0 : 1;
 * }
 * @endcode
 */

/**
 * @brief How the parts of a JSON text are laid out. It changes only the
 *        whitespace between them, and so not what the text says.
 */
struct layout {
    /**
     * @brief The spaces each level of nesting is indented by, with every
     *        element and member on a line of its own. 0 puts the whole text
     *        on one line, without any whitespace.
     */
    std::size_t indent = 0;
};

/**
 * @brief Write a value as a JSON text.
 * @param input The value to write, of any kind JSON has
 * @param arrangement How to lay the text out, on one line unless given
 * @return The text in UTF-8, without a newline at its end, or an error with
 *         std::errc::operation_not_supported whose detail() says why, such
 *         as "JSON has no form for a timestamp"
 *
 * What is written:
 * - A number has no exponent and no zeros at the end of its fraction. A
 *   floating-point number (number::is_floating_point()) that is integral
 *   ends with ".0", so that it reads back as one
 * - A string has escapes only for what JSON requires: the quote, the
 *   backslash and control characters. Other characters are written as they are
 *
 * What is refused:
 * - A timestamp, data and NaN
 * - A string or a key that is not valid UTF-8
 * - Arrays and dictionaries nested deeper than 128
 */
std::expected<data, error> serialize(const value& input, const layout& arrangement = {});

/**
 * @brief Read a JSON text as a value.
 * @param input One JSON value in UTF-8, with only whitespace around it
 * @return The value, or an error with std::errc::invalid_argument whose
 *         detail() names a line and a column, both counted from 1 and the
 *         column in bytes, and what was wrong, such as
 *         "line 2, column 3: expected ':'". They are where the part refused
 *         starts, or the end of the text when more was expected
 *
 * Every digit of a number is kept, but not how it was written: 1.10 is read
 * as 1.1 and 1e3 as 1000. A number with a fraction or an exponent is a
 * floating-point number.
 *
 * What is refused, besides what RFC 8259 does not allow:
 * - An object that has a name twice, since readers disagree on which counts
 * - A string that is not valid UTF-8, and a \\u escape for half of a
 *   surrogate pair
 * - Arrays and objects nested deeper than 128
 * - Numbers whose exponent expands them past 4096 digits, such as 1e5000,
 *   and numbers whose exponents expand them by more than 16777216
 *   characters in all
 * - A byte order mark
 *
 * Every value takes more memory than its text. Limit the size of input that
 * comes from others.
 */
std::expected<value, error> deserialize(const data& input);

/**
 * @brief Lay a JSON text out anew.
 * @param input One JSON value in UTF-8, with only whitespace around it
 * @param arrangement How to lay it out
 * @return The text with only the whitespace between its parts changed, or
 *         the error deserialize() would give. Numbers and strings stay as
 *         they are written, so a number of any size is taken
 *
 * Use it for a text that comes from elsewhere. serialize() takes the layout
 * of a text it writes.
 * @code
 * const dross::data received{ R"({"version":1.10})" };
 * const auto readable = dross::json::format(received, dross::json::layout{ .indent = 2 });
 * @endcode
 */
std::expected<data, error> format(const data& input, const layout& arrangement);

/**
 * @brief Write an object as a JSON text.
 * @tparam T A type with a dross::value_traits
 * @param object The object to write
 * @param arrangement How to lay the text out, on one line unless given
 * @return What serialize(const value&, const layout&) returns for the value
 *         it becomes
 */
template <value_convertible_type T>
std::expected<data, error> serialize(const T& object, const layout& arrangement = {})
{
    return serialize(value_traits<T>::to_value(object), arrangement);
}

/**
 * @brief Read a JSON text as an object.
 * @tparam T A type with a dross::value_traits
 * @param input One JSON value in UTF-8, with only whitespace around it
 * @return The object, or an error: the one deserialize(const data&) gives
 *         when the text is not read, and the one value_traits<T> gives,
 *         such as value_errc::kind_mismatch, when the value read is not a T
 */
template <value_convertible_type T>
std::expected<T, error> deserialize(const data& input)
{
    return deserialize(input).and_then([](const value& held) {
        return value_traits<T>::from_value(held);
    });
}

}  // namespace dross::json
