#include "dross/type/dictionary.h"

#include "dross/type/value.h"

#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <utility>

namespace dross {

class dictionary::storage {
public:
    std::map<std::string, dross::value> properties;
};

dictionary::dictionary()
    : _store(std::make_unique<storage>())
{
}

dictionary::dictionary(const dictionary& other)
    : _store(std::make_unique<storage>(*(other._store)))
{
}

// The accessors dereference _store without checking, so a moved-from dictionary
// keeps an empty storage rather than a null one.
dictionary::dictionary(dictionary&& other) noexcept
    : _store(std::move(other._store))
{
    other._store = std::make_unique<storage>();
}

dictionary::~dictionary() = default;

bool dictionary::equals(const dictionary& other) const
{
    return _store->properties == other._store->properties;
}

bool dictionary::contains(const std::string& key) const
{
    return _store->properties.contains(key);
}

bool dictionary::empty() const
{
    return _store->properties.empty();
}

size_t dictionary::size() const
{
    return _store->properties.size();
}

bool dictionary::operator==(const dictionary& other) const
{
    return equals(other);
}

bool dictionary::operator!=(const dictionary& other) const
{
    return (! equals(other));
}

dictionary& dictionary::operator=(const dictionary& other)
{
    _store->properties = other._store->properties;
    return *this;
}

dictionary& dictionary::operator=(dictionary&& other) noexcept
{
    if (this != &other) {
        // Handing our storage to the source keeps both usable without
        // allocating, and releases what it held here.
        _store.swap(other._store);
        other._store->properties.clear();
    }
    return *this;
}

value& dictionary::operator[](const std::string& key)
{
    return _store->properties[key];
}

const value& dictionary::operator[](const std::string& key) const
{
    return _store->properties.at(key);
}

class dictionary::iterator::impl {
public:
    explicit impl(std::map<std::string, dross::value>::iterator i)
        : cursor(i)
    {
    }

    std::map<std::string, dross::value>::iterator cursor;
};

dictionary::iterator::iterator(std::unique_ptr<impl> i)
    : _impl(std::move(i))
{
}

dictionary::iterator::iterator()
    : _impl(std::make_unique<impl>(std::map<std::string, dross::value>::iterator{}))
{
}

dictionary::iterator::iterator(const iterator& other)
    : _impl(std::make_unique<impl>(*(other._impl)))
{
}

dictionary::iterator& dictionary::iterator::operator=(const iterator& other)
{
    *_impl = *(other._impl);
    return *this;
}

dictionary::iterator::iterator(iterator&& other) noexcept
    : _impl(std::exchange(other._impl, std::make_unique<impl>(std::map<std::string, dross::value>::iterator{})))
{
}

dictionary::iterator& dictionary::iterator::operator=(iterator&& other) noexcept
{
    _impl.swap(other._impl);
    return *this;
}

dictionary::iterator::~iterator() = default;

dictionary::iterator& dictionary::iterator::operator++()
{
    ++(_impl->cursor);
    return *this;
}

dictionary::iterator dictionary::iterator::operator++(int)
{
    const iterator previous(*this);
    ++*this;
    return previous;
}

dictionary::iterator::reference dictionary::iterator::operator*() const
{
    return { _impl->cursor->first, _impl->cursor->second };
}

bool operator==(const dictionary::iterator& lhs, const dictionary::iterator& rhs)
{
    return (lhs._impl->cursor == rhs._impl->cursor);
}

class dictionary::const_iterator::impl {
public:
    explicit impl(std::map<std::string, dross::value>::const_iterator i)
        : cursor(i)
    {
    }

    std::map<std::string, dross::value>::const_iterator cursor;
};

dictionary::const_iterator::const_iterator(std::unique_ptr<impl> i)
    : _impl(std::move(i))
{
}

dictionary::const_iterator::const_iterator()
    : _impl(std::make_unique<impl>(std::map<std::string, dross::value>::const_iterator{}))
{
}

dictionary::const_iterator::const_iterator(const const_iterator& other)
    : _impl(std::make_unique<impl>(*(other._impl)))
{
}

dictionary::const_iterator::const_iterator(const iterator& other)
    : _impl(std::make_unique<impl>(other._impl->cursor))
{
}

dictionary::const_iterator& dictionary::const_iterator::operator=(const const_iterator& other)
{
    *_impl = *(other._impl);
    return *this;
}

dictionary::const_iterator::const_iterator(const_iterator&& other) noexcept
    : _impl(std::exchange(other._impl, std::make_unique<impl>(std::map<std::string, dross::value>::const_iterator{})))
{
}

dictionary::const_iterator& dictionary::const_iterator::operator=(const_iterator&& other) noexcept
{
    _impl.swap(other._impl);
    return *this;
}

dictionary::const_iterator::~const_iterator() = default;

dictionary::const_iterator& dictionary::const_iterator::operator++()
{
    ++(_impl->cursor);
    return *this;
}

dictionary::const_iterator dictionary::const_iterator::operator++(int)
{
    const const_iterator previous(*this);
    ++*this;
    return previous;
}

dictionary::const_iterator::reference dictionary::const_iterator::operator*() const
{
    return { _impl->cursor->first, _impl->cursor->second };
}

bool operator==(const dictionary::const_iterator& lhs, const dictionary::const_iterator& rhs)
{
    return (lhs._impl->cursor == rhs._impl->cursor);
}

dictionary::iterator dictionary::begin()
{
    return iterator(std::make_unique<iterator::impl>(_store->properties.begin()));
}

dictionary::iterator dictionary::end()
{
    return iterator(std::make_unique<iterator::impl>(_store->properties.end()));
}

dictionary::const_iterator dictionary::begin() const
{
    return const_iterator(std::make_unique<const_iterator::impl>(_store->properties.cbegin()));
}

dictionary::const_iterator dictionary::end() const
{
    return const_iterator(std::make_unique<const_iterator::impl>(_store->properties.cend()));
}

dictionary::const_iterator dictionary::cbegin() const
{
    return const_iterator(std::make_unique<const_iterator::impl>(_store->properties.cbegin()));
}

dictionary::const_iterator dictionary::cend() const
{
    return const_iterator(std::make_unique<const_iterator::impl>(_store->properties.cend()));
}

}  // namespace dross
