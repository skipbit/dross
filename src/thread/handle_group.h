#pragma once

#include <memory>
#include <utility>

// How a timer and an io_source stop when the last handle to them goes,
// although their loop refers to them too.
namespace dross {

// Hides a declaration from the library's exported symbol table, as
// poller.h does.
#if defined(__GNUC__) || defined(__clang__)
#define DROSS_HANDLE_GROUP_HIDDEN __attribute__((visibility("hidden")))
#else
#define DROSS_HANDLE_GROUP_HIDDEN
#endif

// The handles to one Storage, whose invalidate() is called when the last of
// them goes.
template <typename Storage>
class DROSS_HANDLE_GROUP_HIDDEN handle_group final {
public:
    // The pointer the first handle to store holds, and the others copy. It
    // shares an owner rather than store itself, so the loop's own reference
    // to store does not count as a handle. Called once, before store is
    // installed on its loop.
    [[nodiscard]] std::shared_ptr<Storage> first(const std::shared_ptr<Storage>& store)
    {
        std::shared_ptr<Storage> handle{ std::make_shared<owner>(store), store.get() };
        _handle = handle;
        return handle;
    }

    // A handle for the length of a call. Empty once the last handle has gone.
    [[nodiscard]] std::shared_ptr<Storage> lock() const
    {
        return _handle.lock();
    }

private:
    // Owned by every handle, and only by them; invalidates the store when the
    // last one goes.
    class owner final {
    public:
        explicit owner(std::shared_ptr<Storage> store) noexcept
            : _store{ std::move(store) }
        {
        }

        owner(const owner& other) = delete;
        owner(owner&& other) = delete;
        owner& operator=(const owner& other) = delete;
        owner& operator=(owner&& other) = delete;

        ~owner()
        {
            _store->invalidate();
        }

    private:
        const std::shared_ptr<Storage> _store;
    };

    // Shares the owner. Written once, by first(), before the loop knows the
    // store, and only read after, so it needs no lock.
    std::weak_ptr<Storage> _handle;
};

#undef DROSS_HANDLE_GROUP_HIDDEN

}  // namespace dross
