#pragma once

#include "../type/data.h"
#include "../type/dictionary.h"
#include "../type/error.h"
#include "../type/value.h"

#include <expected>

namespace dross::toml {

/**
 * @namespace dross::toml
 *
 * @brief TOML format parser and serializer.
 *
 * This module provides functionality to convert between TOML format binary data
 * and dross structured data types. It reads and writes a subset of TOML v1.0.0;
 * deserialize() lists the forms it does not read.
 *
 * Key features:
 * - Bidirectional conversion (deserialize/serialize)
 * - Integration with dross::value type system
 * - Unicode support for strings and keys
 *
 * Supported TOML types mapping to dross types:
 * - TOML String → dross::string
 * - TOML Integer → dross::number
 * - TOML Float → dross::number
 * - TOML Boolean → dross::boolean
 * - TOML Array → dross::array
 * - TOML Table → dross::dictionary
 * - TOML Array of Tables → dross::array of dross::dictionary
 * - TOML Offset Date-Time → dross::timestamp
 *
 * A timestamp always has an offset, so a local date-time, a local date and
 * a local time are not read.
 *
 * @code
 * // Deserialize TOML data to dictionary structure
 * dross::data toml_content{"title = \"Example\"\nversion = 1.0"};
 * auto result = dross::toml::deserialize(toml_content);
 * if (result) {
 *     const dross::value config = *result;
 *     // Each is an error when the document has no such key or another type
 *     auto title = config["title"].as<dross::string>();
 *     auto version = config["version"].as<dross::number>();
 * }
 *
 * // Serialize dictionary structure to TOML format
 * dross::dictionary config;
 * config["title"] = dross::value(dross::string{"My App"});
 * config["version"] = dross::value(dross::number{"1.0"});
 * auto toml_data = dross::toml::serialize(config);
 * if (toml_data) {
 *     std::string toml_string = toml_data.value();
 * }
 * @endcode
 */

/**
 * @brief Deserialize TOML format binary data to dictionary structure.
 *
 * Converts TOML format text data to dross dictionary type.
 * The input data is expected to be valid UTF-8 encoded TOML content.
 * TOML documents always have a table (dictionary) as their root structure.
 * A dictionary gives its keys in the order the document first names them.
 *
 * @param input TOML format binary data (UTF-8 encoded)
 * @return Parsed dictionary structure on success, error on failure. The
 *         error is std::errc::invalid_argument, and its detail() names a
 *         line and a column, both counted from 1 and the column in bytes,
 *         and what was wrong, such as "line 2, column 3: Expected '='".
 *         For a key or table defined twice they are where its key/value
 *         pair or table header starts; otherwise they are where reading
 *         stopped.
 *
 * Error conditions:
 * - Invalid TOML syntax
 * - Encoding errors (non-UTF-8 content)
 * - Control characters other than tab, except a CR that ends a line as CRLF
 * - Unicode escapes that do not name a Unicode scalar value
 * - Numbers that number cannot hold: an exponent that expands the number
 *   past 4096 digits, such as 1e5000
 * - A key or table defined twice, including a table header that names a
 *   key already set by a key/value pair or an inline table, a table header
 *   that names a table dotted keys created, and a dotted key that adds to a
 *   table a header or an inline table defined
 * - An array of tables and another definition of the same key: a [[name]]
 *   header that names a key a key/value pair set or a table that other
 *   headers or dotted keys created, and a [name] header, a key/value pair
 *   or a dotted key that names an array of tables
 * - Numbers with a leading zero or without a digit on both sides of the
 *   decimal point, such as 01, 1. and -.5
 * - Datetimes that do not exist, such as February 30
 * - A newline or a comment inside an inline table, outside its values
 * - Tables and arrays nested deeper than 128, the document's own table
 *   being the first level; every table a header, a dotted key, an inline
 *   table or an array of tables opens counts
 *
 * Valid TOML that fails to read:
 * - Local date-times, local dates and local times, which timestamp cannot
 *   hold, fail with "timestamp cannot hold a datetime without an offset"
 * - The floats inf and nan, with or without a sign, fail with "number has
 *   no infinity and keeps nan for errors"
 * - A leap second, written as second 60, which timestamp cannot hold,
 *   fails with "Invalid datetime"
 *
 * A newline in a multi-line string is kept as it is written, LF or CRLF.
 *
 * @note Comments are skipped and are not kept in the result.
 */
std::expected<dictionary, error> deserialize(const data& input);

/**
 * @brief Serialize dictionary structure to TOML format binary data.
 *
 * Converts dross dictionary type to TOML format text data.
 * The output will be valid UTF-8 encoded TOML content.
 * TOML documents always have a table (dictionary) as their root structure.
 *
 * @param input Dictionary structure to serialize
 * @return TOML format binary data on success, error on failure. The error
 *         is std::errc::operation_not_supported, and its detail() says why,
 *         such as "NaN cannot be written as a TOML value".
 *
 * Error conditions:
 * - Unsupported value types, such as data
 * - Values that cannot be represented in TOML format, such as a NaN number
 * - Strings or keys that are not valid UTF-8
 * - Tables and arrays nested deeper than 128, which deserialize() does not
 *   read, counted as deserialize() counts them
 *
 * Serialization rules:
 * - Keys are written in the order the dictionary gives them, except that
 *   within a table those written under a header of their own, as tables
 *   and arrays of tables are, come after the others
 * - Arrays are formatted with proper spacing
 * - Nested tables use dotted notation when appropriate
 * - An array whose elements are all dictionaries is written as an array
 *   of tables, with a [[name]] header for each element. An empty array
 *   and an array that mixes dictionaries with other values are written
 *   inline
 * - Strings are properly escaped according to TOML rules. A string read
 *   from a literal or multi-line string is written as a basic string with
 *   the same text
 * - Numbers are written in number's canonical form, without trailing zeros.
 *   An integer read in hexadecimal, octal or binary is written in decimal,
 *   and a number read with underscores, such as 1_000, without them.
 *   A floating-point number (number::is_floating_point()) whose value is
 *   integral is written with ".0", so a float read as 1.0 or 1e2 is written
 *   as 1.0 or 100.0, and an integer as an integer.
 *   An integral value outside the 64-bit range of TOML integers is written
 *   as a float (9223372036854775808.0). dross reads it back exactly, but a
 *   reader that holds floats as 64-bit doubles may round it.
 *
 * @note The serializer produces clean, readable TOML output
 *       suitable for human editing and version control.
 */
std::expected<data, error> serialize(const dictionary& input);

}  // namespace dross::toml