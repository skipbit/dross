#include "dross/type/dictionary.h"

#include "dross/type/value.h"
#include "type/nesting.h"
#include "type/ordered_entries.h"

#include <cstddef>
#include <memory>
#include <string>
#include <utility>

namespace dross {

// Hidden from the library's exported symbol table, as the node and the
// entries they are built on are.
#if defined(__GNUC__) || defined(__clang__)
#define DROSS_DICTIONARY_HIDDEN __attribute__((visibility("hidden")))
#else
#define DROSS_DICTIONARY_HIDDEN
#endif

class DROSS_DICTIONARY_HIDDEN dictionary::storage final : public nesting::node {
public:
    ordered_entries contents;

    [[nodiscard]] bool has_containers() const
    {
        for (const auto* entry = contents.first(); entry != nullptr; entry = ordered_entries::after(*entry)) {
            if (nesting::is_container(entry->second.held)) {
                return true;
            }
        }
        return false;
    }
};

dictionary::dictionary()
    : _store(std::make_unique<storage>())
{
}

dictionary::dictionary(const dictionary& other)
    : _store(nesting::copy(*(other._store)))
{
}

// The accessors dereference _store without checking, so a moved-from dictionary
// keeps an empty storage rather than a null one.
dictionary::dictionary(dictionary&& other) noexcept
    : _store(std::move(other._store))
{
    other._store = std::make_unique<storage>();
}

dictionary::~dictionary()
{
    nesting::destroy(std::move(_store));
}

bool dictionary::equals(const dictionary& other) const
{
    return nesting::equal(*_store, *(other._store));
}

bool dictionary::contains(const std::string& key) const
{
    return _store->contents.contains(key);
}

bool dictionary::empty() const
{
    return _store->contents.empty();
}

size_t dictionary::size() const
{
    return _store->contents.size();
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
    nesting::assign(*_store, *(other._store));
    return *this;
}

dictionary& dictionary::operator=(dictionary&& other) noexcept
{
    if (this != &other) {
        // Handing our storage to the source keeps both usable without
        // allocating, and releases what it held here.
        _store.swap(other._store);
        other._store->contents.clear();
    }
    return *this;
}

value& dictionary::operator[](const std::string& key)
{
    return _store->contents[key];
}

const value& dictionary::operator[](const std::string& key) const
{
    return value_for(key);
}

value& dictionary::value_for(const std::string& key)
{
    return _store->contents.at(key);
}

const value& dictionary::value_for(const std::string& key) const
{
    return _store->contents.at(key);
}

class DROSS_DICTIONARY_HIDDEN dictionary::iterator::impl {
public:
    explicit impl(ordered_entries::entry* entry)
        : cursor(entry)
    {
    }

    // The entry pointed to, or nullptr at the end.
    ordered_entries::entry* cursor;
};

dictionary::iterator::iterator(std::unique_ptr<impl> i)
    : _impl(std::move(i))
{
}

dictionary::iterator::iterator()
    : _impl(std::make_unique<impl>(nullptr))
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
    : _impl(std::exchange(other._impl, std::make_unique<impl>(nullptr)))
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
    _impl->cursor = ordered_entries::after(*_impl->cursor);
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
    return { _impl->cursor->first, _impl->cursor->second.held };
}

bool operator==(const dictionary::iterator& lhs, const dictionary::iterator& rhs)
{
    return (lhs._impl->cursor == rhs._impl->cursor);
}

class DROSS_DICTIONARY_HIDDEN dictionary::const_iterator::impl {
public:
    explicit impl(const ordered_entries::entry* entry)
        : cursor(entry)
    {
    }

    // The entry pointed to, or nullptr at the end.
    const ordered_entries::entry* cursor;
};

dictionary::const_iterator::const_iterator(std::unique_ptr<impl> i)
    : _impl(std::move(i))
{
}

dictionary::const_iterator::const_iterator()
    : _impl(std::make_unique<impl>(nullptr))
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
    : _impl(std::exchange(other._impl, std::make_unique<impl>(nullptr)))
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
    _impl->cursor = ordered_entries::after(*_impl->cursor);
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
    return { _impl->cursor->first, _impl->cursor->second.held };
}

bool operator==(const dictionary::const_iterator& lhs, const dictionary::const_iterator& rhs)
{
    return (lhs._impl->cursor == rhs._impl->cursor);
}

dictionary::iterator dictionary::begin()
{
    return iterator(std::make_unique<iterator::impl>(_store->contents.first()));
}

dictionary::iterator dictionary::end()
{
    return iterator(std::make_unique<iterator::impl>(_store->contents.past_last()));
}

dictionary::const_iterator dictionary::begin() const
{
    return const_iterator(std::make_unique<const_iterator::impl>(_store->contents.first()));
}

dictionary::const_iterator dictionary::end() const
{
    return const_iterator(std::make_unique<const_iterator::impl>(_store->contents.past_last()));
}

dictionary::const_iterator dictionary::cbegin() const
{
    return const_iterator(std::make_unique<const_iterator::impl>(_store->contents.first()));
}

dictionary::const_iterator dictionary::cend() const
{
    return const_iterator(std::make_unique<const_iterator::impl>(_store->contents.past_last()));
}

#undef DROSS_DICTIONARY_HIDDEN

}  // namespace dross
