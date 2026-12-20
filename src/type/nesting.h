#pragma once

#include "dross/type/value.h"

#include <memory>
#include <vector>

// Copies, assigns, compares and destroys what arrays and dictionaries hold
// without using more of the stack the deeper they nest. Each operation
// recurses down to kMaximumRecursion levels, which costs nothing extra, and
// what lies deeper is put off until the outermost call takes it up in a loop.
namespace dross::nesting {

// Hides a declaration from the library's exported symbol table, as
// deadline.h does: this header is never installed, so nothing outside the
// library names it, and this keeps it off nm -D's output as well.
#if defined(__GNUC__) || defined(__clang__)
#define DROSS_NESTING_HIDDEN __attribute__((visibility("hidden")))
#else
#define DROSS_NESTING_HIDDEN
#endif

constexpr int kMaximumRecursion = 64;

/**
 * @brief What the storage of an array and of a dictionary have in common.
 *
 * The storage holds its values in a member named contents, and its
 * has_containers() tells whether any of them is an array or a dictionary.
 */
class DROSS_NESTING_HIDDEN node {
public:
    node() = default;
    node(const node&) = delete;
    node(node&&) = delete;
    node& operator=(const node&) = delete;
    node& operator=(node&&) = delete;
    virtual ~node() = default;

private:
    friend void destroy(std::unique_ptr<node> unwanted) noexcept;

    // Links the nodes waiting to be destroyed, so that destroying never
    // allocates memory.
    node* _next{ nullptr };
};

struct DROSS_NESTING_HIDDEN copy_job final {
    node* to;
    const node* from;
    void (*run)(node& to, const node& from);
};

struct DROSS_NESTING_HIDDEN comparison_job final {
    const node* lhs;
    const node* rhs;
    bool (*run)(const node& lhs, const node& rhs);
};

/**
 * @brief How deep the calling thread is in each operation, and what it put off.
 *
 * It has no destructor to run, so a value destroyed while the thread or the
 * program ends can still use it.
 */
struct DROSS_NESTING_HIDDEN progress final {
    int copying{ 0 };
    int comparing{ 0 };
    int destroying{ 0 };
    std::vector<copy_job>* copies{ nullptr };
    std::vector<comparison_job>* comparisons{ nullptr };
    node* unwanted{ nullptr };
};

DROSS_NESTING_HIDDEN progress& current() noexcept;

/**
 * @brief Counts one level of an operation while it is in scope.
 */
class DROSS_NESTING_HIDDEN level final {
public:
    explicit level(int& depth) noexcept
        : _depth(depth)
    {
        ++_depth;
    }

    level(const level&) = delete;
    level(level&&) = delete;
    level& operator=(const level&) = delete;
    level& operator=(level&&) = delete;

    ~level()
    {
        --_depth;
    }

    [[nodiscard]] bool outermost() const noexcept
    {
        return (_depth == 1);
    }

private:
    int& _depth;
};

/**
 * @brief Destroys a node and everything below it. It allocates no memory.
 */
DROSS_NESTING_HIDDEN void destroy(std::unique_ptr<node> unwanted) noexcept;

/**
 * @brief Tells whether a value holds an array or a dictionary.
 */
[[nodiscard]] DROSS_NESTING_HIDDEN bool is_container(const value& v) noexcept;

/**
 * @brief Makes a copy of a storage and everything below it.
 */
template <typename Storage>
DROSS_NESTING_HIDDEN std::unique_ptr<Storage> copy(const Storage& from)
{
    auto& now = current();
    auto to = std::make_unique<Storage>();
    if (now.copying >= kMaximumRecursion) {
        now.copies->push_back({ to.get(), &from, [](node& t, const node& f) {
            static_cast<Storage&>(t).contents = static_cast<const Storage&>(f).contents;
        } });
        return to;
    }

    std::vector<copy_job> put_off;
    const level here(now.copying);
    if (here.outermost()) {
        now.copies = &put_off;
    }
    to->contents = from.contents;
    // Only the outermost call has anything here.
    while (! put_off.empty()) {
        const auto job = put_off.back();
        put_off.pop_back();
        job.run(*job.to, *job.from);
    }
    return to;
}

/**
 * @brief Copies what one storage holds into another.
 *
 * Either storage may lie inside the other, so what is there is reused only
 * when neither holds a container. Otherwise the copy is complete before
 * anything is replaced.
 */
template <typename Storage>
DROSS_NESTING_HIDDEN void assign(Storage& to, const Storage& from)
{
    if (&to == &from) {
        return;
    }
    if (to.has_containers() || from.has_containers()) {
        to.contents.swap(copy(from)->contents);
    } else {
        to.contents = from.contents;
    }
}

/**
 * @brief Tells whether two storages hold equal values all the way down.
 */
template <typename Storage>
DROSS_NESTING_HIDDEN bool equal(const Storage& lhs, const Storage& rhs)
{
    auto& now = current();
    if (now.comparing >= kMaximumRecursion) {
        now.comparisons->push_back({ &lhs, &rhs, [](const node& l, const node& r) {
            return static_cast<const Storage&>(l).contents == static_cast<const Storage&>(r).contents;
        } });
        // The outermost call gives the answer.
        return true;
    }

    std::vector<comparison_job> put_off;
    const level here(now.comparing);
    if (here.outermost()) {
        now.comparisons = &put_off;
    }
    bool same = (lhs.contents == rhs.contents);
    // Only the outermost call has anything here.
    while (same && (! put_off.empty())) {
        const auto job = put_off.back();
        put_off.pop_back();
        same = job.run(*job.lhs, *job.rhs);
    }
    return same;
}

#undef DROSS_NESTING_HIDDEN

}  // namespace dross::nesting
