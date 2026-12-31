#include "dross/format/cbor.h"

#include "dross/type/array.h"
#include "dross/type/boolean.h"
#include "dross/type/data.h"
#include "dross/type/dictionary.h"
#include "dross/type/error.h"
#include "dross/type/number.h"
#include "dross/type/string.h"
#include "dross/type/timestamp.h"
#include "dross/type/value.h"
#include "format/utf8.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace dross::cbor {

namespace {

enum class major_type : std::uint8_t {
    unsigned_integer = 0,
    negative_integer = 1,
    byte_string = 2,
    text_string = 3,
    array = 4,
    map = 5,
    tag = 6,
    simple = 7,
};

constexpr std::uint64_t kDateTimeStringTag = 0;
constexpr std::uint64_t kEpochTimeTag = 1;
constexpr std::uint64_t kPositiveBignumTag = 2;
constexpr std::uint64_t kNegativeBignumTag = 3;
constexpr std::uint64_t kDecimalFractionTag = 4;
// RFC 8746: an array of 8-bit unsigned integers, as a byte string.
constexpr std::uint64_t kUint8ArrayTag = 64;
// A map that was a JavaScript Map rather than an object.
constexpr std::uint64_t kMapTag = 259;
// Says that the item is CBOR, and changes nothing about it.
constexpr std::uint64_t kSelfDescribedTag = 55799;

constexpr std::uint8_t kFalse = 0xf4;
constexpr std::uint8_t kTrue = 0xf5;
constexpr std::uint8_t kNull = 0xf6;
constexpr std::uint8_t kHalfFloat = 0xf9;
constexpr std::uint8_t kSingleFloat = 0xfa;
constexpr std::uint8_t kDoubleFloat = 0xfb;
constexpr std::uint8_t kBreak = 0xff;

// What the reader takes at most.
constexpr int kMaximumDepth = 128;
constexpr std::size_t kMaximumDigits = 4096;
// 256^1701 is below 10^4097, so no more bytes are needed for 4096 digits.
constexpr std::size_t kMaximumBignumBytes = 1701;
constexpr std::size_t kMaximumAddedZeros = std::size_t{ 16 } * 1024 * 1024;

// Big integers are converted between bytes and decimal nine digits at a time.
constexpr std::uint64_t kLimbBase = 1000000000;
constexpr std::size_t kLimbDigits = 9;

// The first second of the year 0 and of the year 10000, from the epoch.
constexpr std::int64_t kFirstSecond = -62167219200;
constexpr std::int64_t kEndSecond = 253402300800;

std::string too_deep_message()
{
    return "arrays and maps are nested deeper than " + std::to_string(kMaximumDepth);
}

std::string too_many_digits_message(const std::string_view what)
{
    return std::string(what) + " has more than " + std::to_string(kMaximumDigits) + " digits";
}

std::string too_many_zeros_message()
{
    return "decimal fractions stand for more than " + std::to_string(kMaximumAddedZeros) + " zeros in all";
}

// Counts the zeros that the decimal fractions of one input add to their
// mantissas when they are written out, which the exponents keep out of the
// bytes. The writer and the reader count alike, so that one takes what the
// other does.
class added_zeros final {
public:
    // A mantissa with exponent zeros after it. Like add_fraction(), returns
    // false once there are more than kMaximumAddedZeros in all.
    [[nodiscard]] bool add_whole(const std::size_t exponent) noexcept
    {
        return add(exponent);
    }

    // A mantissa of digits digits that ends fraction_digits places after the
    // decimal point.
    [[nodiscard]] bool add_fraction(const std::size_t digits, const std::size_t fraction_digits) noexcept
    {
        return add((fraction_digits > digits) ? (fraction_digits - digits) : 0);
    }

private:
    [[nodiscard]] bool add(const std::size_t zeros) noexcept
    {
        _total += zeros;
        return _total <= kMaximumAddedZeros;
    }

    std::size_t _total{ 0 };
};

// One less than a positive decimal integer, given and returned as its
// digits.
std::string decrement(std::string digits)
{
    auto position = digits.rbegin();
    while (*position == '0') {
        *position = '9';
        ++position;
    }
    --*position;
    if ((digits.size() > 1) && (digits.front() == '0')) {
        digits.erase(0, 1);
    }
    return digits;
}

// The big-endian bytes of a non-negative decimal integer, with no leading
// zero byte.
std::vector<std::uint8_t> decimal_to_bytes(const std::string& digits)
{
    // Nine decimal digits at a time, most significant first.
    std::vector<std::uint32_t> limbs;
    const std::size_t head_length = ((digits.size() - 1) % kLimbDigits) + 1;
    for (std::size_t start = 0; start < digits.size(); start += (start == 0) ? head_length : kLimbDigits) {
        const std::size_t length = (start == 0) ? head_length : kLimbDigits;
        std::uint32_t limb = 0;
        std::from_chars(digits.data() + start, digits.data() + start + length, limb);
        limbs.push_back(limb);
    }
    std::vector<std::uint8_t> result;
    std::size_t first = 0;
    while (first < limbs.size()) {
        std::uint64_t remainder = 0;
        for (std::size_t i = first; i < limbs.size(); ++i) {
            const std::uint64_t current = (remainder * kLimbBase) + limbs[i];
            limbs[i] = static_cast<std::uint32_t>(current / 256);
            remainder = current % 256;
        }
        result.push_back(static_cast<std::uint8_t>(remainder));
        while ((first < limbs.size()) && (limbs[first] == 0)) {
            ++first;
        }
    }
    std::ranges::reverse(result);
    return result;
}

// The bits of the half-precision float equal to amount, when there is one.
std::optional<std::uint16_t> double_to_half(const double amount)
{
    // amount = scaled * 2^unit, where a half holds 11 bits of scaled and no
    // unit below 2^-24.
    int exponent = 0;
    std::frexp(amount, &exponent);
    const int unit = std::max(exponent - 11, -24);
    const double scaled = std::ldexp(std::abs(amount), -unit);
    if ((exponent > 16) || (scaled != std::floor(scaled))) {
        return std::nullopt;
    }
    const auto fraction = static_cast<unsigned int>(scaled);
    const unsigned int sign = std::signbit(amount) ? 0x8000U : 0U;
    // Below 1024 it is a subnormal half, or zero, with no exponent.
    const unsigned int magnitude = (fraction < 1024U) ? fraction : ((static_cast<unsigned int>(unit + 25) << 10U) | (fraction - 1024U));
    return static_cast<std::uint16_t>(sign | magnitude);
}

// The single-precision float equal to amount, when there is one.
std::optional<float> double_to_single(const double amount)
{
    if (std::abs(amount) > static_cast<double>(std::numeric_limits<float>::max())) {
        return std::nullopt;
    }
    const auto single = static_cast<float>(amount);
    return (static_cast<double>(single) == amount) ? std::optional{ single } : std::nullopt;
}

class writer final {
public:
    // NOLINTNEXTLINE(misc-no-recursion): nests no deeper than kMaximumDepth
    std::expected<void, error> write(const value& input, const int depth)
    {
        const auto* items = input.get_if<array>();
        const auto* entries = input.get_if<dictionary>();
        if ((items == nullptr) && (entries == nullptr)) {
            return write_scalar(input);
        }
        if (depth > kMaximumDepth) {
            return refuse(too_deep_message());
        }
        if (items != nullptr) {
            head(major_type::array, items->length());
            for (const auto& item : *items) {
                const auto written = write(item, depth + 1);
                if (! written) {
                    return written;
                }
            }
            return {};
        }
        head(major_type::map, entries->size());
        for (const auto& [key, entry] : *entries) {
            if (! is_valid_utf8(key)) {
                return refuse("a map key is not valid UTF-8");
            }
            write_text(key);
            const auto written = write(entry, depth + 1);
            if (! written) {
                return written;
            }
        }
        return {};
    }

    [[nodiscard]] data finish() const
    {
        return data{ _bytes };
    }

private:
    static std::unexpected<error> refuse(std::string detail)
    {
        return std::unexpected(error{ std::errc::operation_not_supported, std::move(detail) });
    }

    // A value other than an array or a dictionary.
    std::expected<void, error> write_scalar(const value& input)
    {
        if (! input) {
            _bytes.push_back(kNull);
        } else if (const auto* flag = input.get_if<boolean>()) {
            _bytes.push_back(flag->value() ? kTrue : kFalse);
        } else if (const auto* amount = input.get_if<number>()) {
            return write_number(*amount);
        } else if (const auto* text = input.get_if<string>()) {
            const auto characters = static_cast<std::string>(*text);
            if (! is_valid_utf8(characters)) {
                return refuse("a string is not valid UTF-8");
            }
            write_text(characters);
        } else if (const auto* bytes = input.get_if<data>()) {
            head(major_type::byte_string, bytes->size());
            if (const auto start = bytes->bytes()) {
                _bytes.insert(_bytes.end(), *start, *start + bytes->size());
            }
        } else if (const auto* moment = input.get_if<timestamp>()) {
            head(major_type::tag, kDateTimeStringTag);
            write_text(moment->format(timestamp::format_type::rfc3339));
        }
        return {};
    }

    // The initial byte and the argument that follows it, in the fewest bytes.
    void head(const major_type type, const std::uint64_t argument)
    {
        const auto initial = static_cast<std::uint8_t>(static_cast<std::uint8_t>(type) << 5U);
        unsigned length = 0;
        if (argument < 24) {
            _bytes.push_back(initial | static_cast<std::uint8_t>(argument));
            return;
        }
        if (argument <= 0xff) {
            _bytes.push_back(initial | 24U);
            length = 1;
        } else if (argument <= 0xffff) {
            _bytes.push_back(initial | 25U);
            length = 2;
        } else if (argument <= 0xffffffff) {
            _bytes.push_back(initial | 26U);
            length = 4;
        } else {
            _bytes.push_back(initial | 27U);
            length = 8;
        }
        append(argument, length);
    }

    // The low length bytes of bits, most significant first.
    void append(const std::uint64_t bits, const unsigned length)
    {
        for (unsigned byte = length; byte > 0; --byte) {
            _bytes.push_back(static_cast<std::uint8_t>(bits >> ((byte - 1U) * 8U)));
        }
    }

    void write_text(const std::string_view text)
    {
        head(major_type::text_string, text.size());
        _bytes.insert(_bytes.end(), text.begin(), text.end());
    }

    // An integer given as its sign and the digits of its magnitude.
    void write_integer(const bool negative, std::string magnitude)
    {
        // A negative integer n is written as -1 - n.
        const std::string argument = negative ? decrement(std::move(magnitude)) : std::move(magnitude);
        std::uint64_t small = 0;
        const auto [end, code] = std::from_chars(argument.data(), argument.data() + argument.size(), small);
        if ((code == std::errc{}) && (end == argument.data() + argument.size())) {
            head(negative ? major_type::negative_integer : major_type::unsigned_integer, small);
            return;
        }
        const std::vector<std::uint8_t> bytes = decimal_to_bytes(argument);
        head(major_type::tag, negative ? kNegativeBignumTag : kPositiveBignumTag);
        head(major_type::byte_string, bytes.size());
        _bytes.insert(_bytes.end(), bytes.begin(), bytes.end());
    }

    // Writes amount as the shortest of a half, single and double precision
    // float that holds the double nearest to it and that the reader makes
    // amount from. Returns false, having written nothing, when none does.
    bool write_float(const number& amount)
    {
        const auto nearest = static_cast<double>(amount);
        if (number{ nearest } != amount) {
            return false;
        }
        if (const auto half = double_to_half(nearest)) {
            _bytes.push_back(kHalfFloat);
            append(*half, 2);
            return true;
        }
        // The reader takes a single as the shortest text for a float, which
        // can stand for another double.
        if (const auto single = double_to_single(nearest); single && (number{ *single } == amount)) {
            _bytes.push_back(kSingleFloat);
            append(std::bit_cast<std::uint32_t>(*single), 4);
            return true;
        }
        _bytes.push_back(kDoubleFloat);
        append(std::bit_cast<std::uint64_t>(nearest), 8);
        return true;
    }

    // A decimal fraction: [exponent, mantissa], the value mantissa * 10^exponent.
    std::expected<void, error> write_decimal_fraction(const bool negative, std::string text)
    {
        const auto point = text.find('.');
        std::size_t fraction_digits = 0;
        if (point != std::string::npos) {
            fraction_digits = text.size() - point - 1;
            text.erase(point, 1);
        }
        const auto first = text.find_first_not_of('0');
        text = (first == std::string::npos) ? std::string{ "0" } : text.substr(first);
        // A whole number keeps its trailing zeros in the exponent: 1000 is
        // [3, 1]. A fraction has none, as number writes none.
        std::size_t trailing_zeros = 0;
        if ((fraction_digits == 0) && (text != "0")) {
            trailing_zeros = text.size() - text.find_last_not_of('0') - 1;
            text.erase(text.size() - trailing_zeros);
        }
        if ((fraction_digits > kMaximumDigits) || (text.size() + trailing_zeros > kMaximumDigits)) {
            return refuse(too_many_digits_message("a number"));
        }
        const bool within = (fraction_digits != 0) ? _zeros.add_fraction(text.size(), fraction_digits) : _zeros.add_whole(trailing_zeros);
        if (! within) {
            return refuse(too_many_zeros_message());
        }
        head(major_type::tag, kDecimalFractionTag);
        head(major_type::array, 2);
        write_integer(fraction_digits != 0, std::to_string((fraction_digits != 0) ? fraction_digits : trailing_zeros));
        write_integer(negative && (text != "0"), std::move(text));
        return {};
    }

    std::expected<void, error> write_number(const number& amount)
    {
        if (amount.is_nan()) {
            _bytes.insert(_bytes.end(), { kHalfFloat, 0x7e, 0x00 });
            return {};
        }
        if (amount.is_floating_point() && write_float(amount)) {
            return {};
        }
        // The text is an optional minus sign and digits, with a decimal point
        // when there is a fraction; it has no exponent.
        std::string text = static_cast<std::string>(amount);
        const bool negative = text.starts_with('-');
        if (negative) {
            text.erase(0, 1);
        }
        if (! amount.is_floating_point()) {
            if (text.size() > kMaximumDigits) {
                return refuse(too_many_digits_message("a number"));
            }
            write_integer(negative, std::move(text));
            return {};
        }
        return write_decimal_fraction(negative, std::move(text));
    }

    std::vector<std::uint8_t> _bytes;
    added_zeros _zeros;
};

// One more than a non-negative decimal integer, given and returned as its
// digits.
std::string increment(std::string digits)
{
    auto position = digits.rbegin();
    while ((position != digits.rend()) && (*position == '9')) {
        *position = '0';
        ++position;
    }
    if (position == digits.rend()) {
        digits.insert(digits.begin(), '1');
    } else {
        ++*position;
    }
    return digits;
}

// The decimal digits of a big-endian unsigned integer.
std::string bytes_to_decimal(const std::span<const std::uint8_t> bytes)
{
    // Nine decimal digits at a time, least significant first.
    std::vector<std::uint32_t> limbs;
    for (const std::uint8_t byte : bytes) {
        std::uint64_t carry = byte;
        for (auto& limb : limbs) {
            const std::uint64_t current = (static_cast<std::uint64_t>(limb) * 256) + carry;
            limb = static_cast<std::uint32_t>(current % kLimbBase);
            carry = current / kLimbBase;
        }
        if (carry != 0) {
            limbs.push_back(static_cast<std::uint32_t>(carry));
        }
    }
    if (limbs.empty()) {
        return "0";
    }
    std::string result = std::to_string(limbs.back());
    for (auto limb = std::next(limbs.rbegin()); limb != limbs.rend(); ++limb) {
        const std::string part = std::to_string(*limb);
        result.append(kLimbDigits - part.size(), '0');
        result += part;
    }
    return result;
}

// The value of a half-precision float, given as its 16 bits.
double half_to_double(const std::uint16_t bits)
{
    const unsigned wide = bits;
    const auto exponent = static_cast<int>((wide >> 10U) & 0x1FU);
    const auto fraction = static_cast<int>(wide & 0x3FFU);
    double magnitude = 0.0;
    if (exponent == 0) {
        magnitude = std::ldexp(fraction, -24);
    } else if (exponent == 31) {
        magnitude = (fraction == 0) ? std::numeric_limits<double>::infinity() : std::numeric_limits<double>::quiet_NaN();
    } else {
        magnitude = std::ldexp(fraction + 1024, exponent - 25);
    }
    return ((wide & 0x8000U) != 0) ? -magnitude : magnitude;
}

class reader final {
public:
    explicit reader(const std::span<const std::uint8_t> bytes)
        : _bytes{ bytes }
    {
    }

    std::expected<value, error> read_document()
    {
        auto result = read(1);
        if (result && (_position != _bytes.size())) {
            _start = _position;
            return fail("bytes follow the data item");
        }
        return result;
    }

private:
    struct item_head final {
        major_type type;
        std::uint8_t additional;
        std::uint64_t argument;
        // A string, array or map that goes on until a break.
        bool indefinite;
    };

    [[nodiscard]] std::unexpected<error> fail(const std::string& message) const
    {
        return std::unexpected(error{ std::errc::invalid_argument, "byte " + std::to_string(_start) + ": " + message });
    }

    [[nodiscard]] std::size_t remaining() const noexcept
    {
        return _bytes.size() - _position;
    }

    std::expected<item_head, error> read_head()
    {
        _start = _position;
        if (remaining() == 0) {
            return fail("the input ends inside a data item");
        }
        const std::uint8_t initial = _bytes[_position++];
        item_head head{ static_cast<major_type>(initial >> 5U), static_cast<std::uint8_t>(initial & 0x1FU), 0, false };
        if (head.additional < 24) {
            head.argument = head.additional;
            return head;
        }
        if (initial == kBreak) {
            return fail("a break ends nothing");
        }
        if ((head.additional == 31) && (head.type >= major_type::byte_string) && (head.type <= major_type::map)) {
            head.indefinite = true;
            return head;
        }
        if (head.additional > 27) {
            return fail("the additional information is reserved");
        }
        const std::size_t length = std::size_t{ 1 } << (head.additional - 24U);
        if (remaining() < length) {
            return fail("the input ends inside a data item");
        }
        for (std::size_t i = 0; i < length; ++i) {
            head.argument = (head.argument << 8U) | _bytes[_position++];
        }
        return head;
    }

    // Whether a break comes next, which is then read.
    bool take_break()
    {
        if ((remaining() == 0) || (_bytes[_position] != kBreak)) {
            return false;
        }
        ++_position;
        return true;
    }

    // Whether an array or map that has given count items goes on.
    bool goes_on(const item_head& head, const std::uint64_t count)
    {
        return head.indefinite ? ! take_break() : (count < head.argument);
    }

    // The bytes of a string of definite length, which the input must hold.
    std::expected<std::span<const std::uint8_t>, error> take_chunk(const item_head& head)
    {
        if (head.argument > remaining()) {
            return fail("a length goes past the end of the input");
        }
        const auto chunk = _bytes.subspan(_position, static_cast<std::size_t>(head.argument));
        _position += chunk.size();
        if ((head.type == major_type::text_string) && ! is_valid_utf8(as_text(chunk))) {
            return fail("a text string is not valid UTF-8");
        }
        return chunk;
    }

    // The bytes of the string of a head, which lie in the input, or in joined
    // for a string of indefinite length.
    std::expected<std::span<const std::uint8_t>, error> take_string(const item_head& head, std::vector<std::uint8_t>& joined)
    {
        if (! head.indefinite) {
            return take_chunk(head);
        }
        const std::size_t start = _start;
        joined.clear();
        while (! take_break()) {
            const auto chunk_head = read_head();
            if (! chunk_head) {
                return std::unexpected(chunk_head.error());
            }
            if ((chunk_head->type != head.type) || chunk_head->indefinite) {
                return fail("a string of indefinite length holds something else than strings of its kind");
            }
            const auto chunk = take_chunk(*chunk_head);
            if (! chunk) {
                return chunk;
            }
            joined.insert(joined.end(), chunk->begin(), chunk->end());
        }
        _start = start;
        return std::span<const std::uint8_t>{ joined };
    }

    // The bytes of the string that comes next, refused with message when the
    // item is not of type.
    std::expected<std::span<const std::uint8_t>, error> take_string_of(const major_type type, const char* const message, std::vector<std::uint8_t>& joined)
    {
        const auto head = read_head();
        if (! head) {
            return std::unexpected(head.error());
        }
        if (head->type != type) {
            return fail(message);
        }
        return take_string(*head, joined);
    }

    static std::string_view as_text(const std::span<const std::uint8_t> bytes)
    {
        return { reinterpret_cast<const char*>(bytes.data()), bytes.size() };
    }

    std::expected<value, error> read_byte_string(const item_head& head)
    {
        std::vector<std::uint8_t> joined;
        const auto bytes = take_string(head, joined);
        if (! bytes) {
            return std::unexpected(bytes.error());
        }
        return data{ bytes->data(), bytes->size() };
    }

    // The head of the item that a value is made from, past the tags that
    // change nothing about it.
    std::expected<item_head, error> read_value_head()
    {
        auto head = read_head();
        while (head && (head->type == major_type::tag) && (head->argument == kSelfDescribedTag)) {
            head = read_head();
        }
        if (head && (head->type == major_type::tag) && (head->argument == kMapTag)) {
            head = read_head();
            if (head && (head->type != major_type::map)) {
                return fail("tag 259 is not on a map");
            }
        }
        return head;
    }

    // NOLINTNEXTLINE(misc-no-recursion): nests no deeper than kMaximumDepth
    std::expected<value, error> read(const int depth)
    {
        const auto head = read_value_head();
        if (! head) {
            return std::unexpected(head.error());
        }
        if (((head->type == major_type::array) || (head->type == major_type::map)) && (depth > kMaximumDepth)) {
            return fail(too_deep_message());
        }
        switch (head->type) {
        case major_type::unsigned_integer:
        case major_type::negative_integer:
            return number{ integer_text(*head) };
        case major_type::byte_string:
            return read_byte_string(*head);
        case major_type::text_string: {
            std::vector<std::uint8_t> joined;
            const auto text = take_string(*head, joined);
            if (! text) {
                return std::unexpected(text.error());
            }
            return string{ std::string{ as_text(*text) } };
        }
        case major_type::array:
            return read_array(*head, depth);
        case major_type::map:
            return read_map(*head, depth);
        case major_type::tag:
            return read_tag(head->argument);
        case major_type::simple:
            return read_simple(*head);
        }
        return fail("unknown major type");
    }

    // NOLINTNEXTLINE(misc-no-recursion): nests no deeper than kMaximumDepth
    std::expected<value, error> read_array(const item_head& head, const int depth)
    {
        // Each item takes a byte at least, so a count beyond the bytes left
        // is refused before anything is made for it.
        if (head.argument > remaining()) {
            return fail("an array has more items than bytes left");
        }
        array items;
        for (std::uint64_t i = 0; goes_on(head, i); ++i) {
            auto item = read(depth + 1);
            if (! item) {
                return item;
            }
            items.append(std::move(*item));
        }
        return items;
    }

    // NOLINTNEXTLINE(misc-no-recursion): nests no deeper than kMaximumDepth
    std::expected<value, error> read_map(const item_head& head, const int depth)
    {
        if (head.argument > (remaining() / 2)) {
            return fail("a map has more entries than bytes left");
        }
        dictionary entries;
        for (std::uint64_t i = 0; goes_on(head, i); ++i) {
            std::vector<std::uint8_t> joined;
            const auto taken = take_string_of(major_type::text_string, "a map key is not a text string", joined);
            if (! taken) {
                return std::unexpected(taken.error());
            }
            const std::string key{ as_text(*taken) };
            if (entries.contains(key)) {
                return fail("a map key appears twice");
            }
            auto entry = read(depth + 1);
            if (! entry) {
                return entry;
            }
            entries[key] = std::move(*entry);
        }
        return entries;
    }

    std::expected<value, error> read_simple(const item_head& head)
    {
        switch (head.additional) {
        case 20:
            return boolean{ false };
        case 21:
            return boolean{ true };
        case 22:
        case 23:
            // Null, and undefined, which dross::value does not tell from it.
            return value{};
        case 25:
        case 26:
        case 27:
            return read_float(head);
        default:
            return fail("simple value " + std::to_string(head.argument) + " is not read");
        }
    }

    static bool is_float(const item_head& head)
    {
        return (head.type == major_type::simple) && (head.additional >= 25) && (head.additional <= 27);
    }

    // The value of a half, single or double precision float head.
    static double float_value(const item_head& head)
    {
        if (head.additional == 25) {
            return half_to_double(static_cast<std::uint16_t>(head.argument));
        }
        if (head.additional == 26) {
            return std::bit_cast<float>(static_cast<std::uint32_t>(head.argument));
        }
        return std::bit_cast<double>(head.argument);
    }

    std::expected<value, error> read_float(const item_head& head)
    {
        const double amount = float_value(head);
        if (std::isinf(amount)) {
            return fail("an infinity cannot be held");
        }
        if (std::isnan(amount)) {
            return number{ std::numeric_limits<double>::quiet_NaN() };
        }
        if (head.additional == 26) {
            // Written as the shortest text that gives the same float.
            return number{ static_cast<float>(amount) };
        }
        return number{ amount };
    }

    // The decimal text of an integer head, with a minus sign when negative.
    static std::string integer_text(const item_head& head)
    {
        std::string magnitude = std::to_string(head.argument);
        if (head.type == major_type::unsigned_integer) {
            return magnitude;
        }
        // A negative integer is written as -1 - n.
        return "-" + increment(magnitude);
    }

    // An integer, or with bignum also a bignum, as decimal text.
    std::expected<std::string, error> read_integer(const bool bignum)
    {
        const auto head = read_head();
        if (! head) {
            return std::unexpected(head.error());
        }
        if ((head->type == major_type::unsigned_integer) || (head->type == major_type::negative_integer)) {
            return integer_text(*head);
        }
        if (bignum && (head->type == major_type::tag) && ((head->argument == kPositiveBignumTag) || (head->argument == kNegativeBignumTag))) {
            return read_bignum(head->argument == kNegativeBignumTag);
        }
        return fail("an integer is expected");
    }

    std::expected<value, error> read_tag(const std::uint64_t tag)
    {
        switch (tag) {
        case kDateTimeStringTag:
            return read_date_time_string();
        case kEpochTimeTag:
            return read_epoch_time();
        case kPositiveBignumTag:
        case kNegativeBignumTag: {
            const auto digits = read_bignum(tag == kNegativeBignumTag);
            if (! digits) {
                return std::unexpected(digits.error());
            }
            return number{ *digits };
        }
        case kDecimalFractionTag:
            return read_decimal_fraction();
        case kUint8ArrayTag: {
            std::vector<std::uint8_t> joined;
            const auto bytes = take_string_of(major_type::byte_string, "tag 64 is not on a byte string", joined);
            if (! bytes) {
                return std::unexpected(bytes.error());
            }
            return data{ bytes->data(), bytes->size() };
        }
        default:
            return fail("tag " + std::to_string(tag) + " is not read");
        }
    }

    std::expected<value, error> read_date_time_string()
    {
        std::vector<std::uint8_t> joined;
        const auto text = take_string_of(major_type::text_string, "a date and time is not a text string", joined);
        if (! text) {
            return std::unexpected(text.error());
        }
        const auto moment = timestamp::from_string(std::string{ as_text(*text) });
        if (! moment) {
            return fail("a date and time string is not one a timestamp holds");
        }
        return *moment;
    }

    // The seconds and nanoseconds from the epoch of an integer or float head,
    // or nothing outside the years 0 to 9999.
    static std::optional<std::pair<std::int64_t, std::int64_t>> epoch_instant(const item_head& head)
    {
        if (head.type == major_type::unsigned_integer) {
            if (head.argument >= static_cast<std::uint64_t>(kEndSecond)) {
                return std::nullopt;
            }
            return std::pair{ static_cast<std::int64_t>(head.argument), std::int64_t{ 0 } };
        }
        if (head.type == major_type::negative_integer) {
            if (head.argument >= static_cast<std::uint64_t>(-kFirstSecond)) {
                return std::nullopt;
            }
            return std::pair{ -1 - static_cast<std::int64_t>(head.argument), std::int64_t{ 0 } };
        }
        const double amount = float_value(head);
        // Also false for NaN.
        const bool in_range = (amount >= static_cast<double>(kFirstSecond)) && (amount < static_cast<double>(kEndSecond));
        if (! in_range) {
            return std::nullopt;
        }
        const double whole = std::floor(amount);
        auto seconds = static_cast<std::int64_t>(whole);
        std::int64_t nanoseconds = std::llround((amount - whole) * 1e9);
        if (nanoseconds == 1000000000) {
            ++seconds;
            nanoseconds = 0;
        }
        if (seconds >= kEndSecond) {
            return std::nullopt;
        }
        return std::pair{ seconds, nanoseconds };
    }

    static std::optional<timestamp> timestamp_at(const std::int64_t seconds, const std::int64_t nanoseconds)
    {
        const auto epoch = timestamp::from_components(1970, 1, 1);
        if (! epoch) {
            return std::nullopt;
        }
        const auto moment = epoch->add(std::chrono::seconds{ seconds });
        if (! moment) {
            return std::nullopt;
        }
        if (nanoseconds == 0) {
            return moment;
        }
        // A UTC timestamp formats as ...:SSZ; the fraction goes before the Z.
        std::string text = moment->format(timestamp::format_type::rfc3339);
        std::string fraction = std::to_string(nanoseconds);
        fraction.insert(0, 9 - fraction.size(), '0');
        text.insert(text.size() - 1, "." + fraction);
        return timestamp::from_string(text);
    }

    std::expected<value, error> read_epoch_time()
    {
        const auto head = read_head();
        if (! head) {
            return std::unexpected(head.error());
        }
        const bool integer = (head->type == major_type::unsigned_integer) || (head->type == major_type::negative_integer);
        if (! integer && ! is_float(*head)) {
            return fail("an epoch time is not a number");
        }
        const auto instant = epoch_instant(*head);
        const auto moment = instant ? timestamp_at(instant->first, instant->second) : std::nullopt;
        if (! moment) {
            return fail("an epoch time is outside the years 0 to 9999");
        }
        return *moment;
    }

    // The digits of a bignum, with a minus sign when negative.
    std::expected<std::string, error> read_bignum(const bool negative)
    {
        std::vector<std::uint8_t> joined;
        const auto bytes = take_string_of(major_type::byte_string, "a bignum is not a byte string", joined);
        if (! bytes) {
            return std::unexpected(bytes.error());
        }
        if (bytes->size() > kMaximumBignumBytes) {
            return fail(too_many_digits_message("a bignum"));
        }
        std::string digits = bytes_to_decimal(*bytes);
        if (negative) {
            // A negative bignum holds -1 - n.
            digits = increment(std::move(digits));
        }
        if (digits.size() > kMaximumDigits) {
            return fail(too_many_digits_message("a bignum"));
        }
        return negative ? "-" + digits : digits;
    }

    std::expected<value, error> read_decimal_fraction()
    {
        const auto head = read_head();
        if (! head) {
            return std::unexpected(head.error());
        }
        if ((head->type != major_type::array) || (! head->indefinite && (head->argument != 2))) {
            return fail("a decimal fraction is not an array of two items");
        }
        const auto exponent_text = read_integer(false);
        if (! exponent_text) {
            return std::unexpected(exponent_text.error());
        }
        const auto mantissa = read_integer(true);
        if (! mantissa) {
            return std::unexpected(mantissa.error());
        }
        if (head->indefinite && ! take_break()) {
            return fail("a decimal fraction is not an array of two items");
        }
        std::int64_t exponent = 0;
        const auto [end, code] = std::from_chars(exponent_text->data(), exponent_text->data() + exponent_text->size(), exponent);
        const auto limit = static_cast<std::int64_t>(kMaximumDigits);
        if ((code != std::errc{}) || (end != exponent_text->data() + exponent_text->size()) || (exponent > limit) || (exponent < -limit)) {
            return fail(too_many_digits_message("a decimal fraction"));
        }
        return decimal_fraction(*mantissa, exponent);
    }

    // The number mantissa * 10^exponent, for an exponent within
    // kMaximumDigits either way.
    std::expected<value, error> decimal_fraction(const std::string& mantissa, const std::int64_t exponent)
    {
        const bool negative = mantissa.starts_with('-');
        const std::string digits = negative ? mantissa.substr(1) : mantissa;
        if (digits == "0") {
            return number{ "0.0" };
        }
        // The text has a decimal point, so that the number is floating point.
        std::string text;
        if (exponent >= 0) {
            if ((digits.size() + static_cast<std::size_t>(exponent)) > kMaximumDigits) {
                return fail(too_many_digits_message("a decimal fraction"));
            }
            if (! _zeros.add_whole(static_cast<std::size_t>(exponent))) {
                return fail(too_many_zeros_message());
            }
            text = digits + std::string(static_cast<std::size_t>(exponent), '0') + ".0";
        } else {
            const auto fraction_digits = static_cast<std::size_t>(-exponent);
            if (! _zeros.add_fraction(digits.size(), fraction_digits)) {
                return fail(too_many_zeros_message());
            }
            if (digits.size() > fraction_digits) {
                text = digits.substr(0, digits.size() - fraction_digits) + "." + digits.substr(digits.size() - fraction_digits);
            } else {
                text = "0." + std::string(fraction_digits - digits.size(), '0') + digits;
            }
        }
        if (negative) {
            text.insert(0, 1, '-');
        }
        return number{ text };
    }

    std::span<const std::uint8_t> _bytes;
    std::size_t _position{ 0 };
    // Where the data item being read starts, for the error.
    std::size_t _start{ 0 };
    added_zeros _zeros;
};

}  // namespace

std::expected<data, error> serialize(const value& input)
{
    writer output;
    const auto written = output.write(input, 1);
    if (! written) {
        return std::unexpected(written.error());
    }
    return output.finish();
}

std::expected<value, error> deserialize(const data& input)
{
    const auto start = input.bytes();
    reader source{ start ? std::span{ *start, input.size() } : std::span<const std::uint8_t>{} };
    return source.read_document();
}

}  // namespace dross::cbor
