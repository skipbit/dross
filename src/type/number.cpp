#include "dross/type/number.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace dross {

namespace {
// Whether every character of str in [from, to) is a decimal digit.
bool is_digits(const std::string& str, size_t from, size_t to)
{
    for (size_t i = from; i < to; ++i) {
        if ((str[i] < '0') || (str[i] > '9')) {
            return false;
        }
    }
    return true;
}

// Whether str in [start, end) is digits with at most one dot and is not a
// lone dot.
bool is_valid_mantissa(const std::string& str, size_t start, size_t end)
{
    const size_t dot = str.find('.', start);
    if ((dot == std::string::npos) || (dot >= end)) {
        return is_digits(str, start, end);
    }
    if ((end - start) == 1) {
        return false;
    }
    return is_digits(str, start, dot) && is_digits(str, dot + 1, end);
}

// Whether str after the 'e' at exp_pos is an optional sign and digits.
bool is_valid_exponent(const std::string& str, size_t exp_pos)
{
    size_t start = exp_pos + 1;
    if ((start < str.length()) && ((str[start] == '-') || (str[start] == '+'))) {
        ++start;
    }
    return (start < str.length()) && is_digits(str, start, str.length());
}

// Check if string represents a valid number (integer, decimal, or scientific notation)
bool is_valid_number(const std::string& str)
{
    const size_t start = ((! str.empty()) && ((str[0] == '-') || (str[0] == '+'))) ? 1 : 0;
    if (start >= str.length()) {
        return false;
    }

    const size_t exp_pos = str.find_first_of("eE", start);
    if (exp_pos == std::string::npos) {
        return is_valid_mantissa(str, start, str.length());
    }

    // For scientific notation, mantissa cannot be empty
    return (exp_pos > start) && is_valid_mantissa(str, start, exp_pos) && is_valid_exponent(str, exp_pos);
}

// The most digits an exponent may expand a number to, unless the number was
// written with more digits than that. Beyond it the value is NaN, so a short
// input cannot ask for an arbitrarily long string.
constexpr std::size_t kMaxExpandedDigits = 4096;

// A number as digits * 10^exponent. The digits have no zero at either end and
// are empty for zero, which is not negative.
struct scaled_digits {
    std::string digits;
    std::int32_t exponent = 0;
    bool negative = false;
};

// The value of an exponent, as the digits after the 'e' with an optional sign,
// or nullopt when it has more than 9 digits and so cannot stay within
// kMaxExpandedDigits.
std::optional<std::int64_t> read_exponent(const std::string_view text)
{
    const bool negative = text.starts_with('-');
    std::string_view digits = text.substr((negative || text.starts_with('+')) ? 1 : 0);
    digits.remove_prefix(std::min(digits.find_first_not_of('0'), digits.size()));
    if (digits.size() > 9) {
        return std::nullopt;
    }
    std::int64_t amount = 0;
    std::from_chars(digits.data(), digits.data() + digits.size(), amount);
    return negative ? -amount : amount;
}

// Whether digits * 10^exponent has more digits, written without an exponent,
// than both kMaxExpandedDigits and written_digits.
bool is_too_long(const std::size_t digit_count, const std::int64_t exponent, const std::size_t written_digits)
{
    const auto count = static_cast<std::int64_t>(digit_count);
    const std::int64_t integer_digits = count + exponent;
    const std::int64_t total = (integer_digits <= 0) ? (1 - exponent) : std::max(integer_digits, count);
    return total > static_cast<std::int64_t>(std::max(kMaxExpandedDigits, written_digits));
}

/**
 * @brief Read a number string.
 *
 * Gives nullopt for a string that is not a number, and for one whose exponent
 * expands it beyond both kMaxExpandedDigits and the digits that were written.
 */
std::optional<scaled_digits> read_scaled_digits(const std::string& str)
{
    if (! is_valid_number(str)) {
        return std::nullopt;
    }

    const std::size_t start = ((str[0] == '-') || (str[0] == '+')) ? 1 : 0;
    const std::size_t end = std::min(str.find_first_of("eE"), str.size());

    scaled_digits result{ .digits = str.substr(start, end - start), .exponent = 0, .negative = (str[0] == '-') };
    std::int64_t exponent = 0;
    if (const std::size_t dot = result.digits.find('.'); dot != std::string::npos) {
        result.digits.erase(dot, 1);
        exponent = static_cast<std::int64_t>(dot) - static_cast<std::int64_t>(result.digits.size());
    }
    const std::size_t written_digits = result.digits.size();
    result.digits.erase(0, std::min(result.digits.find_first_not_of('0'), written_digits));
    if (result.digits.empty()) {
        return scaled_digits{};
    }

    if (end < str.size()) {
        const auto written = read_exponent(std::string_view{ str }.substr(end + 1));
        if (! written || is_too_long(result.digits.size(), exponent + *written, written_digits)) {
            return std::nullopt;
        }
        exponent += *written;
    }

    const std::size_t kept = result.digits.find_last_not_of('0') + 1;
    exponent += static_cast<std::int64_t>(result.digits.size() - kept);
    result.digits.resize(kept);
    if (! std::in_range<std::int32_t>(exponent)) {
        return std::nullopt;
    }
    result.exponent = static_cast<std::int32_t>(exponent);
    return result;
}

// Drops leading zeros of the integer part and trailing zeros of the fraction
// of unsigned decimal text, and supplies "0" for an empty integer part.
std::string canonical_text(const std::string& str)
{
    const size_t dot = str.find('.');
    std::string integer = str.substr(0, dot);
    std::string fraction = (dot == std::string::npos) ? "" : str.substr(dot + 1);

    integer.erase(0, std::min(integer.find_first_not_of('0'), integer.length()));
    if (integer.empty()) {
        integer = "0";
    }
    const size_t last = fraction.find_last_not_of('0');
    fraction.erase((last == std::string::npos) ? 0 : (last + 1));

    if (! fraction.empty()) {
        integer += '.';
        integer += fraction;
    }
    return integer;
}

// Compare two number strings (handles both integers and decimals).
// Both arguments are canonical, non-NaN text. Allocation-free.
int compare_numbers(std::string_view a, std::string_view b)
{
    const bool a_neg = (a[0] == '-');
    const bool b_neg = (b[0] == '-');

    if (a_neg != b_neg) {
        return a_neg ? -1 : 1;
    }

    if (a_neg) {
        a.remove_prefix(1);
        b.remove_prefix(1);
    }

    const size_t a_dot = std::min(a.find('.'), a.size());
    const size_t b_dot = std::min(b.find('.'), b.size());
    const std::string_view a_int = a.substr(0, a_dot);
    const std::string_view b_int = b.substr(0, b_dot);

    // More integer digits means a larger magnitude; the fraction has no trailing zeros,
    // so a fraction that is a prefix of the other is the smaller one.
    int cmp = 0;
    if (a_int.size() != b_int.size()) {
        cmp = (a_int.size() < b_int.size()) ? -1 : 1;
    } else if (const int c = a_int.compare(b_int); c != 0) {
        cmp = (c < 0) ? -1 : 1;
    } else if (const int c = a.substr(a_dot).compare(b.substr(b_dot)); c != 0) {
        cmp = (c < 0) ? -1 : 1;
    }

    return a_neg ? -cmp : cmp;
}

// Parse canonical number text into integer and fractional parts
struct number_parts {
    bool negative;
    std::string integer;
    std::string fractional;

    explicit number_parts(const std::string& num)
        : negative(num[0] == '-')
    {
        const std::string abs_num = negative ? num.substr(1) : num;

        const size_t dot_pos = abs_num.find('.');
        if (dot_pos == std::string::npos) {
            integer = abs_num;
            fractional = "";
        } else {
            integer = abs_num.substr(0, dot_pos);
            fractional = abs_num.substr(dot_pos + 1);
        }
    }
};

// Add two positive number strings (supports decimals)
std::string add_positive_numbers(const std::string& a, const std::string& b)
{
    number_parts pa(a);
    number_parts pb(b);

    // Make fractional parts same length
    const size_t max_frac = std::max(pa.fractional.length(), pb.fractional.length());
    pa.fractional.resize(max_frac, '0');
    pb.fractional.resize(max_frac, '0');

    // Add fractional parts
    std::string result_frac;
    int carry = 0;
    for (int i = (static_cast<int>(max_frac) - 1); i >= 0; i--) {
        const int sum = (carry + (pa.fractional[i] - '0') + (pb.fractional[i] - '0'));
        carry = sum / 10;
        result_frac.insert(result_frac.begin(), char('0' + sum % 10));
    }

    // Add integer parts
    std::string result_int;
    int i = (static_cast<int>(pa.integer.length()) - 1);
    int j = (static_cast<int>(pb.integer.length()) - 1);

    while ((i >= 0) || (j >= 0) || (carry > 0)) {
        int sum = carry;
        if (i >= 0) {
            sum += pa.integer[i--] - '0';
        }
        if (j >= 0) {
            sum += pb.integer[j--] - '0';
        }

        carry = sum / 10;
        result_int.insert(result_int.begin(), char('0' + sum % 10));
    }

    // Combine result
    std::string result = result_int;
    if (! result_frac.empty()) {
        // Remove trailing zeros from fractional part
        while ((! result_frac.empty()) && (result_frac.back() == '0')) {
            result_frac.pop_back();
        }
        if (! result_frac.empty()) {
            result += "." + result_frac;
        }
    }

    return canonical_text(result);
}

// Subtract two positive number strings (a >= b, supports decimals)
std::string subtract_positive_numbers(const std::string& a, const std::string& b)
{
    number_parts pa(a);
    number_parts pb(b);

    // Make fractional parts same length
    const size_t max_frac = std::max(pa.fractional.length(), pb.fractional.length());
    pa.fractional.resize(max_frac, '0');
    pb.fractional.resize(max_frac, '0');

    // Subtract fractional parts
    std::string result_frac;
    int borrow = 0;
    for (int i = (static_cast<int>(max_frac) - 1); i >= 0; i--) {
        int diff = ((pa.fractional[i] - '0') - (pb.fractional[i] - '0') - borrow);
        if (diff < 0) {
            diff += 10;
            borrow = 1;
        } else {
            borrow = 0;
        }
        result_frac.insert(result_frac.begin(), char('0' + diff));
    }

    // Subtract integer parts
    std::string result_int;
    int i = (static_cast<int>(pa.integer.length()) - 1);
    int j = (static_cast<int>(pb.integer.length()) - 1);

    while (i >= 0) {
        int diff = ((pa.integer[i] - '0') - borrow);
        if (j >= 0) {
            diff -= (pb.integer[j--] - '0');
        }

        if (diff < 0) {
            diff += 10;
            borrow = 1;
        } else {
            borrow = 0;
        }

        result_int.insert(result_int.begin(), char('0' + diff));
        i--;
    }

    // Combine result
    std::string result = result_int;
    if (! result_frac.empty()) {
        // Remove trailing zeros from fractional part
        while ((! result_frac.empty()) && (result_frac.back() == '0')) {
            result_frac.pop_back();
        }
        if (! result_frac.empty()) {
            result += "." + result_frac;
        }
    }

    return canonical_text(result);
}

// Multiply two positive number strings (supports decimals)
std::string multiply_positive_numbers(const std::string& a, const std::string& b)
{
    const number_parts pa(a);
    const number_parts pb(b);

    // Convert to pure integers by combining integer and fractional parts
    std::string num_a = pa.integer + pa.fractional;
    std::string num_b = pb.integer + pb.fractional;
    const int total_decimal_places = static_cast<int>(pa.fractional.length() + pb.fractional.length());

    // Multiply as integers
    if (num_a == "0" || num_b == "0") {
        return "0";
    }

    std::string result(num_a.length() + num_b.length(), '0');

    for (int i = (static_cast<int>(num_a.length()) - 1); i >= 0; i--) {
        for (int j = (static_cast<int>(num_b.length()) - 1); j >= 0; j--) {
            const int mul = ((num_a[i] - '0') * (num_b[j] - '0'));
            const int p1 = (i + j);
            const int p2 = (i + j + 1);
            const int sum = (mul + (result[p2] - '0'));

            result[p2] = char('0' + sum % 10);
            result[p1] = static_cast<char>(result[p1] + (sum / 10));
        }
    }

    // Remove leading zeros
    size_t start = 0;
    while ((start < (result.length() - 1)) && (result[start] == '0')) {
        start++;
    }
    result = result.substr(start);

    // Insert decimal point
    if (total_decimal_places > 0) {
        if (result.length() <= static_cast<size_t>(total_decimal_places)) {
            // Need to pad with leading zeros
            result.insert(0, static_cast<size_t>(total_decimal_places) - result.length() + 1, '0');
        }

        const size_t decimal_pos = (result.length() - static_cast<size_t>(total_decimal_places));
        if (decimal_pos == 0) {
            result.insert(0, "0.");
        } else {
            result = result.substr(0, decimal_pos) + "." + result.substr(decimal_pos);
        }
    }

    return canonical_text(result);
}

// Divides canonical integer digits by 2 or 5, which must divide them exactly.
std::string divide_exactly(const std::string& digits, int divisor)
{
    std::string result;
    int carry = 0;
    for (const char c : digits) {
        const int current = (carry * 10) + (c - '0');
        result += static_cast<char>('0' + (current / divisor));
        carry = current % divisor;
    }
    result.erase(0, std::min(result.find_first_not_of('0'), result.length() - 1));
    return result;
}

// Whether integer digits are a multiple of a canonical integer divisor.
bool is_multiple_of(const std::string& digits, const std::string& divisor)
{
    std::string remainder = "0";
    for (const char digit : digits) {
        if (remainder == "0") {
            remainder.assign(1, digit);
        } else {
            remainder += digit;
        }
        while (compare_numbers(remainder, divisor) >= 0) {
            remainder = subtract_positive_numbers(remainder, divisor);
        }
    }
    return remainder == "0";
}

// Significant digits a quotient that does not terminate, or whose exact form
// exceeds kMaxExpandedDigits, keeps, as IEEE decimal128 does; the digits
// after them are truncated.
constexpr std::size_t kQuotientSignificantDigits = 34;

// Removes the leading zeros of integer digits, keeping at least one digit.
std::string strip_leading_zeros(std::string digits)
{
    while ((digits.length() > 1) && (digits[0] == '0')) {
        digits.erase(0, 1);
    }
    return digits;
}

// One step of long division: divides remainder by divisor in place and
// returns the quotient digit.
int divide_step(std::string& remainder, const std::string& divisor)
{
    int count = 0;
    while (compare_numbers(remainder, divisor) >= 0) {
        remainder = subtract_positive_numbers(remainder, divisor);
        count++;
    }
    return count;
}

// The fraction digits of the exact quotient of integer digits, or nullopt
// when it does not terminate or the integer part of quotient_length digits
// with it exceeds kMaxExpandedDigits. It terminates when the divisor without
// its factors 2 and 5 divides the dividend, and then needs as many fraction
// digits as the larger of their exponents. The divisor is canonical integer
// digits other than 0.
std::optional<std::size_t> terminating_fraction_digits(const std::string& dividend, const std::string& divisor, std::size_t quotient_length)
{
    std::string rest = divisor;
    std::size_t twos = 0;
    std::size_t fives = 0;
    while (((rest.back() - '0') % 2) == 0) {
        rest = divide_exactly(rest, 2);
        ++twos;
    }
    while ((rest.back() == '0') || (rest.back() == '5')) {
        rest = divide_exactly(rest, 5);
        ++fives;
    }
    const std::size_t fraction_digits = std::max(twos, fives);
    if (((quotient_length + fraction_digits) > kMaxExpandedDigits) || (! is_multiple_of(dividend, rest))) {
        return std::nullopt;
    }
    return fraction_digits;
}

// Truncates the fraction of a quotient that does not terminate to
// significant_digits significant digits; zeros before the first non-zero
// digit are not significant.
void keep_significant_digits(const std::string& quotient, std::string& decimal_part, std::size_t significant_digits)
{
    const std::size_t integer_significant = (quotient == "0") ? 0 : quotient.length();
    const std::size_t leading_zeros = (quotient == "0") ? std::min(decimal_part.find_first_not_of('0'), decimal_part.length()) : 0;
    const std::size_t keep = (integer_significant >= significant_digits) ? 0 : (leading_zeros + significant_digits - integer_significant);
    decimal_part.resize(std::min(keep, decimal_part.length()));
}

// Joins integer and fraction digits, dropping the fraction's trailing zeros.
std::string join_quotient(const std::string& quotient, std::string decimal_part)
{
    while ((! decimal_part.empty()) && (decimal_part.back() == '0')) {
        decimal_part.pop_back();
    }
    std::string result = quotient;
    if (! decimal_part.empty()) {
        result += '.';
        result += decimal_part;
    }
    return result;
}

// Divide two positive number strings (supports decimals). A quotient that
// terminates within kMaxExpandedDigits digits is exact. Any other keeps
// significant_digits significant digits, and 0 gives integer division.
// b is not zero.
std::string divide_positive_numbers(const std::string& a, const std::string& b, std::size_t significant_digits = kQuotientSignificantDigits)
{
    number_parts pa(a);
    number_parts pb(b);

    // Scaling both operands by the same power of ten leaves the quotient
    // unchanged, so padding the shorter fraction removes the need to move
    // the point afterwards.
    const size_t scale = std::max(pa.fractional.length(), pb.fractional.length());
    pa.fractional.resize(scale, '0');
    pb.fractional.resize(scale, '0');

    const std::string dividend = pa.integer + pa.fractional;
    const std::string divisor = strip_leading_zeros(pb.integer + pb.fractional);
    std::string quotient = "0";
    std::string remainder = "0";
    for (const char digit : dividend) {
        remainder += digit;
        remainder = strip_leading_zeros(remainder);
        quotient += std::to_string(divide_step(remainder, divisor));
    }
    quotient = strip_leading_zeros(quotient);

    std::optional<std::size_t> fraction_digits;
    if (remainder == "0") {
        fraction_digits = 0;
    } else if (significant_digits > 0) {
        fraction_digits = terminating_fraction_digits(dividend, divisor, quotient.length());
    }

    const bool terminates = fraction_digits.has_value();
    const std::size_t fraction_limit = fraction_digits.value_or(0);
    std::string decimal_part;
    std::size_t significant = (quotient == "0") ? 0 : quotient.length();
    while ((remainder != "0") && (terminates ? (decimal_part.length() < fraction_limit) : (significant < significant_digits))) {
        remainder += "0";
        const int count = divide_step(remainder, divisor);
        decimal_part += std::to_string(count);
        if ((significant > 0) || (count != 0)) {
            significant++;
        }
    }

    if (remainder != "0") {
        keep_significant_digits(quotient, decimal_part, significant_digits);
    }

    return canonical_text(join_quotient(quotient, decimal_part));
}

// Modulo operation for positive numbers (a % b = a - floor(a/b) * b).
// b is not zero.
std::string modulo_positive_numbers(const std::string& a, const std::string& b)
{
    // For modulo, we need integer division (floor division)
    std::string quotient = divide_positive_numbers(a, b, 0);  // Integer division

    // Handle case where quotient might have decimal (shouldn't happen with precision 0, but safety check)
    const size_t dot_pos = quotient.find('.');
    if (dot_pos != std::string::npos) {
        quotient = quotient.substr(0, dot_pos);  // Take only integer part
    }

    // Calculate b * quotient
    const std::string product = multiply_positive_numbers(b, quotient);

    // Calculate a - (b * quotient)
    const std::string result = subtract_positive_numbers(a, product);

    return canonical_text(result);
}

// Sum of two numbers given as absolute values and signs.
std::string signed_sum(const std::string& a_abs, bool a_neg, const std::string& b_abs, bool b_neg)
{
    if (a_neg == b_neg) {
        const std::string result = add_positive_numbers(a_abs, b_abs);
        return a_neg ? "-" + result : result;
    }
    const int cmp = compare_numbers(a_abs, b_abs);
    if (cmp == 0) {
        return "0";
    }
    if (cmp > 0) {
        const std::string result = subtract_positive_numbers(a_abs, b_abs);
        return a_neg ? "-" + result : result;
    }
    const std::string result = subtract_positive_numbers(b_abs, a_abs);
    return b_neg ? "-" + result : result;
}

// Perform string-based arithmetic on canonical text. There is no result for a
// zero divisor, a modulo of a fraction or an unknown operator.
std::optional<std::string> perform_arithmetic(const std::string& na, const std::string& nb, char operation)
{
    const bool a_neg = (na[0] == '-');
    const bool b_neg = (nb[0] == '-');

    const std::string a_abs = a_neg ? na.substr(1) : na;
    const std::string b_abs = b_neg ? nb.substr(1) : nb;

    switch (operation) {
    case '+':
        return signed_sum(a_abs, a_neg, b_abs, b_neg);
    case '-':
        return signed_sum(a_abs, a_neg, b_abs, ! b_neg);
    case '*': {
        const std::string result = multiply_positive_numbers(a_abs, b_abs);
        if (result == "0") {
            return "0";
        }
        return (a_neg != b_neg) ? "-" + result : result;
    }
    case '/': {
        if (nb == "0") {
            return std::nullopt;
        }
        const std::string result = divide_positive_numbers(a_abs, b_abs);
        return (a_neg != b_neg) ? "-" + result : result;
    }
    case '%': {
        // Both are in canonical form, so a decimal point means a fraction.
        if ((nb == "0") || (na.find('.') != std::string::npos) || (nb.find('.') != std::string::npos)) {
            return std::nullopt;
        }
        const std::string result = modulo_positive_numbers(a_abs, b_abs);
        // For modulo, result has same sign as dividend (a)
        return a_neg ? "-" + result : result;
    }
    default:
        return std::nullopt;
    }
}

// The number of digits before the decimal point of digits * 10^exponent, which
// is zero or less for a number below 1.
std::int64_t integer_digit_count(const std::string_view digits, const std::int32_t exponent) noexcept
{
    return static_cast<std::int64_t>(digits.size()) + exponent;
}

// A number without an exponent. Empty digits are zero.
std::string plain_text(const bool negative, const std::string_view digits, const std::int32_t exponent)
{
    if (digits.empty()) {
        return "0";
    }
    const std::int64_t integer_digits = integer_digit_count(digits, exponent);
    std::string result = negative ? "-" : "";
    if (exponent >= 0) {
        result.reserve(static_cast<std::size_t>(integer_digits) + 1);
        result += digits;
        result.append(static_cast<std::size_t>(exponent), '0');
    } else if (integer_digits > 0) {
        result.reserve(digits.size() + 2);
        result += digits.substr(0, static_cast<std::size_t>(integer_digits));
        result += '.';
        result += digits.substr(static_cast<std::size_t>(integer_digits));
    } else {
        result.reserve(static_cast<std::size_t>(-std::int64_t{ exponent }) + 3);
        result += "0.";
        result.append(static_cast<std::size_t>(-integer_digits), '0');
        result += digits;
    }
    return result;
}

// Compares digits * 10^exponent. The digits have no zero at either end and are
// empty for zero. Allocation-free.
std::weak_ordering compare_magnitudes(const std::string_view a, const std::int32_t a_exponent, const std::string_view b, const std::int32_t b_exponent) noexcept
{
    if (a.empty() || b.empty()) {
        return a.size() <=> b.size();
    }
    // More digits before the decimal point means a larger magnitude.
    const std::int64_t a_integer_digits = integer_digit_count(a, a_exponent);
    const std::int64_t b_integer_digits = integer_digit_count(b, b_exponent);
    if (a_integer_digits != b_integer_digits) {
        return a_integer_digits <=> b_integer_digits;
    }
    return a <=> b;
}

bool is_written_as_floating_point(const std::string& text)
{
    return text.find_first_of(".eE") != std::string::npos;
}
}  // namespace

number::number() = default;

number::number(const number& other) = default;

number::number(number&& other) noexcept = default;

number::number(const char* s)
    : number(std::string(s))
{
}

number::number(const std::string& s)
    : _store(read(s, is_written_as_floating_point(s)))
{
}

number::number(storage store) noexcept
    : _store(std::move(store))
{
}

number::number(const std::string& text, bool floating_point)
    : _store(read(text, floating_point))
{
}

number::~number() = default;

number::storage number::read(const std::string& text, bool floating_point)
{
    const auto parts = read_scaled_digits(text);
    return parts ? storage(parts->digits, parts->exponent, parts->negative, floating_point) : storage::nan();
}

bool number::is_nan() const
{
    return _store.is_nan();
}

bool number::is_integer() const
{
    return (! is_nan()) && (_store.exponent() >= 0);
}

bool number::is_floating_point() const
{
    return _store.is_floating_point();
}

bool number::equals(const number& other) const
{
    return (compare(other) == std::weak_ordering::equivalent);
}

std::weak_ordering number::compare(const number& other) const noexcept
{
    // NaN is one value, below every number.
    if (other.is_nan()) {
        return is_nan() ? std::weak_ordering::equivalent : std::weak_ordering::greater;
    }
    if (is_nan()) {
        return std::weak_ordering::less;
    }
    if (_store.is_negative() != other._store.is_negative()) {
        return _store.is_negative() ? std::weak_ordering::less : std::weak_ordering::greater;
    }

    storage::digit_buffer buffer{};
    storage::digit_buffer other_buffer{};
    const auto magnitude = compare_magnitudes(_store.digits(buffer), _store.exponent(), other._store.digits(other_buffer), other._store.exponent());
    return _store.is_negative() ? (0 <=> magnitude) : magnitude;
}

bool number::operator==(const number& other) const
{
    return equals(other);
}

bool number::operator!=(const number& other) const
{
    return (! equals(other));
}

std::weak_ordering number::operator<=>(const number& other) const noexcept
{
    return compare(other);
}

number& number::operator=(const number& other) = default;

number& number::operator=(number&& other) noexcept = default;

number& number::operator=(const char* s)
{
    *this = number(s);
    return *this;
}

number& number::operator=(const std::string& s)
{
    *this = number(s);
    return *this;
}

// Every digit, without an exponent. This is not NaN.
std::string number::text() const
{
    storage::digit_buffer buffer{};
    return plain_text(_store.is_negative(), _store.digits(buffer), _store.exponent());
}

number::operator std::string() const
{
    return is_nan() ? "NaN" : text();
}

number::operator int() const
{
    // Clamp to int range to prevent overflow
    constexpr auto kLowest = static_cast<double>(std::numeric_limits<int>::min());
    constexpr auto kHighest = static_cast<double>(std::numeric_limits<int>::max());
    return static_cast<int>(std::clamp(std::round(static_cast<double>(*this)), kLowest, kHighest));
}

number::operator double() const
{
    if (is_nan() || _store.is_zero()) {
        return 0.0;
    }
    // Written with an exponent and no decimal point, whose character depends
    // on the locale.
    storage::digit_buffer buffer{};
    std::string scientific = _store.is_negative() ? "-" : "";
    scientific += _store.digits(buffer);
    scientific += 'e';
    scientific += std::to_string(_store.exponent());
    const double amount = std::strtod(scientific.c_str(), nullptr);
    return std::isinf(amount) ? 0.0 : amount;
}

number::operator long long() const
{
    storage::digit_buffer buffer{};
    const std::string_view digits = _store.digits(buffer);
    const std::int64_t integer_digits = integer_digit_count(digits, _store.exponent());
    if (is_nan() || (integer_digits <= 0) || (integer_digits > std::numeric_limits<long long>::digits10 + 1)) {
        return 0;
    }
    std::string integer = (_store.is_negative() ? "-" : "") + std::string(digits.substr(0, static_cast<std::size_t>(integer_digits)));
    integer.append(static_cast<std::size_t>(std::max<std::int32_t>(_store.exponent(), 0)), '0');
    long long amount = 0;
    const auto read = std::from_chars(integer.data(), integer.data() + integer.size(), amount);
    return (read.ec == std::errc{}) ? amount : 0;
}

// Arithmetic operators
number number::calculate(const number& other, char op) const
{
    if (is_nan() || other.is_nan()) {
        return nan();
    }
    const std::optional<std::string> result = perform_arithmetic(text(), other.text(), op);
    if (! result) {
        return nan();
    }
    return { *result, is_floating_point() || other.is_floating_point() || is_written_as_floating_point(*result) };
}

number number::operator+(const number& other) const
{
    return calculate(other, '+');
}

number number::operator-(const number& other) const
{
    return calculate(other, '-');
}

number number::operator*(const number& other) const
{
    return calculate(other, '*');
}

number number::operator/(const number& other) const
{
    return calculate(other, '/');
}

number number::operator%(const number& other) const
{
    return calculate(other, '%');
}

// Compound assignment operators
number& number::operator+=(const number& other)
{
    *this = *this + other;
    return *this;
}

number& number::operator-=(const number& other)
{
    *this = *this - other;
    return *this;
}

number& number::operator*=(const number& other)
{
    *this = *this * other;
    return *this;
}

number& number::operator/=(const number& other)
{
    *this = *this / other;
    return *this;
}

number& number::operator%=(const number& other)
{
    *this = *this % other;
    return *this;
}

// Static NaN accessor
number number::nan()
{
    return number{ storage::nan() };
}

// Stream output operator
std::ostream& operator<<(std::ostream& os, const number& n)
{
    return os << std::string(n);
}

}  // namespace dross
