#include "type/ordered_entries.h"

#include "dross/type/value.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace dross {

ordered_entries::slot::slot(const slot& other)
    : held(other.held)
    , _place(other._place)
{
}

// Copying the map whole takes less time than adding each key again.
ordered_entries::ordered_entries(const ordered_entries& other)
    : _by_key(other._by_key)
{
    std::vector<entry*> in_order(_by_key.size());
    for (entry& copied : _by_key) {
        in_order[copied.second._place] = &copied;
    }
    for (entry* next : in_order) {
        link(*next);
    }
}

ordered_entries& ordered_entries::operator=(const ordered_entries& other)
{
    if (this != &other) {
        ordered_entries copied(other);
        swap(copied);
    }
    return *this;
}

ordered_entries::entry* ordered_entries::first() const noexcept
{
    return _first;
}

ordered_entries::entry* ordered_entries::past_last() const noexcept
{
    return (_last == nullptr) ? nullptr : _last->second._next;
}

ordered_entries::entry* ordered_entries::after(const entry& current) noexcept
{
    return current.second._next;
}

bool ordered_entries::contains(const std::string& key) const
{
    return _by_key.contains(key);
}

bool ordered_entries::empty() const noexcept
{
    return _by_key.empty();
}

std::size_t ordered_entries::size() const noexcept
{
    return _by_key.size();
}

value& ordered_entries::at(const std::string& key)
{
    return _by_key.at(key).held;
}

const value& ordered_entries::at(const std::string& key) const
{
    return _by_key.at(key).held;
}

value& ordered_entries::operator[](const std::string& key)
{
    const auto [found, added] = _by_key.try_emplace(key);
    if (added) {
        found->second._place = _by_key.size() - 1;
        link(*found);
    }
    return found->second.held;
}

void ordered_entries::clear() noexcept
{
    _by_key.clear();
    _first = nullptr;
    _last = nullptr;
}

void ordered_entries::swap(ordered_entries& other) noexcept
{
    _by_key.swap(other._by_key);
    std::swap(_first, other._first);
    std::swap(_last, other._last);
}

bool ordered_entries::operator==(const ordered_entries& other) const
{
    return std::equal(_by_key.begin(), _by_key.end(), other._by_key.begin(), other._by_key.end(), [](const entry& lhs, const entry& rhs) {
        return (lhs.first == rhs.first) && (lhs.second.held == rhs.second.held);
    });
}

void ordered_entries::link(entry& next) noexcept
{
    ((_last == nullptr) ? _first : _last->second._next) = &next;
    _last = &next;
}

}  // namespace dross
