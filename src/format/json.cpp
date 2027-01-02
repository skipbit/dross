#include "dross/format/json.h"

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
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace dross::json {

namespace {

// How deep arrays and objects nest at most, the outermost being 1.
constexpr std::size_t kMaximumDepth = 128;
// How many characters the exponents of a text add to its numbers at most.
constexpr std::size_t kMaximumExpansion = std::size_t{ 16 } * 1024 * 1024;

std::string too_deep_message()
{
    return "arrays and objects are nested deeper than " + std::to_string(kMaximumDepth);
}

bool is_digit(const char c)
{
    return (c >= '0') && (c <= '9');
}

bool is_control(const char c)
{
    return static_cast<unsigned char>(c) < 0x20U;
}

// The characters with a short escape, and the letter of each.
struct short_escape {
    char character;
    char letter;
};

constexpr std::array kShortEscapes{
    short_escape{ .character = '"', .letter = '"' },
    short_escape{ .character = '\\', .letter = '\\' },
    short_escape{ .character = '\b', .letter = 'b' },
    short_escape{ .character = '\f', .letter = 'f' },
    short_escape{ .character = '\n', .letter = 'n' },
    short_escape{ .character = '\r', .letter = 'r' },
    short_escape{ .character = '\t', .letter = 't' },
};

enum class token_kind : std::uint8_t {
    begin_array,
    end_array,
    begin_object,
    end_object,
    name,
    string,
    number,
    literal,  // true, false or null
    end_of_text,
};

struct token {
    token_kind kind;
    // As it is written in the text, with the quotes of a name or a string
    std::string_view spelling;
    // Where the spelling starts in the text
    std::size_t start;
    // What a name or a string says, without its escapes
    std::string content;
};

// Takes a text apart into tokens, and checks that they make one JSON value
// whose objects each have a name once.
class reader final {
public:
    explicit reader(const std::string_view text)
        : _text(text)
    {
    }

    // The next token, which is end_of_text once the value is complete.
    std::expected<token, error> next()
    {
        skip_whitespace();
        switch (_expected) {
        case expectation::nothing:
            if (_at < _text.size()) {
                return refuse(_at, "unexpected text after the value");
            }
            return make_token(token_kind::end_of_text, _at);
        case expectation::first_item:
            if (current() == _open.back().closer) {
                return close();
            }
            break;
        case expectation::next_item:
            if (current() == _open.back().closer) {
                return close();
            }
            if (current() != ',') {
                return refuse(_at, std::string("expected ',' or '") + _open.back().closer + "'");
            }
            ++_at;
            skip_whitespace();
            break;
        case expectation::value:
            return read_value();
        }
        return (_open.back().closer == '}') ? read_name() : read_value();
    }

    // An error for the part of the text that starts at offset.
    [[nodiscard]] std::unexpected<error> refuse(const std::size_t offset, const std::string& reason) const
    {
        const std::string_view before = _text.substr(0, offset);
        const auto line = std::ranges::count(before, '\n') + 1;
        const std::size_t line_start = before.rfind('\n') + 1;  // 0 on the first line, as npos + 1 is
        const std::size_t column = offset - line_start + 1;
        return std::unexpected(error{ std::errc::invalid_argument, "line " + std::to_string(line) + ", column " + std::to_string(column) + ": " + reason });
    }

private:
    enum class expectation : std::uint8_t {
        value,
        first_item,  // or the end of the array or object just opened
        next_item,   // after a comma, or the end of the array or object
        nothing,
    };

    // An array or an object that is open.
    struct open_container {
        char closer;
        // The names an object has had so far
        std::set<std::string> names;
    };

    // The current character, or a NUL, which no token has, at the end.
    [[nodiscard]] char current() const
    {
        return (_at < _text.size()) ? _text[_at] : '\0';
    }

    void skip_whitespace()
    {
        while ((current() == ' ') || (current() == '\t') || (current() == '\n') || (current() == '\r')) {
            ++_at;
        }
    }

    // The token from start up to the current character.
    [[nodiscard]] token make_token(const token_kind kind, const std::size_t start, std::string content = {}) const
    {
        return token{ .kind = kind, .spelling = _text.substr(start, _at - start), .start = start, .content = std::move(content) };
    }

    void value_read()
    {
        _expected = _open.empty() ? expectation::nothing : expectation::next_item;
    }

    std::expected<token, error> open(const token_kind kind, const char closer)
    {
        if (_open.size() == kMaximumDepth) {
            return refuse(_at, too_deep_message());
        }
        _open.push_back(open_container{ .closer = closer, .names = {} });
        _expected = expectation::first_item;
        ++_at;
        return make_token(kind, _at - 1);
    }

    token close()
    {
        const auto kind = (_open.back().closer == '}') ? token_kind::end_object : token_kind::end_array;
        _open.pop_back();
        value_read();
        ++_at;
        return make_token(kind, _at - 1);
    }

    // Reads a name and the colon after it.
    std::expected<token, error> read_name()
    {
        if (current() != '"') {
            return refuse(_at, "expected a name in double quotes");
        }
        auto name = read_string(token_kind::name);
        if (! name) {
            return std::unexpected(name.error());
        }
        skip_whitespace();
        if (current() != ':') {
            return refuse(_at, "expected ':'");
        }
        ++_at;
        if (! _open.back().names.insert(name->content).second) {
            return refuse(name->start, "the name " + std::string(name->spelling) + " appears twice in an object");
        }
        _expected = expectation::value;
        return name;
    }

    std::expected<token, error> read_value()
    {
        if (current() == '[') {
            return open(token_kind::begin_array, ']');
        }
        if (current() == '{') {
            return open(token_kind::begin_object, '}');
        }
        value_read();
        if (current() == '"') {
            return read_string(token_kind::string);
        }
        if ((current() == '-') || is_digit(current())) {
            return read_number();
        }
        for (const std::string_view literal : { "true", "false", "null" }) {
            if (_text.substr(_at).starts_with(literal)) {
                _at += literal.size();
                return make_token(token_kind::literal, _at - literal.size());
            }
        }
        return refuse(_at, "expected a value");
    }

    // Skips digits, and tells whether there was one.
    bool skip_digits()
    {
        const std::size_t start = _at;
        while (is_digit(current())) {
            ++_at;
        }
        return _at > start;
    }

    std::expected<token, error> read_number()
    {
        const std::size_t start = _at;
        if (current() == '-') {
            ++_at;
        }
        const bool leading_zero = (current() == '0');
        const std::size_t first_digit = _at;
        if (! skip_digits()) {
            return refuse(_at, "expected a digit after '-'");
        }
        if (leading_zero && ((_at - first_digit) > 1)) {
            return refuse(start, "a number has a leading zero");
        }
        if (current() == '.') {
            ++_at;
            if (! skip_digits()) {
                return refuse(_at, "expected a digit after '.'");
            }
        }
        if ((current() == 'e') || (current() == 'E')) {
            ++_at;
            if ((current() == '+') || (current() == '-')) {
                ++_at;
            }
            if (! skip_digits()) {
                return refuse(_at, "expected a digit in the exponent");
            }
        }
        return make_token(token_kind::number, start);
    }

    std::expected<token, error> read_string(const token_kind kind)
    {
        const std::size_t start = _at;
        std::string content;
        ++_at;
        while (current() != '"') {
            if (_at == _text.size()) {
                return refuse(start, "a string has no closing quote");
            }
            if (is_control(current())) {
                return refuse(_at, "a control character in a string is not escaped");
            }
            if (current() == '\\') {
                const auto escape = read_escape(content);
                if (! escape) {
                    return std::unexpected(escape.error());
                }
            } else {
                content += current();
                ++_at;
            }
        }
        ++_at;
        token read = make_token(kind, start, std::move(content));
        if (! is_valid_utf8(read.spelling)) {
            return refuse(start, "a string is not valid UTF-8");
        }
        return read;
    }

    // Reads an escape, and appends the character it stands for.
    std::expected<void, error> read_escape(std::string& content)
    {
        const std::size_t start = _at;
        ++_at;
        if (_at == _text.size()) {
            return {};  // read_string() refuses a string that does not end
        }
        const char letter = current();
        if (letter == 'u') {
            return read_unicode_escape(content, start);
        }
        const auto* const found = std::ranges::find(kShortEscapes, letter, &short_escape::letter);
        if (found != kShortEscapes.end()) {
            content += found->character;
        } else if (letter == '/') {
            content += letter;
        } else {
            return refuse(start, "a string has an unknown escape");
        }
        ++_at;
        return {};
    }

    // Reads the rest of an escape that starts at start, from its u. A
    // character past U+FFFF is written as two escapes, a surrogate pair.
    std::expected<void, error> read_unicode_escape(std::string& content, const std::size_t start)
    {
        const auto first = read_code_unit();
        if (! first) {
            return refuse(start, "expected four hexadecimal digits after \\u");
        }
        char32_t character = *first;
        if ((*first >= 0xD800U) && (*first <= 0xDFFFU)) {
            const bool followed = (*first <= 0xDBFFU) && _text.substr(_at).starts_with("\\u");
            _at += followed ? 1 : 0;
            const auto second = followed ? read_code_unit() : std::nullopt;
            if (! second || (*second < 0xDC00U) || (*second > 0xDFFFU)) {
                return refuse(start, "a \\u escape is half of a surrogate pair");
            }
            character = 0x10000U + ((*first - 0xD800U) << 10U) + (*second - 0xDC00U);
        }
        append_utf8(content, character);
        return {};
    }

    // Reads the u of an escape and the four hexadecimal digits after it.
    std::optional<std::uint32_t> read_code_unit()
    {
        const std::string_view digits = _text.substr(_at + 1, 4);
        std::uint32_t unit = 0;
        const auto [end, code] = std::from_chars(digits.data(), digits.data() + digits.size(), unit, 16);
        if ((digits.size() < 4) || (code != std::errc{}) || (end != digits.data() + digits.size())) {
            return std::nullopt;
        }
        _at += 5;
        return unit;
    }

    std::string_view _text;
    std::size_t _at{ 0 };
    expectation _expected{ expectation::value };
    // The arrays and objects that are open, the innermost last
    std::vector<open_container> _open;
};

// Puts the spellings of tokens together as a text, with the whitespace and
// the commas and colons between them.
class printer final {
public:
    explicit printer(const layout& arrangement)
        : _indent(arrangement.indent)
    {
    }

    // Starts an array or an object.
    void open(const char opener)
    {
        scalar({ &opener, 1 });
        ++_depth;
        _last = part::opener;
    }

    // Ends the array or the object started last.
    void close(const char closer)
    {
        --_depth;
        if (_last != part::opener) {
            break_line();
        }
        _text += closer;
        _last = part::value;
    }

    void name(const std::string_view spelling)
    {
        scalar(spelling);
        _text += (_indent > 0) ? ": " : ":";
        _last = part::name;
    }

    // A string, a number, true, false or null.
    void scalar(const std::string_view spelling)
    {
        if (_last == part::value) {
            _text += ',';
        }
        if ((_last == part::value) || (_last == part::opener)) {
            break_line();
        }
        _text += spelling;
        _last = part::value;
    }

    [[nodiscard]] data finish() const
    {
        return data{ _text };
    }

private:
    enum class part : std::uint8_t {
        none,
        opener,
        name,
        value,
    };

    void break_line()
    {
        if (_indent > 0) {
            _text += '\n';
            _text.append(_indent * _depth, ' ');
        }
    }

    std::size_t _indent;
    std::size_t _depth{ 0 };
    part _last{ part::none };
    std::string _text;
};

// Puts a value together from the tokens of a text.
class builder final {
public:
    // Takes the next token, or tells why it cannot be held.
    std::expected<void, std::string> take(const token& part)
    {
        switch (part.kind) {
        case token_kind::begin_array:
            _open.emplace_back(array{});
            break;
        case token_kind::begin_object:
            _open.emplace_back(dictionary{});
            break;
        case token_kind::end_array:
        case token_kind::end_object:
            close();
            break;
        case token_kind::name:
            _open.back().name = part.content;
            break;
        case token_kind::string:
            add(string{ part.content });
            break;
        case token_kind::number:
            return add_number(part.spelling);
        case token_kind::literal:
            add((part.spelling == "null") ? value{} : value{ boolean{ part.spelling == "true" } });
            break;
        case token_kind::end_of_text:
            break;
        }
        return {};
    }

    [[nodiscard]] value finish()
    {
        return std::move(_root);
    }

private:
    struct container {
        explicit container(std::variant<array, dictionary> contents)
            : items(std::move(contents))
        {
        }

        std::variant<array, dictionary> items;
        // The name of the value an object takes next
        std::string name;
    };

    std::expected<void, std::string> add_number(const std::string_view spelling)
    {
        const number amount{ std::string(spelling) };
        if (amount.is_nan()) {
            return std::unexpected("a number expands past 4096 digits");
        }
        if (spelling.find_first_of("eE") != std::string_view::npos) {
            const std::size_t length = static_cast<std::string>(amount).size();
            _expansion += (length > spelling.size()) ? (length - spelling.size()) : 0;
            if (_expansion > kMaximumExpansion) {
                return std::unexpected("exponents expand the numbers by more than " + std::to_string(kMaximumExpansion) + " characters in all");
            }
        }
        add(amount);
        return {};
    }

    void close()
    {
        value finished = std::visit([](auto& items) {
            return value{ std::move(items) };
        }, _open.back().items);
        _open.pop_back();
        add(std::move(finished));
    }

    void add(value item)
    {
        if (_open.empty()) {
            _root = std::move(item);
            return;
        }
        container& innermost = _open.back();
        if (auto* items = std::get_if<array>(&innermost.items)) {
            items->append(std::move(item));
        } else {
            std::get<dictionary>(innermost.items)[innermost.name] = std::move(item);
        }
    }

    std::vector<container> _open;
    value _root;
    // The characters that exponents have added so far
    std::size_t _expansion{ 0 };
};

// Prints the tokens of a text as they are written in it.
class reprinter final {
public:
    explicit reprinter(const layout& arrangement)
        : _out(arrangement)
    {
    }

    // Takes the next token, or tells why it is refused.
    std::expected<void, std::string> take(const token& part)
    {
        switch (part.kind) {
        case token_kind::begin_array:
            _out.open('[');
            break;
        case token_kind::end_array:
            _out.close(']');
            break;
        case token_kind::begin_object:
            _out.open('{');
            break;
        case token_kind::end_object:
            _out.close('}');
            break;
        case token_kind::name:
            _out.name(part.spelling);
            break;
        case token_kind::string:
        case token_kind::number:
        case token_kind::literal:
            _out.scalar(part.spelling);
            break;
        case token_kind::end_of_text:
            break;
        }
        return {};
    }

    [[nodiscard]] data finish() const
    {
        return _out.finish();
    }

private:
    printer _out;
};

// Writes a value through a printer, which does not know of values.
class writer final {
public:
    explicit writer(const layout& arrangement)
        : _out(arrangement)
    {
    }

    std::expected<data, error> write(const value& input)
    {
        auto written = write_value(input);
        while (written && ! _open.empty()) {
            const auto next = std::visit([this](auto& items) {
                return take_next(items);
            }, _open.back());
            if (! next) {
                return std::unexpected(next.error());
            }
            if (*next != nullptr) {
                written = write_value(**next);
            }
        }
        if (! written) {
            return std::unexpected(written.error());
        }
        return _out.finish();
    }

private:
    // What is left of an array or a dictionary that is being written.
    struct remaining_items {
        array::const_iterator next;
        array::const_iterator end;
    };

    struct remaining_entries {
        dictionary::const_iterator next;
        dictionary::const_iterator end;
    };

    static std::unexpected<error> refuse(std::string detail)
    {
        return std::unexpected(error{ std::errc::operation_not_supported, std::move(detail) });
    }

    // Each take_next() gives the value to write next, or nullptr once it has
    // closed the innermost array or dictionary.
    std::expected<const value*, error> take_next(remaining_items& items)
    {
        if (items.next == items.end) {
            _out.close(']');
            _open.pop_back();
            return nullptr;
        }
        const value& item = *items.next;
        ++items.next;
        return &item;
    }

    std::expected<const value*, error> take_next(remaining_entries& entries)
    {
        if (entries.next == entries.end) {
            _out.close('}');
            _open.pop_back();
            return nullptr;
        }
        const auto& [name, item] = *entries.next;
        ++entries.next;
        if (! is_valid_utf8(name)) {
            return refuse("a key is not valid UTF-8");
        }
        _out.name(quoted(name));
        return &item;
    }

    // Writes a scalar, or the start of an array or a dictionary.
    std::expected<void, error> write_value(const value& input)
    {
        const auto* items = input.get_if<array>();
        const auto* entries = input.get_if<dictionary>();
        if ((items == nullptr) && (entries == nullptr)) {
            return write_scalar(input);
        }
        if (_open.size() == kMaximumDepth) {
            return refuse(too_deep_message());
        }
        if (items != nullptr) {
            _out.open('[');
            _open.emplace_back(remaining_items{ .next = items->begin(), .end = items->end() });
        } else {
            _out.open('{');
            _open.emplace_back(remaining_entries{ .next = entries->begin(), .end = entries->end() });
        }
        return {};
    }

    std::expected<void, error> write_scalar(const value& input)
    {
        if (! input) {
            _out.scalar("null");
        } else if (const auto* flag = input.get_if<boolean>()) {
            _out.scalar(flag->value() ? "true" : "false");
        } else if (const auto* amount = input.get_if<number>()) {
            if (amount->is_nan()) {
                return refuse("JSON has no form for NaN");
            }
            const bool needs_fraction = amount->is_floating_point() && amount->is_integer();
            _out.scalar(static_cast<std::string>(*amount) + (needs_fraction ? ".0" : ""));
        } else if (const auto* text = input.get_if<string>()) {
            const auto characters = static_cast<std::string>(*text);
            if (! is_valid_utf8(characters)) {
                return refuse("a string is not valid UTF-8");
            }
            _out.scalar(quoted(characters));
        } else if (input.is<timestamp>()) {
            return refuse("JSON has no form for a timestamp");
        } else {
            return refuse("JSON has no form for data");
        }
        return {};
    }

    static std::string quoted(const std::string_view text)
    {
        constexpr std::string_view kDigits = "0123456789abcdef";
        std::string result = "\"";
        for (const char c : text) {
            const auto* const found = std::ranges::find(kShortEscapes, c, &short_escape::character);
            if (found != kShortEscapes.end()) {
                result += '\\';
                result += found->letter;
            } else if (is_control(c)) {
                const auto code = static_cast<unsigned char>(c);
                result += "\\u00";
                result += kDigits[code >> 4U];
                result += kDigits[code & 0x0FU];
            } else {
                result += c;
            }
        }
        result += '"';
        return result;
    }

    printer _out;
    // The arrays and dictionaries that are open, the innermost last
    std::vector<std::variant<remaining_items, remaining_entries>> _open;
};

// The bytes of input, which must outlive the result.
std::string_view text_of(const data& input)
{
    const auto start = input.bytes();
    return start ? std::string_view{ reinterpret_cast<const char*>(*start), input.size() } : std::string_view{};
}

// Reads a text, and gives what receiver makes of its tokens.
template <typename Receiver>
auto read_through(Receiver receiver, const data& input) -> std::expected<decltype(receiver.finish()), error>
{
    reader in{ text_of(input) };
    while (true) {
        const auto part = in.next();
        if (! part) {
            return std::unexpected(part.error());
        }
        if (part->kind == token_kind::end_of_text) {
            return receiver.finish();
        }
        const auto taken = receiver.take(*part);
        if (! taken) {
            return in.refuse(part->start, taken.error());
        }
    }
}

}  // namespace

std::expected<data, error> serialize(const value& input, const layout& arrangement)
{
    return writer{ arrangement }.write(input);
}

std::expected<value, error> deserialize(const data& input)
{
    return read_through(builder{}, input);
}

std::expected<data, error> format(const data& input, const layout& arrangement)
{
    return read_through(reprinter{ arrangement }, input);
}

}  // namespace dross::json
