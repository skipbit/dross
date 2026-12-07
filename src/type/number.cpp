#include "dross/type/number.h"

#include <algorithm>
#include <cmath>
#include <compare>
#include <cstddef>
#include <exception>
#include <limits>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>

namespace dross {

namespace {
// Internal NaN representation (implementation detail)
constexpr const char* kNanValue = "__invalid__";

/**
 * @brief Comprehensive number representation after parsing.
 *
 * This struct holds all parsed components of a number string, providing
 * a unified interface for all conversion operations. It avoids the need
 * for multiple parsing functions and ensures consistency across all
 * type conversions.
 */
struct parsed_number {
    bool is_negative = false;                    // Sign of the number
    std::string integer_part = "0";              // Integer portion (without sign)
    std::optional<std::string> fractional_part;  // Fractional portion (if any)
    bool is_valid = true;                        // Whether parsing was successful

    /**
     * @brief Convert to double with proper error handling.
     * @return std::optional<double> containing the value or nullopt on error
     */
    [[nodiscard]] std::optional<double> to_double() const
    {
        if (! is_valid) {
            return std::nullopt;
        }

        std::string full_str = (is_negative ? "-" : "") + integer_part;
        if (fractional_part) {
            full_str += "." + *fractional_part;
        }

        try {
            size_t processed = 0;
            const double value = std::stod(full_str, &processed);
            if (processed != full_str.length()) {
                return std::nullopt;
            }
            return value;
        } catch (const std::exception&) {
            // Invalid conversion
            return std::nullopt;
        }
    }

    /**
     * @brief Convert to long long with proper overflow handling.
     * @return std::optional<long long> containing the value or nullopt on error
     */
    [[nodiscard]] std::optional<long long> to_long_long() const
    {
        if (! is_valid) {
            return std::nullopt;
        }

        // For long long conversion, we only use the integer part
        const std::string int_str = (is_negative ? "-" : "") + integer_part;

        try {
            size_t processed = 0;
            const long long value = std::stoll(int_str, &processed);
            if (processed != int_str.length()) {
                return std::nullopt;
            }
            return value;
        } catch (const std::exception&) {
            // Invalid conversion or overflow
            return std::nullopt;
        }
    }

    /**
     * @brief Convert to int with rounding and clamping.
     * @return int value with proper overflow protection
     */
    [[nodiscard]] int to_int() const
    {
        auto double_val = to_double();
        if (! double_val) {
            return 0;
        }

        // Apply rounding for decimal numbers
        const double rounded = std::round(*double_val);

        // Clamp to int range to prevent overflow
        return static_cast<int>(std::clamp(rounded, static_cast<double>(std::numeric_limits<int>::min()), static_cast<double>(std::numeric_limits<int>::max())));
    }
};

/**
 * @brief Split canonical number text into its components.
 *
 * @param str Canonical text or kNanValue
 * @return parsed_number, invalid for kNanValue
 */
parsed_number parse_number_unified(const std::string& str)
{
    parsed_number result;

    if (str == kNanValue) {
        result.is_valid = false;
        return result;
    }

    const size_t start = (str[0] == '-') ? 1 : 0;
    result.is_negative = (start == 1);

    const size_t dot = str.find('.', start);
    if (dot == std::string::npos) {
        result.integer_part = str.substr(start);
    } else {
        result.integer_part = str.substr(start, dot - start);
        result.fractional_part = str.substr(dot + 1);
    }

    return result;
}

// Check if string represents a valid number (integer, decimal, or scientific notation)
bool is_valid_number(const std::string& str)
{
    if (str.empty()) {
        return false;
    }

    size_t start = 0;
    bool has_dot = false;

    // Handle optional sign
    if ((str[0] == '-') || (str[0] == '+')) {
        if (str.length() == 1) {
            return false;
        }
        start = 1;
    }

    // Check for exponent position
    const size_t exp_pos = str.find_first_of("eE", start);
    const bool has_exp = (exp_pos != std::string::npos);

    // Validate mantissa (part before exponent)
    const size_t mantissa_end = has_exp ? exp_pos : str.length();

    // For scientific notation, mantissa cannot be empty
    if (has_exp && (mantissa_end <= start)) {
        return false;
    }

    for (size_t i = start; i < mantissa_end; ++i) {
        if (str[i] == '.') {
            if (has_dot) {
                return false;  // Multiple dots
            }
            has_dot = true;
        } else if ((str[i] < '0') || (str[i] > '9')) {
            return false;
        }
    }

    // Don't allow trailing or leading dot in mantissa
    if (has_dot && ((str[start] == '.') || ((mantissa_end > start) && (str[mantissa_end - 1] == '.')))) {
        // Allow ".5" or "5." patterns
        if (mantissa_end <= (start + 1)) {
            return false;
        }
    }

    // Validate exponent part if present
    if (has_exp) {
        if ((exp_pos + 1) >= str.length()) {
            return false;  // Nothing after 'e'
        }

        size_t exp_start = (exp_pos + 1);

        // Handle optional sign in exponent
        if ((str[exp_start] == '-') || (str[exp_start] == '+')) {
            exp_start++;
            if (exp_start >= str.length()) {
                return false;  // Nothing after sign
            }
        }

        // Exponent must have at least one digit
        if (exp_start >= str.length()) {
            return false;
        }

        // Check that exponent contains only digits
        for (size_t i = exp_start; i < str.length(); ++i) {
            if ((str[i] < '0') || (str[i] > '9')) {
                return false;
            }
        }
    }

    return true;
}

// The most digits an exponent may expand a number to, unless the number was
// written with more digits than that. Beyond it the value is NaN, so a short
// input cannot ask for an arbitrarily long string.
constexpr std::size_t kMaxExpandedDigits = 4096;

/**
 * @brief Expand the exponent of a valid number string into decimal notation.
 *
 * Moves the decimal point in the text, so every digit that was written
 * survives. A string without an exponent is returned as it is. An expansion
 * longer than both kMaxExpandedDigits and the digits that were written gives
 * kNanValue, the only failure signal.
 *
 * @param str A string for which is_valid_number is true
 */
std::string expand_exponent(const std::string& str)
{
    const size_t exp_pos = str.find_first_of("eE");
    if (exp_pos == std::string::npos) {
        return str;
    }

    const bool negative = (str[0] == '-');
    const size_t start = ((str[0] == '-') || (str[0] == '+')) ? 1 : 0;
    const std::string mantissa = str.substr(start, exp_pos - start);

    std::string digits;
    size_t point = mantissa.length();
    for (size_t i = 0; i < mantissa.length(); ++i) {
        if (mantissa[i] == '.') {
            point = i;
        } else {
            digits += mantissa[i];
        }
    }

    const size_t written_digits = digits.length();
    const size_t first = digits.find_first_not_of('0');
    if (first == std::string::npos) {
        return "0";
    }
    digits.erase(0, first);
    const long long leading = static_cast<long long>(point) - static_cast<long long>(first);

    // An exponent this long cannot stay within kMaxExpandedDigits.
    std::string exponent = str.substr(exp_pos + 1);
    const bool exponent_negative = (exponent[0] == '-');
    if ((exponent[0] == '-') || (exponent[0] == '+')) {
        exponent.erase(0, 1);
    }
    exponent.erase(0, std::min(exponent.find_first_not_of('0'), exponent.length()));
    if (exponent.length() > 9) {
        return kNanValue;
    }
    const long long shift = exponent.empty() ? 0 : std::stoll(exponent);

    // Digits before the decimal point once the exponent is applied.
    const long long integer_digits = leading + (exponent_negative ? -shift : shift);
    const auto length = static_cast<long long>(digits.length());
    const long long total = (integer_digits <= 0) ? (1 - integer_digits + length) : std::max(integer_digits, length);
    if (total > static_cast<long long>(std::max(kMaxExpandedDigits, written_digits))) {
        return kNanValue;
    }

    std::string result;
    if (integer_digits <= 0) {
        result = "0." + std::string(static_cast<size_t>(-integer_digits), '0') + digits;
    } else if (integer_digits >= length) {
        result = digits + std::string(static_cast<size_t>(integer_digits - length), '0');
    } else {
        result = digits.substr(0, static_cast<size_t>(integer_digits)) + "." + digits.substr(static_cast<size_t>(integer_digits));
    }

    return negative ? ("-" + result) : result;
}

/**
 * @brief The canonical form of a number string.
 *
 * Expands an exponent, drops a leading '+', leading zeros of the integer part
 * and trailing zeros of the fraction, supplies "0" for an empty integer part,
 * and writes zero without a sign. Equal values therefore have equal text.
 * Every string that is not a number, or whose exponent expands beyond
 * kMaxExpandedDigits, becomes the one NaN.
 */
std::string canonical_text(const std::string& str)
{
    if (! is_valid_number(str)) {
        return kNanValue;
    }

    const std::string expanded = expand_exponent(str);
    if (expanded == kNanValue) {
        return kNanValue;
    }

    const bool negative = (expanded[0] == '-');
    const size_t start = ((expanded[0] == '-') || (expanded[0] == '+')) ? 1 : 0;
    const std::string unsigned_part = expanded.substr(start);

    const size_t dot = unsigned_part.find('.');
    std::string integer = (dot == std::string::npos) ? unsigned_part : unsigned_part.substr(0, dot);
    std::string fraction = (dot == std::string::npos) ? "" : unsigned_part.substr(dot + 1);

    integer.erase(0, std::min(integer.find_first_not_of('0'), integer.length()));
    if (integer.empty()) {
        integer = "0";
    }
    const size_t last = fraction.find_last_not_of('0');
    fraction.erase((last == std::string::npos) ? 0 : (last + 1));

    std::string result = integer;
    if (! fraction.empty()) {
        result += '.';
        result += fraction;
    }
    return (negative && (result != "0")) ? ("-" + result) : result;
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

// Divide two positive number strings (supports decimals). A quotient that
// terminates within kMaxExpandedDigits digits is exact. Any other keeps
// significant_digits significant digits, and 0 gives integer division.
std::string divide_positive_numbers(const std::string& a, const std::string& b, std::size_t significant_digits = kQuotientSignificantDigits)
{
    if (b == "0") {
        return kNanValue;
    }

    number_parts pa(a);
    number_parts pb(b);

    // Scaling both operands by the same power of ten leaves the quotient
    // unchanged, so padding the shorter fraction removes the need to move
    // the point afterwards.
    const size_t scale = std::max(pa.fractional.length(), pb.fractional.length());
    pa.fractional.resize(scale, '0');
    pb.fractional.resize(scale, '0');

    // Convert to pure integers for division algorithm
    const std::string dividend = pa.integer + pa.fractional;
    std::string divisor = pb.integer + pb.fractional;

    // Remove leading zeros from divisor
    while ((divisor.length() > 1) && (divisor[0] == '0')) {
        divisor = divisor.substr(1);
    }

    if (divisor == "0") {
        return kNanValue;
    }

    // Perform long division
    std::string quotient = "0";
    std::string remainder = "0";

    // Integer division first
    for (const char digit : dividend) {
        remainder += digit;

        // Remove leading zeros from remainder
        while ((remainder.length() > 1) && (remainder[0] == '0')) {
            remainder = remainder.substr(1);
        }

        // Find how many times divisor goes into current remainder
        int count = 0;
        std::string temp_remainder = remainder;

        while (compare_numbers(temp_remainder, divisor) >= 0) {
            temp_remainder = subtract_positive_numbers(temp_remainder, divisor);
            count++;
        }

        quotient += std::to_string(count);
        remainder = temp_remainder;
    }

    // Remove leading zeros from quotient
    while ((quotient.length() > 1) && (quotient[0] == '0')) {
        quotient = quotient.substr(1);
    }

    // The quotient terminates when the divisor without its factors 2 and 5
    // divides the dividend, and then needs as many fraction digits as the
    // larger of their exponents. An exact quotient longer than
    // kMaxExpandedDigits is treated as one that does not terminate.
    bool terminates = (remainder == "0");
    std::size_t fraction_digits = 0;
    if ((! terminates) && (significant_digits > 0)) {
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
        fraction_digits = std::max(twos, fives);
        terminates = ((quotient.length() + fraction_digits) <= kMaxExpandedDigits) && is_multiple_of(dividend, rest);
    }

    // Zeros before the first non-zero digit are not significant.
    std::string decimal_part;
    std::size_t significant = (quotient == "0") ? 0 : quotient.length();
    while ((remainder != "0") && (terminates ? (decimal_part.length() < fraction_digits) : (significant < significant_digits))) {
        remainder += "0";  // Add a zero for next decimal place

        int count = 0;
        std::string temp_remainder = remainder;

        while (compare_numbers(temp_remainder, divisor) >= 0) {
            temp_remainder = subtract_positive_numbers(temp_remainder, divisor);
            count++;
        }

        decimal_part += std::to_string(count);
        remainder = temp_remainder;
        if ((significant > 0) || (count != 0)) {
            significant++;
        }
    }

    // A quotient that does not terminate keeps significant_digits digits.
    if (remainder != "0") {
        const std::size_t integer_significant = (quotient == "0") ? 0 : quotient.length();
        const std::size_t leading_zeros = (quotient == "0") ? std::min(decimal_part.find_first_not_of('0'), decimal_part.length()) : 0;
        const std::size_t keep = (integer_significant >= significant_digits) ? 0 : (leading_zeros + significant_digits - integer_significant);
        decimal_part.resize(std::min(keep, decimal_part.length()));
    }

    // Combine integer and decimal parts
    std::string result = quotient;
    if (! decimal_part.empty()) {
        // Remove trailing zeros from decimal part
        while ((! decimal_part.empty()) && (decimal_part.back() == '0')) {
            decimal_part.pop_back();
        }
        if (! decimal_part.empty()) {
            result += '.';
            result += decimal_part;
        }
    }

    return canonical_text(result);
}

// Modulo operation for positive numbers (a % b = a - floor(a/b) * b)
std::string modulo_positive_numbers(const std::string& a, const std::string& b)
{
    if (b == "0") {
        return kNanValue;
    }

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

// Perform string-based arithmetic on stored text (canonical or kNanValue)
std::string perform_arithmetic(const std::string& na, const std::string& nb, char operation)
{
    if ((na == kNanValue) || (nb == kNanValue)) {
        return kNanValue;
    }

    const bool a_neg = (na[0] == '-');
    const bool b_neg = (nb[0] == '-');

    const std::string a_abs = a_neg ? na.substr(1) : na;
    const std::string b_abs = b_neg ? nb.substr(1) : nb;

    switch (operation) {
    case '+': {
        if (a_neg == b_neg) {
            // Same sign: add absolute values
            const std::string result = add_positive_numbers(a_abs, b_abs);
            return a_neg ? "-" + result : result;
        }
        // Different signs: subtract smaller from larger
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
    case '-': {
        if (a_neg != b_neg) {
            // Different signs: add absolute values
            const std::string result = add_positive_numbers(a_abs, b_abs);
            return a_neg ? "-" + result : result;
        }
        // Same signs: subtract
        const int cmp = compare_numbers(a_abs, b_abs);
        if (cmp == 0) {
            return "0";
        }

        if (cmp > 0) {
            const std::string result = subtract_positive_numbers(a_abs, b_abs);
            return a_neg ? "-" + result : result;
        }
        const std::string result = subtract_positive_numbers(b_abs, a_abs);
        return a_neg ? result : "-" + result;
    }
    case '*': {
        const std::string result = multiply_positive_numbers(a_abs, b_abs);
        if (result == "0") {
            return "0";
        }
        return (a_neg != b_neg) ? "-" + result : result;
    }
    case '/': {
        if (nb == "0") {
            return kNanValue;
        }
        const std::string result = divide_positive_numbers(a_abs, b_abs);
        if (result == kNanValue) {
            return kNanValue;
        }
        return (a_neg != b_neg) ? "-" + result : result;
    }
    case '%': {
        // Both are in canonical form, so a decimal point means a fraction.
        if ((nb == "0") || (na.find('.') != std::string::npos) || (nb.find('.') != std::string::npos)) {
            return kNanValue;
        }
        const std::string result = modulo_positive_numbers(a_abs, b_abs);
        if (result == kNanValue) {
            return kNanValue;
        }
        // For modulo, result has same sign as dividend (a)
        return a_neg ? "-" + result : result;
    }
    default:
        return kNanValue;
    }
}
}  // namespace

class number::storage {
public:
    // Holds only the canonical form or kNanValue.
    std::string number{ "0" };
    bool floating_point = false;

    storage() = default;
    explicit storage(const std::string& s)
        : number(canonical_text(s))
        , floating_point(is_written_as_floating_point(s))
    {
    }
    storage(const std::string& s, bool floating_point)
        : number(canonical_text(s))
        , floating_point(floating_point)
    {
    }

    void assign(const std::string& s)
    {
        number = canonical_text(s);
        floating_point = is_written_as_floating_point(s);
    }

private:
    static bool is_written_as_floating_point(const std::string& s)
    {
        return (s.find_first_of(".eE") != std::string::npos);
    }
};

number::number()
    : _store(std::make_unique<storage>())
{
}

number::number(const number& other)
    : _store(std::make_unique<storage>(*(other._store)))
{
}

// The accessors dereference _store without checking, so a moved-from number
// keeps an empty storage rather than a null one.
number::number(number&& other) noexcept
    : _store(std::move(other._store))
{
    other._store = std::make_unique<storage>();
}

number::number(const char* s)
    : _store(std::make_unique<storage>(s))
{
}

number::number(const std::string& s)
    : _store(std::make_unique<storage>(s))
{
}

number::number(const std::string& text, bool floating_point)
    : _store(std::make_unique<storage>(text, floating_point))
{
}

number::~number() = default;

bool number::is_nan() const
{
    return (_store->number == kNanValue);
}

bool number::is_integer() const
{
    return (! is_nan()) && (_store->number.find('.') == std::string::npos);
}

bool number::is_floating_point() const
{
    return (! is_nan()) && _store->floating_point;
}

bool number::equals(const number& other) const
{
    return (compare(other) == std::weak_ordering::equivalent);
}

std::weak_ordering number::compare(const number& other) const noexcept
{
    // Handle invalid numbers
    const bool valid1 = is_valid_number(_store->number);
    const bool valid2 = is_valid_number(other._store->number);

    // NaN is one value, below every number.
    if ((! valid1) || (! valid2)) {
        if ((! valid1) && (! valid2)) {
            return std::weak_ordering::equivalent;
        }
        return valid1 ? std::weak_ordering::greater : std::weak_ordering::less;
    }

    // Both are valid numbers
    const int cmp = compare_numbers(_store->number, other._store->number);
    if (cmp < 0) {
        return std::weak_ordering::less;
    }
    if (cmp > 0) {
        return std::weak_ordering::greater;
    }
    return std::weak_ordering::equivalent;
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

number& number::operator=(const number& other)
{
    _store->number = other._store->number;
    _store->floating_point = other._store->floating_point;
    return *this;
}

number& number::operator=(number&& other) noexcept
{
    if (this != &other) {
        // Handing our storage to the source keeps both usable without
        // allocating. Swapping with a new zero releases the digits that
        // storage was carrying, which assigning would leave held.
        _store.swap(other._store);
        storage zero;
        other._store->number.swap(zero.number);
        other._store->floating_point = false;
    }
    return *this;
}

number& number::operator=(const char* s)
{
    _store->assign(s);
    return *this;
}

number& number::operator=(const std::string& s)
{
    _store->assign(s);
    return *this;
}

number::operator std::string() const
{
    return is_nan() ? "NaN" : _store->number;
}

number::operator int() const
{
    auto parsed = parse_number_unified(_store->number);
    return parsed.to_int();
}

number::operator double() const
{
    auto parsed = parse_number_unified(_store->number);
    auto val = parsed.to_double();
    return val ? *val : 0.0;
}

number::operator long long() const
{
    auto parsed = parse_number_unified(_store->number);
    auto val = parsed.to_long_long();
    return val ? *val : 0LL;
}

// Arithmetic operators
number number::calculate(const number& other, char op) const
{
    number result{ perform_arithmetic(_store->number, other._store->number, op) };
    result._store->floating_point = (result._store->floating_point || _store->floating_point || other._store->floating_point);
    return result;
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
    return number{ kNanValue };
}

// Stream output operator
std::ostream& operator<<(std::ostream& os, const number& n)
{
    return os << std::string(n);
}

}  // namespace dross
