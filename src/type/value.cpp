#include "dross/type/value.h"

#include "dross/type/array.h"
#include "dross/type/boolean.h"
#include "dross/type/data.h"
#include "dross/type/dictionary.h"
#include "dross/type/error.h"
#include "dross/type/number.h"
#include "dross/type/string.h"
#include "dross/type/timestamp.h"

#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <variant>

namespace dross {

namespace {

// What reading a part that is not there gives.
const value& null_value()
{
    // Never destroyed, as a reference to it can be read until the program
    // ends.
    static const value* const kNull = new value();
    return *kNull;
}

}  // namespace

class value::storage {
public:
    std::variant<std::monostate,
                 dross::boolean,
                 dross::number,
                 dross::string,
                 dross::array,
                 dross::dictionary,
                 dross::timestamp,
                 dross::data>
        value;
};

value::value()
    : _store(std::make_unique<storage>())
{
}

value::value(const value& other)
    : _store(std::make_unique<storage>(*(other._store)))
{
}

// The accessors dereference _store without checking, so a moved-from value
// keeps an empty storage rather than a null one.
value::value(value&& other) noexcept
    : _store(std::move(other._store))
{
    other._store = std::make_unique<storage>();
}

value::value(const boolean& b)
    : _store(std::make_unique<storage>())
{
    _store->value = b;
}

value::value(const number& n)
    : _store(std::make_unique<storage>())
{
    _store->value = n;
}

value::value(const string& s)
    : _store(std::make_unique<storage>())
{
    _store->value = s;
}

value::value(string&& s)
    : _store(std::make_unique<storage>())
{
    _store->value = std::move(s);
}

value::value(const array& a)
    : _store(std::make_unique<storage>())
{
    _store->value = a;
}

value::value(array&& a)
    : _store(std::make_unique<storage>())
{
    _store->value = std::move(a);
}

value::value(const dictionary& d)
    : _store(std::make_unique<storage>())
{
    _store->value = d;
}

value::value(dictionary&& d)
    : _store(std::make_unique<storage>())
{
    _store->value = std::move(d);
}

value::value(const timestamp& ts)
    : _store(std::make_unique<storage>())
{
    _store->value = ts;
}

value::value(const data& d)
    : _store(std::make_unique<storage>())
{
    _store->value = d;
}

value::value(data&& d)
    : _store(std::make_unique<storage>())
{
    _store->value = std::move(d);
}

value::~value() = default;

bool value::equals(const value& other) const
{
    return (_store->value == other._store->value);
}

bool value::operator==(const value& other) const
{
    return equals(other);
}

bool value::operator!=(const value& other) const
{
    return (! equals(other));
}

value::operator bool() const
{
    return (! std::holds_alternative<std::monostate>(_store->value));
}

value& value::operator=(const std::nullptr_t)
{
    _store->value = std::monostate{};
    return *this;
}

value& value::operator=(const value& other)
{
    if (_store->value.index() == other._store->value.index()) {
        _store->value = other._store->value;
    } else {
        // The other value may lie inside the one being replaced.
        auto copied = other._store->value;
        _store->value = std::move(copied);
    }
    return *this;
}

value& value::operator=(value&& other) noexcept
{
    if (this != &other) {
        // Handing our storage to the source keeps both usable without
        // allocating, and releases what it held here.
        _store.swap(other._store);
        other._store->value = std::monostate{};
    }
    return *this;
}

value& value::operator=(const boolean& b)
{
    _store->value = b;
    return *this;
}

value& value::operator=(const number& n)
{
    _store->value = n;
    return *this;
}

value& value::operator=(const string& s)
{
    _store->value = s;
    return *this;
}

value& value::operator=(string&& s)
{
    _store->value = std::move(s);
    return *this;
}

value& value::operator=(const array& a)
{
    _store->value = a;
    return *this;
}

value& value::operator=(array&& a)
{
    _store->value = std::move(a);
    return *this;
}

value& value::operator=(const dictionary& d)
{
    _store->value = d;
    return *this;
}

value& value::operator=(dictionary&& d)
{
    _store->value = std::move(d);
    return *this;
}

value& value::operator=(const timestamp& ts)
{
    // The timestamp may lie inside the value being replaced.
    _store->value = timestamp(ts);
    return *this;
}

value& value::operator=(const data& d)
{
    _store->value = d;
    return *this;
}

value& value::operator=(data&& d)
{
    _store->value = std::move(d);
    return *this;
}

template <class T>
bool value::is() const noexcept
{
    return std::holds_alternative<T>(_store->value);
}

template <value_kind_type T>
std::expected<T, error> value::as() const
{
    if (const T* const found = get_if<T>()) {
        return *found;
    }
    return std::unexpected(value_errc::kind_mismatch);
}

template <class T>
const T* value::get_if() const& noexcept
{
    return std::get_if<T>(&_store->value);
}

const value& value::value_for(const std::string& key) const&
{
    const auto* const entries = get_if<dictionary>();
    return ((entries != nullptr) && entries->contains(key)) ? entries->value_for(key) : null_value();
}

const value& value::value_at(const std::size_t index) const&
{
    const auto* const elements = get_if<array>();
    return ((elements != nullptr) && (index < elements->length())) ? elements->value_at(index) : null_value();
}

const value& value::operator[](const std::string& key) const&
{
    return value_for(key);
}

const value& value::operator[](const std::size_t index) const&
{
    return value_at(index);
}

// Explicit instantiations
template bool value::is<boolean>() const noexcept;
template bool value::is<number>() const noexcept;
template bool value::is<string>() const noexcept;
template bool value::is<array>() const noexcept;
template bool value::is<dictionary>() const noexcept;
template bool value::is<timestamp>() const noexcept;
template bool value::is<data>() const noexcept;

template std::expected<boolean, error> value::as<boolean>() const;
template std::expected<number, error> value::as<number>() const;
template std::expected<string, error> value::as<string>() const;
template std::expected<array, error> value::as<array>() const;
template std::expected<dictionary, error> value::as<dictionary>() const;
template std::expected<timestamp, error> value::as<timestamp>() const;
template std::expected<data, error> value::as<data>() const;

template const boolean* value::get_if<boolean>() const& noexcept;
template const number* value::get_if<number>() const& noexcept;
template const string* value::get_if<string>() const& noexcept;
template const array* value::get_if<array>() const& noexcept;
template const dictionary* value::get_if<dictionary>() const& noexcept;
template const timestamp* value::get_if<timestamp>() const& noexcept;
template const data* value::get_if<data>() const& noexcept;

}  // namespace dross
