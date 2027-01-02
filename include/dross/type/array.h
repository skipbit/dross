#pragma once

#include "dross/type/value.h"

#include <expected>
#include <initializer_list>
#include <memory>
#include <utility>
#include <vector>

namespace dross {

/**
 * @brief Dynamic array container for value objects with iterator support.
 *
 * The array class provides a dynamic container that can hold any number of
 * value objects. It supports standard container operations like iteration,
 * indexing, and modification, making it suitable for building complex data
 * structures and APIs that need flexible arrays.
 *
 * Key features:
 * - Dynamic sizing with automatic memory management
 * - Value semantics (copyable and assignable)
 * - Range-based for loop support through iterators
 * - Type-safe element access
 * - Efficient append and removal operations
 * - Thread-safe for read operations
 *
 * Performance characteristics:
 * - Element access: O(1) by index
 * - Append operations: Amortized O(1)
 * - Search operations: O(n) linear scan
 * - Memory usage: Proportional to number of elements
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
 * dross::array numbers = {dross::value{1}, dross::value{2}, dross::value{3}};
 *
 * // Adding elements
 * numbers.append(dross::value{4});
 *
 * // Iteration
 * for (const auto& item : numbers) {
 *     // Process each value
 * }
 *
 * // Access by index
 * dross::value& first = numbers[0];
 *
 * // Search and removal
 * size_t pos = numbers.index_of(dross::value{2});
 * numbers.remove(dross::value{2});
 * @endcode
 */
class array final {
public:
    class iterator;
    class const_iterator;

    /**
     * @brief Default constructor creating an empty array.
     */
    array();

    /**
     * @brief Copy constructor.
     * @param other The array to copy from
     */
    array(const array& other);

    /**
     * @brief Move constructor.
     * @param other The array to move from
     */
    array(array&& other) noexcept;

    /**
     * @brief Construct from initializer list.
     * @param values Initializer list of values to populate the array
     *
     * Allows convenient array creation with brace initialization.
     */
    array(const std::initializer_list<value>& values);

    /**
     * @brief Destructor.
     */
    ~array();

    /**
     * @brief Check if the array is empty.
     * @return true if the array contains no elements, false otherwise
     */
    [[nodiscard]] bool empty() const;

    /**
     * @brief Get the number of elements in the array.
     * @return The number of elements currently stored
     */
    [[nodiscard]] size_t length() const;

    /**
     * @brief Test equality with another array.
     * @param other The array to compare with
     * @return true if both arrays contain the same elements in the same order
     */
    [[nodiscard]] bool equals(const array& other) const;

    /**
     * @brief Find the index of the first occurrence of a value.
     * @param val The value to search for
     * @return The index of the first occurrence, or SIZE_MAX if not found
     */
    [[nodiscard]] size_t index_of(const value& val) const;

    /**
     * @brief Get a reference to the value at the specified index.
     * @param index The index to access
     * @return Reference to the value at the given index
     * @throws std::out_of_range if index is out of bounds
     */
    value& value_at(size_t index);

    /**
     * @brief Get a const reference to the value at the specified index.
     * @param index The index to access
     * @return Const reference to the value at the given index
     * @throws std::out_of_range if index is out of bounds
     */
    [[nodiscard]] const value& value_at(size_t index) const;

    /**
     * @brief Append a value to the end of the array.
     * @param val The value to append
     */
    void append(const value& val);

    /**
     * @brief Append a value to the end of the array, taking its contents.
     * @param val The value to append
     */
    void append(value&& val);

    /**
     * @brief Append a range of values from iterators.
     * @param first Iterator pointing to the beginning of the range
     * @param last Iterator pointing to the end of the range
     */
    void append(const iterator& first, const iterator& last);

    /**
     * @brief Append a range of values from const iterators.
     * @param first Const iterator pointing to the beginning of the range
     * @param last Const iterator pointing to the end of the range
     */
    void append(const const_iterator& first, const const_iterator& last);

    /**
     * @brief Remove every occurrence of a value from the array.
     * @param val The value to remove
     *
     * The remaining elements keep their order. If the value is not found,
     * the array remains unchanged.
     */
    void remove(const value& val);

    /**
     * @brief Get an iterator to the beginning of the array.
     * @return Iterator pointing to the first element
     */
    iterator begin();

    /**
     * @brief Get an iterator to the end of the array.
     * @return Iterator pointing past the last element
     */
    iterator end();

    /**
     * @brief Get a const iterator to the beginning of the array.
     * @return Const iterator pointing to the first element
     */
    [[nodiscard]] const_iterator begin() const;

    /**
     * @brief Get a const iterator to the end of the array.
     * @return Const iterator pointing past the last element
     */
    [[nodiscard]] const_iterator end() const;

    /**
     * @brief Get a const iterator to the beginning of the array.
     * @return Const iterator pointing to the first element
     */
    [[nodiscard]] const_iterator cbegin() const;

    /**
     * @brief Get a const iterator to the end of the array.
     * @return Const iterator pointing past the last element
     */
    [[nodiscard]] const_iterator cend() const;

    /**
     * @brief Equality comparison operator.
     * @param other The array to compare with
     * @return true if arrays are equal
     */
    bool operator==(const array& other) const;

    /**
     * @brief Inequality comparison operator.
     * @param other The array to compare with
     * @return true if arrays are not equal
     */
    bool operator!=(const array& other) const;

    /**
     * @brief Copy assignment operator.
     * @param other The array to assign from
     * @return Reference to this array
     */
    array& operator=(const array& other);

    /**
     * @brief Move assignment operator.
     * @param other The array to move from
     * @return Reference to this array
     */
    array& operator=(array&& other) noexcept;

    /**
     * @brief Access element by index (const version).
     * @param index The index to access
     * @return Const reference to the value at the given index
     * @throws std::out_of_range if index is out of bounds
     */
    const value& operator[](size_t index) const&;

    /**
     * @brief Access element by index (non-const version).
     * @param index The index to access
     * @return Reference to the value at the given index
     * @throws std::out_of_range if index is out of bounds
     */
    value& operator[](size_t index) &;

private:
    class storage;
    std::unique_ptr<storage> _store;
};

/**
 * @brief Forward iterator for array elements.
 *
 * Provides standard iterator interface for traversing array elements.
 * Supports range-based for loops and standard library algorithms.
 */
class array::iterator final {
public:
    using value_type = value;
    using difference_type = std::ptrdiff_t;
    using pointer = value*;
    using reference = value&;
    using iterator_category = std::forward_iterator_tag;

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
     * @return Reference to the current element
     */
    value& operator*() const;

    /**
     * @brief Equality comparison operator. != is derived from it.
     * @param lhs The iterator to compare
     * @param rhs The iterator to compare with
     * @return true if iterators point to the same element
     */
    friend bool operator==(const iterator& lhs, const iterator& rhs);

private:
    friend class array;
    friend class const_iterator;
    class impl;
    explicit iterator(std::unique_ptr<impl>);

    std::unique_ptr<impl> _impl;
};

/**
 * @brief Const forward iterator for array elements.
 *
 * Provides read-only iterator interface for traversing array elements.
 * Supports range-based for loops and standard library algorithms.
 */
class array::const_iterator final {
public:
    using value_type = value;
    using difference_type = std::ptrdiff_t;
    using pointer = const value*;
    using reference = const value&;
    using iterator_category = std::forward_iterator_tag;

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
     * @return Const reference to the current element
     */
    const value& operator*() const;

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
    friend class array;
    class impl;
    explicit const_iterator(std::unique_ptr<impl>);

    std::unique_ptr<impl> _impl;
};

/**
 * @brief The conversion of std::vector, held as an array.
 *
 * from_value() fails with value_errc::kind_mismatch when the value is not an
 * array, and with the error of the first element that does not convert.
 */
template <value_convertible_type T>
struct value_traits<std::vector<T>> {
    static value to_value(const std::vector<T>& object)
    {
        array result;
        for (const auto& element : object) {
            result.append(value_traits<T>::to_value(element));
        }
        return result;
    }

    static std::expected<std::vector<T>, error> from_value(const value& held)
    {
        const auto* const found = held.get_if<array>();
        if (found == nullptr) {
            return std::unexpected(value_errc::kind_mismatch);
        }
        std::vector<T> result;
        result.reserve(found->length());
        for (const auto& element : *found) {
            auto converted = value_traits<T>::from_value(element);
            if (! converted) {
                return std::unexpected(std::move(converted).error());
            }
            result.push_back(std::move(*converted));
        }
        return result;
    }
};

}  // namespace dross
