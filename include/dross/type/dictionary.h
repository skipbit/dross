#pragma once

// For a dictionary to bring every conversion to and from a value.
#include "dross/type/array.h"
#include "dross/type/value.h"

#include <algorithm>
#include <concepts>
#include <expected>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace dross {

/**
 * @brief Key-value container for string keys and value objects.
 *
 * The dictionary class provides an associative container that maps string keys
 * to value objects. It supports standard dictionary operations like key lookup,
 * insertion, and iteration, making it suitable for configuration data, JSON-like
 * structures, and dynamic object representations.
 *
 * Key features:
 * - String-to-value mapping with efficient lookup
 * - Value semantics (copyable and assignable)
 * - Iteration in the order the keys were added
 * - Dynamic sizing with automatic memory management
 * - Type-safe element access
 * - Thread-safe for read operations
 *
 * Performance characteristics:
 * - Key lookup: O(log n) or better depending on implementation
 * - Insertion: O(log n) or better
 * - Iteration: O(n) to visit all elements
 * - Memory usage: Proportional to number of key-value pairs
 *
 * Order:
 * - Entries are visited, and written by dross::toml, dross::json and dross::cbor, in the
 *   order their keys were added. Assigning to a key that is there keeps its
 *   place
 * - Comparing ignores the order
 *
 * Nesting:
 * - Values can nest to any depth: copying, assigning, comparing and
 *   destroying them does not use more of the stack the deeper they go
 *
 * Thread safety:
 * - Const operations are thread-safe
 * - Non-const operations require external synchronization
 *
 * @code
 * // Basic usage
 * dross::dictionary config;
 * config["host"] = dross::value{dross::string{"localhost"}};
 * config["port"] = dross::value{dross::number{8080}};
 * config["ssl"] = dross::value{dross::string{"true"}};
 *
 * // Key checking and access
 * if (config.contains("timeout")) {
 *     auto timeout = config["timeout"];
 * }
 *
 * // Iteration
 * for (const auto& [key, val] : config) {
 *     // Process each key-value pair
 * }
 *
 * // Size checking
 * if (!config.empty()) {
 *     size_t count = config.size();
 * }
 * @endcode
 */
class dictionary final {
public:
    /**
     * @brief Default constructor creating an empty dictionary.
     */
    dictionary();

    /**
     * @brief Copy constructor.
     * @param other The dictionary to copy from
     */
    dictionary(const dictionary& other);

    /**
     * @brief Move constructor.
     * @param other The dictionary to move from
     */
    dictionary(dictionary&& other) noexcept;

    /**
     * @brief Destructor.
     */
    ~dictionary();

    /**
     * @brief Test equality with another dictionary.
     * @param other The dictionary to compare with
     * @return true if both dictionaries contain the same key-value pairs, in
     *         any order
     */
    [[nodiscard]] bool equals(const dictionary& other) const;

    /**
     * @brief Check if a key exists in the dictionary.
     * @param key The key to search for
     * @return true if the key exists, false otherwise
     */
    [[nodiscard]] bool contains(const std::string& key) const;

    /**
     * @brief Check if the dictionary is empty.
     * @return true if the dictionary contains no key-value pairs
     */
    [[nodiscard]] bool empty() const;

    /**
     * @brief Get the number of key-value pairs in the dictionary.
     * @return The number of entries currently stored
     */
    [[nodiscard]] size_t size() const;

    /**
     * @brief Equality comparison operator.
     * @param other The dictionary to compare with
     * @return true if dictionaries are equal
     */
    bool operator==(const dictionary& other) const;

    /**
     * @brief Inequality comparison operator.
     * @param other The dictionary to compare with
     * @return true if dictionaries are not equal
     */
    bool operator!=(const dictionary& other) const;

    /**
     * @brief Copy assignment operator.
     * @param other The dictionary to assign from
     * @return Reference to this dictionary
     */
    dictionary& operator=(const dictionary& other);

    /**
     * @brief Move assignment operator.
     * @param other The dictionary to move from
     * @return Reference to this dictionary
     */
    dictionary& operator=(dictionary&& other) noexcept;

    /**
     * @brief Access or create a value by key (non-const version).
     * @param key The key to access or create
     * @return Reference to the value associated with the key
     *
     * If the key doesn't exist, a new entry is created at the end with a
     * default value. References to the other entries, and iterators, stay
     * valid. A loop over the dictionary visits the entries added during it
     * too, so one that adds an entry on every step does not end.
     */
    value& operator[](const std::string& key);

    /**
     * @brief Access a value by key (const version).
     * @param key The key to access
     * @return Const reference to the value associated with the key
     * @throws std::out_of_range if the key doesn't exist
     */
    const value& operator[](const std::string& key) const;

    /**
     * @brief Get a reference to the value under a key, without adding one.
     * @param key The key to access
     * @return Reference to the value under the key
     * @throws std::out_of_range if the key doesn't exist
     */
    value& value_for(const std::string& key);

    /**
     * @brief Get a const reference to the value under a key.
     * @param key The key to access
     * @return Const reference to the value under the key
     * @throws std::out_of_range if the key doesn't exist
     */
    [[nodiscard]] const value& value_for(const std::string& key) const;

    class iterator;
    class const_iterator;

    /**
     * @brief Get an iterator to the beginning of the dictionary.
     * @return Iterator pointing to the first key-value pair
     */
    iterator begin();

    /**
     * @brief Get an iterator to the end of the dictionary.
     * @return Iterator pointing past the last key-value pair
     */
    iterator end();

    /**
     * @brief Get a const iterator to the beginning of the dictionary.
     * @return Const iterator pointing to the first key-value pair
     */
    [[nodiscard]] const_iterator begin() const;

    /**
     * @brief Get a const iterator to the end of the dictionary.
     * @return Const iterator pointing past the last key-value pair
     */
    [[nodiscard]] const_iterator end() const;

    /**
     * @brief Get a const iterator to the beginning of the dictionary.
     * @return Const iterator pointing to the first key-value pair
     */
    [[nodiscard]] const_iterator cbegin() const;

    /**
     * @brief Get a const iterator to the end of the dictionary.
     * @return Const iterator pointing past the last key-value pair
     */
    [[nodiscard]] const_iterator cend() const;

private:
    class storage;
    std::unique_ptr<storage> _store;
};

/**
 * @brief Forward iterator for dictionary key-value pairs.
 *
 * Provides iterator interface for traversing dictionary entries.
 * Each dereferenced iterator returns a pair of key and value references.
 * value_type is a pair of copies, so an element kept as a value_type, such
 * as through std::iter_value_t, does not change with the dictionary.
 *
 * The pair is returned by value, so the iterator models std::forward_iterator
 * but declares std::input_iterator_tag as its iterator_category, and has no
 * pointer type, as the standard range adaptors do.
 */
class dictionary::iterator final {
public:
    using value_type = std::pair<std::string, value>;
    using difference_type = std::ptrdiff_t;
    using pointer = void;
    using reference = std::pair<const std::string&, value&>;
    using iterator_concept = std::forward_iterator_tag;
    using iterator_category = std::input_iterator_tag;

    /**
     * @brief Default constructor. Default-constructed iterators compare equal.
     */
    iterator();

    /**
     * @brief Copy constructor.
     * @param other The iterator to copy from
     */
    iterator(const iterator& other);

    /**
     * @brief Copy assignment operator.
     * @param other The iterator to copy from
     * @return Reference to this iterator
     */
    iterator& operator=(const iterator& other);

    /**
     * @brief Move constructor.
     * @param other The iterator to move from
     *
     * other is left equal to a default-constructed iterator.
     */
    iterator(iterator&& other) noexcept;

    /**
     * @brief Move assignment operator.
     * @param other The iterator to move from
     * @return Reference to this iterator
     *
     * other is left holding this iterator's former position.
     */
    iterator& operator=(iterator&& other) noexcept;

    /**
     * @brief Destructor.
     */
    ~iterator();

    /**
     * @brief Pre-increment operator.
     * @return Reference to this iterator after incrementing
     */
    iterator& operator++();

    /**
     * @brief Post-increment operator.
     * @return Copy of this iterator before incrementing
     */
    iterator operator++(int);

    /**
     * @brief Dereference operator.
     * @return Pair containing key and value references
     */
    reference operator*() const;

    /**
     * @brief Equality comparison operator. != is derived from it.
     * @param lhs The iterator to compare
     * @param rhs The iterator to compare with
     * @return true if iterators point to the same element
     */
    friend bool operator==(const iterator& lhs, const iterator& rhs);

private:
    friend class dictionary;
    friend class const_iterator;
    class impl;
    explicit iterator(std::unique_ptr<impl>);

    std::unique_ptr<impl> _impl;
};

/**
 * @brief Const forward iterator for dictionary key-value pairs.
 *
 * Provides read-only iterator interface for traversing dictionary entries.
 * Each dereferenced iterator returns a pair of const key and value references.
 * value_type is a pair of copies, the same as for iterator.
 *
 * The pair is returned by value, so the iterator models std::forward_iterator
 * but declares std::input_iterator_tag as its iterator_category, and has no
 * pointer type, as the standard range adaptors do.
 */
class dictionary::const_iterator final {
public:
    using value_type = std::pair<std::string, value>;
    using difference_type = std::ptrdiff_t;
    using pointer = void;
    using reference = std::pair<const std::string&, const value&>;
    using iterator_concept = std::forward_iterator_tag;
    using iterator_category = std::input_iterator_tag;

    /**
     * @brief Default constructor. Default-constructed iterators compare equal.
     */
    const_iterator();

    /**
     * @brief Copy constructor.
     * @param other The const_iterator to copy from
     */
    const_iterator(const const_iterator& other);

    /**
     * @brief Converting constructor from a mutable iterator.
     * @param other The iterator to convert, pointing to the same element
     */
    const_iterator(const iterator& other);

    /**
     * @brief Copy assignment operator.
     * @param other The const_iterator to copy from
     * @return Reference to this iterator
     */
    const_iterator& operator=(const const_iterator& other);

    /**
     * @brief Move constructor.
     * @param other The const_iterator to move from
     *
     * other is left equal to a default-constructed const_iterator.
     */
    const_iterator(const_iterator&& other) noexcept;

    /**
     * @brief Move assignment operator.
     * @param other The const_iterator to move from
     * @return Reference to this iterator
     *
     * other is left holding this iterator's former position.
     */
    const_iterator& operator=(const_iterator&& other) noexcept;

    /**
     * @brief Destructor.
     */
    ~const_iterator();

    /**
     * @brief Pre-increment operator.
     * @return Reference to this iterator after incrementing
     */
    const_iterator& operator++();

    /**
     * @brief Post-increment operator.
     * @return Copy of this iterator before incrementing
     */
    const_iterator operator++(int);

    /**
     * @brief Dereference operator.
     * @return Pair containing const key and value references
     */
    reference operator*() const;

    /**
     * @brief Equality comparison operator.
     *
     * Either side can be an iterator, which converts to a const_iterator.
     * != is derived from it.
     *
     * @param lhs The const_iterator to compare
     * @param rhs The const_iterator to compare with
     * @return true if iterators point to the same element
     */
    friend bool operator==(const const_iterator& lhs, const const_iterator& rhs);

private:
    friend class dictionary;
    class impl;
    explicit const_iterator(std::unique_ptr<impl>);

    std::unique_ptr<impl> _impl;
};

/**
 * @brief The conversion of std::map and std::unordered_map keyed by
 * std::string, held as a dictionary.
 *
 * to_value() adds the keys in sorted order, so maps that are equal give
 * dictionaries that are written the same way.
 *
 * from_value() fails with value_errc::kind_mismatch when the value is not a
 * dictionary, and with the error of the first entry that does not convert.
 */
template <typename M>
    requires(std::same_as<M, std::map<std::string, typename M::mapped_type>>
             || std::same_as<M, std::unordered_map<std::string, typename M::mapped_type>>)
            && value_convertible_type<typename M::mapped_type>
struct value_traits<M> {
    static value to_value(const M& object)
    {
        std::vector<const typename M::value_type*> entries;
        entries.reserve(object.size());
        for (const auto& entry : object) {
            entries.push_back(&entry);
        }
        if constexpr (std::same_as<M, std::unordered_map<std::string, typename M::mapped_type>>) {
            std::ranges::sort(entries, [](const auto* lhs, const auto* rhs) {
                return lhs->first < rhs->first;
            });
        }

        dictionary result;
        for (const auto* entry : entries) {
            result[entry->first] = value_traits<typename M::mapped_type>::to_value(entry->second);
        }
        return result;
    }

    static std::expected<M, error> from_value(const value& held)
    {
        const auto* const found = held.get_if<dictionary>();
        if (found == nullptr) {
            return std::unexpected(value_errc::kind_mismatch);
        }
        M result;
        for (const auto& [key, element] : *found) {
            auto converted = value_traits<typename M::mapped_type>::from_value(element);
            if (! converted) {
                return std::unexpected(std::move(converted).error());
            }
            result.emplace(key, std::move(*converted));
        }
        return result;
    }
};

}  // namespace dross
