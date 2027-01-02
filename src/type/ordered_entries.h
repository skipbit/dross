#pragma once

#include "dross/type/value.h"

#include <cstddef>
#include <map>
#include <string>
#include <utility>

namespace dross {

// Hides a declaration from the library's exported symbol table, as
// deadline.h does.
#if defined(__GNUC__) || defined(__clang__)
#define DROSS_ORDERED_ENTRIES_HIDDEN __attribute__((visibility("hidden")))
#else
#define DROSS_ORDERED_ENTRIES_HIDDEN
#endif

/**
 * @brief The entries of a dictionary, found by key and visited in the order
 * they were added.
 *
 * An entry stays at its address until the entries are cleared or destroyed,
 * also when they are moved or swapped into another object.
 */
class DROSS_ORDERED_ENTRIES_HIDDEN ordered_entries final {
public:
    struct slot;
    using entry = std::pair<const std::string, slot>;

    struct slot final {
        slot() = default;
        // A copy of the value and its place, which no entry follows yet.
        slot(const slot& other);
        slot(slot&&) = delete;
        slot& operator=(const slot&) = delete;
        slot& operator=(slot&&) = delete;
        ~slot() = default;

        value held;

    private:
        friend class ordered_entries;

        // How many entries were added before this one. The places run from 0
        // without gaps, which copying relies on.
        std::size_t _place{ 0 };
        entry* _next{ nullptr };
    };

    ordered_entries() = default;
    ordered_entries(const ordered_entries& other);
    ordered_entries(ordered_entries&&) = delete;
    ordered_entries& operator=(const ordered_entries& other);
    ordered_entries& operator=(ordered_entries&&) = delete;
    ~ordered_entries() = default;

    // The entry added first, or nullptr when there is none.
    [[nodiscard]] entry* first() const noexcept;

    // What follows the entry added last, which is always nullptr.
    [[nodiscard]] entry* past_last() const noexcept;

    // The entry added after the given one, or nullptr when there is none.
    [[nodiscard]] static entry* after(const entry& current) noexcept;

    [[nodiscard]] bool contains(const std::string& key) const;
    [[nodiscard]] bool empty() const noexcept;
    [[nodiscard]] std::size_t size() const noexcept;

    // Throws std::out_of_range when there is no such key.
    [[nodiscard]] value& at(const std::string& key);
    [[nodiscard]] const value& at(const std::string& key) const;

    // Adds a null value at the end when there is no such key.
    value& operator[](const std::string& key);

    void clear() noexcept;
    void swap(ordered_entries& other) noexcept;

    // Whether both hold the same keys with equal values, in any order.
    bool operator==(const ordered_entries& other) const;

private:
    // Puts an entry of the map at the end of the order.
    void link(entry& next) noexcept;

    std::map<std::string, slot> _by_key;
    entry* _first{ nullptr };
    entry* _last{ nullptr };
};

#undef DROSS_ORDERED_ENTRIES_HIDDEN

}  // namespace dross
