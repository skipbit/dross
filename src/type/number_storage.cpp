#include "dross/type/number.h"

#include <charconv>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace dross {

number::storage::digit_holder::digit_holder() noexcept
    : integer{ 0 }
{
}

number::storage::digit_holder::~digit_holder()
{
}

number::storage::storage() noexcept = default;

number::storage::storage(const std::string_view digits, const std::int32_t exponent, const bool negative, const bool floating_point)
    : _exponent{ exponent }
    , _negative{ negative }
    , _floating_point{ floating_point }
{
    if (digits.size() <= kDigitsInPlace) {
        std::from_chars(digits.data(), digits.data() + digits.size(), _digits.integer);
    } else {
        std::construct_at(&_digits.text, std::make_unique<const std::string>(digits));
        _form = form::text;
    }
}

number::storage::storage(const storage& other)
    : _exponent{ other._exponent }
    , _form{ other._form }
    , _negative{ other._negative }
    , _floating_point{ other._floating_point }
{
    if (_form == form::text) {
        std::construct_at(&_digits.text, std::make_unique<const std::string>(*other._digits.text));
    } else {
        _digits.integer = other._digits.integer;
    }
}

number::storage::storage(storage&& other) noexcept
{
    take(other);
}

number::storage::~storage()
{
    clear();
}

number::storage& number::storage::operator=(const storage& other)
{
    if (this != &other) {
        storage copy{ other };
        clear();
        take(copy);
    }
    return *this;
}

number::storage& number::storage::operator=(storage&& other) noexcept
{
    if (this != &other) {
        clear();
        take(other);
    }
    return *this;
}

number::storage number::storage::nan() noexcept
{
    storage result;
    result._form = form::nan;
    return result;
}

bool number::storage::is_nan() const noexcept
{
    return _form == form::nan;
}

bool number::storage::is_zero() const noexcept
{
    return (_form == form::in_place) && (_digits.integer == 0);
}

bool number::storage::is_negative() const noexcept
{
    return _negative;
}

bool number::storage::is_floating_point() const noexcept
{
    return _floating_point;
}

std::int32_t number::storage::exponent() const noexcept
{
    return _exponent;
}

std::string_view number::storage::digits(digit_buffer& buffer) const noexcept
{
    if (_form == form::text) {
        return *_digits.text;
    }
    if (_digits.integer == 0) {
        return {};
    }
    const auto written = std::to_chars(buffer.data(), buffer.data() + buffer.size(), _digits.integer);
    return { buffer.data(), written.ptr };
}

// Moves what other holds here and leaves zero there. This holds no text.
void number::storage::take(storage& other) noexcept
{
    _exponent = other._exponent;
    _form = other._form;
    _negative = other._negative;
    _floating_point = other._floating_point;
    if (_form == form::text) {
        std::construct_at(&_digits.text, std::move(other._digits.text));
    } else {
        _digits.integer = other._digits.integer;
    }
    other.clear();
}

// Makes this zero.
void number::storage::clear() noexcept
{
    if (_form == form::text) {
        std::destroy_at(&_digits.text);
    }
    _digits.integer = 0;
    _exponent = 0;
    _form = form::in_place;
    _negative = false;
    _floating_point = false;
}

}  // namespace dross
