#include "dross/type/array.h"

#include "dross/type/value.h"

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <utility>
#include <vector>

namespace dross {

class array::storage {
public:
    std::vector<value> contents;

    storage() = default;
    storage(const std::initializer_list<value>& list)
        : contents(list.begin(), list.end())
    {
    }
};

class array::iterator::impl {
public:
    explicit impl(std::vector<value>::iterator i)
        : cursor(i)
    {
    }

    std::vector<value>::iterator cursor;
};

class array::const_iterator::impl {
public:
    explicit impl(std::vector<value>::const_iterator i)
        : cursor(i)
    {
    }

    std::vector<value>::const_iterator cursor;
};

array::array()
    : _store(std::make_unique<storage>())
{
}

array::array(const array& other)
    : _store(std::make_unique<storage>(*(other._store)))
{
}

// The accessors dereference _store without checking, so a moved-from array
// keeps an empty storage rather than a null one.
array::array(array&& other) noexcept
    : _store(std::move(other._store))
{
    other._store = std::make_unique<storage>();
}

array::array(const std::initializer_list<value>& values)
    : _store(std::make_unique<storage>(values))
{
}

array::~array() = default;

bool array::empty() const
{
    return _store->contents.empty();
}

size_t array::length() const
{
    return _store->contents.size();
}

bool array::equals(const array& other) const
{
    return _store->contents == other._store->contents;
}

size_t array::index_of(const value& v) const
{
    const auto i = std::find(_store->contents.begin(), _store->contents.end(), v);
    return (i != _store->contents.end()) ? std::distance(_store->contents.begin(), i) : -1;
}

value& array::value_at(const size_t i)
{
    return _store->contents.at(i);
}

const value& array::value_at(const size_t i) const
{
    return _store->contents.at(i);
}

void array::append(const value& v)
{
    _store->contents.push_back(v);
}

void array::append(value&& v)
{
    _store->contents.push_back(std::move(v));
}

void array::append(const iterator& first, const iterator& last)
{
    std::for_each(first, last, [this](const value& v) {
        append(v);
    });
}

void array::append(const const_iterator& first, const const_iterator& last)
{
    std::for_each(first, last, [this](const value& v) {
        append(v);
    });
}

void array::remove(const value& v)
{
    std::erase(_store->contents, v);
}

array::iterator array::begin()
{
    return iterator(std::make_unique<iterator::impl>(_store->contents.begin()));
}

array::iterator array::end()
{
    return iterator(std::make_unique<iterator::impl>(_store->contents.end()));
}

array::const_iterator array::begin() const
{
    return const_iterator(std::make_unique<const_iterator::impl>(_store->contents.cbegin()));
}

array::const_iterator array::end() const
{
    return const_iterator(std::make_unique<const_iterator::impl>(_store->contents.cend()));
}

array::const_iterator array::cbegin() const
{
    return const_iterator(std::make_unique<const_iterator::impl>(_store->contents.cbegin()));
}

array::const_iterator array::cend() const
{
    return const_iterator(std::make_unique<const_iterator::impl>(_store->contents.cend()));
}

bool array::operator==(const array& other) const
{
    return equals(other);
}

bool array::operator!=(const array& other) const
{
    return (! equals(other));
}

array& array::operator=(const array& other)
{
    _store->contents = other._store->contents;
    return *this;
}

array& array::operator=(array&& other) noexcept
{
    if (this != &other) {
        // Handing our storage to the source keeps both usable without
        // allocating. Assigning an empty vector releases the buffer that
        // storage was carrying, which clear() would leave held.
        _store.swap(other._store);
        other._store->contents = std::vector<value>{};
    }
    return *this;
}

const value& array::operator[](const size_t i) const&
{
    return value_at(i);
}

value& array::operator[](const size_t i) &
{
    return value_at(i);
}

array::iterator::iterator(std::unique_ptr<impl> i)
    : _impl(std::move(i))
{
}

array::iterator::iterator()
    : _impl(std::make_unique<impl>(std::vector<value>::iterator{}))
{
}

array::iterator::iterator(const iterator& other)
    : _impl(std::make_unique<impl>(*(other._impl)))
{
}

array::iterator& array::iterator::operator=(const iterator& other)
{
    *_impl = *(other._impl);
    return *this;
}

array::iterator::iterator(iterator&& other) noexcept
    : _impl(std::exchange(other._impl, std::make_unique<impl>(std::vector<value>::iterator{})))
{
}

array::iterator& array::iterator::operator=(iterator&& other) noexcept
{
    _impl.swap(other._impl);
    return *this;
}

array::iterator::~iterator() = default;

array::iterator& array::iterator::operator++()
{
    ++(_impl->cursor);
    return *this;
}

array::iterator array::iterator::operator++(int)
{
    const iterator previous(*this);
    ++*this;
    return previous;
}

value& array::iterator::operator*() const
{
    return *(_impl->cursor);
}

bool operator==(const array::iterator& lhs, const array::iterator& rhs)
{
    return (lhs._impl->cursor == rhs._impl->cursor);
}

array::const_iterator::const_iterator(std::unique_ptr<impl> i)
    : _impl(std::move(i))
{
}

array::const_iterator::const_iterator()
    : _impl(std::make_unique<impl>(std::vector<value>::const_iterator{}))
{
}

array::const_iterator::const_iterator(const const_iterator& other)
    : _impl(std::make_unique<impl>(*(other._impl)))
{
}

array::const_iterator::const_iterator(const iterator& other)
    : _impl(std::make_unique<impl>(other._impl->cursor))
{
}

array::const_iterator& array::const_iterator::operator=(const const_iterator& other)
{
    *_impl = *(other._impl);
    return *this;
}

array::const_iterator::const_iterator(const_iterator&& other) noexcept
    : _impl(std::exchange(other._impl, std::make_unique<impl>(std::vector<value>::const_iterator{})))
{
}

array::const_iterator& array::const_iterator::operator=(const_iterator&& other) noexcept
{
    _impl.swap(other._impl);
    return *this;
}

array::const_iterator::~const_iterator() = default;

array::const_iterator& array::const_iterator::operator++()
{
    ++(_impl->cursor);
    return *this;
}

array::const_iterator array::const_iterator::operator++(int)
{
    const const_iterator previous(*this);
    ++*this;
    return previous;
}

const value& array::const_iterator::operator*() const
{
    return *(_impl->cursor);
}

bool operator==(const array::const_iterator& lhs, const array::const_iterator& rhs)
{
    return (lhs._impl->cursor == rhs._impl->cursor);
}

}  // namespace dross
