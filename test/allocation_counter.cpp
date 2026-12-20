#include "allocation_counter.h"

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <new>

namespace {

struct counted final {
    std::atomic<long> allocations{ 0 };
    std::atomic<long> deallocations{ 0 };
    // How many more allocations succeed before one throws std::bad_alloc,
    // which puts it back to -1; -1 never throws.
    std::atomic<long> allocations_left{ -1 };
};

// Constant-initialised, so that counting works before and after main().
counted& counts() noexcept
{
    static constinit counted kept;
    return kept;
}

}  // namespace

namespace dross_test {

long allocations() noexcept
{
    return counts().allocations.load();
}

long deallocations() noexcept
{
    return counts().deallocations.load();
}

void fail_allocation_after(long count) noexcept
{
    counts().allocations_left.store(count);
}

}  // namespace dross_test

// NOLINTBEGIN(cppcoreguidelines-no-malloc,hicpp-no-malloc): the replacements of operator new and delete cannot use them
void* operator new(std::size_t size)
{
    counts().allocations.fetch_add(1);
    if ((counts().allocations_left.load() >= 0) && (counts().allocations_left.fetch_sub(1) == 0)) {
        throw std::bad_alloc();
    }
    if (void* p = std::malloc((size != 0) ? size : 1)) {
        return p;
    }
    throw std::bad_alloc();
}

// The nothrow forms are replaced too, so that memory is never freed by an
// operator delete from another allocator.
void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    counts().allocations.fetch_add(1);
    return std::malloc((size != 0) ? size : 1);
}

void operator delete(void* p) noexcept
{
    counts().deallocations.fetch_add(1);
    std::free(p);
}

void operator delete(void* p, std::size_t) noexcept
{
    counts().deallocations.fetch_add(1);
    std::free(p);
}

void operator delete(void* p, const std::nothrow_t&) noexcept
{
    counts().deallocations.fetch_add(1);
    std::free(p);
}
// NOLINTEND(cppcoreguidelines-no-malloc,hicpp-no-malloc)
