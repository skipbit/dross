#pragma once

#include <memory>
#include <utility>

// How a timer and an io_source stop when the last handle to them goes,
// although their loop refers to them too.
namespace dross {

// Hides a declaration from the library's exported symbol table, as
// poller.h does.
#if defined(__GNUC__) || defined(__clang__)
#define DROSS_FIRST_HANDLE_HIDDEN __attribute__((visibility("hidden")))
#else
#define DROSS_FIRST_HANDLE_HIDDEN
#endif

// Owned by every handle to one store, and only by them; invalidates the
// store when the last handle goes.
template <typename Storage>
class DROSS_FIRST_HANDLE_HIDDEN handle_owner final {
public:
    explicit handle_owner(std::shared_ptr<Storage> store) noexcept
        : _store{ std::move(store) }
    {
    }

    handle_owner(const handle_owner& other) = delete;
    handle_owner(handle_owner&& other) = delete;
    handle_owner& operator=(const handle_owner& other) = delete;
    handle_owner& operator=(handle_owner&& other) = delete;

    ~handle_owner()
    {
        _store->invalidate();
    }

private:
    const std::shared_ptr<Storage> _store;
};

// The pointer the first handle to store holds, and the others copy. It
// shares a handle_owner rather than store itself, so the loop's own
// reference to store does not count as a handle. Called once for a store.
template <typename Storage>
DROSS_FIRST_HANDLE_HIDDEN std::shared_ptr<Storage> first_handle_to(const std::shared_ptr<Storage>& store)
{
    return { std::make_shared<handle_owner<Storage>>(store), store.get() };
}

#undef DROSS_FIRST_HANDLE_HIDDEN

}  // namespace dross
