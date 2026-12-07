#include "dross/type/string.h"

#include <cstddef>
#include <memory>
#include <string>
#include <utility>

namespace dross {

class string::storage {
public:
    std::string buffer;

    storage() = default;
    explicit storage(std::string s)
        : buffer(std::move(s))
    {
    }
};

string::string()
    : _store(std::make_unique<storage>())
{
}

string::string(const string& other)
    : _store(std::make_unique<storage>(*(other._store)))
{
}

// The accessors dereference _store without checking, so a moved-from string
// keeps an empty storage rather than a null one.
string::string(string&& other) noexcept
    : _store(std::move(other._store))
{
    other._store = std::make_unique<storage>();
}

string::string(const std::string& s)
    : _store(std::make_unique<storage>(s))
{
}

string::string(const char* str)
    : _store(std::make_unique<storage>(str))
{
}

string::~string() = default;

bool string::starts_with(const std::string& prefix) const
{
    return (_store->buffer.compare(0, prefix.size(), prefix) == 0);
}

size_t string::length() const
{
    return _store->buffer.size();
}

bool string::equals(const string& other) const
{
    return _store->buffer == other._store->buffer;
}

bool string::equals(const std::string& s) const
{
    return _store->buffer == s;
}

bool string::equals(const char* str) const
{
    return _store->buffer == str;
}

bool string::operator==(const string& other) const
{
    return equals(other);
}

bool string::operator!=(const string& other) const
{
    return (! equals(other));
}

bool string::operator==(const std::string& s) const
{
    return equals(s);
}

bool string::operator!=(const std::string& s) const
{
    return (! equals(s));
}

bool string::operator==(const char* str) const
{
    return equals(str);
}

bool string::operator!=(const char* str) const
{
    return (! equals(str));
}

string& string::operator=(const string& other)
{
    _store->buffer = other._store->buffer;
    return *this;
}

string& string::operator=(string&& other) noexcept
{
    if (this != &other) {
        // Handing our storage to the source keeps both usable without
        // allocating. Swapping with an empty string releases the buffer that
        // storage was carrying, which assigning or clear() can leave held.
        _store.swap(other._store);
        std::string{}.swap(other._store->buffer);
    }
    return *this;
}

string& string::operator=(const std::string& s)
{
    _store->buffer = s;
    return *this;
}

string& string::operator=(const char* str)
{
    _store->buffer = str;
    return *this;
}

string& string::operator+=(const string& other)
{
    _store->buffer += other._store->buffer;
    return *this;
}

string& string::operator+=(const std::string& s)
{
    _store->buffer += s;
    return *this;
}

string& string::operator+=(const char* str)
{
    _store->buffer += str;
    return *this;
}

string::operator std::string() const
{
    return _store->buffer;
}

}  // namespace dross
