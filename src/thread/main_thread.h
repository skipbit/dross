#pragma once

#include <atomic>
#include <memory>

// Which thread is the process's main one, and what the library keeps for it.
namespace dross {

#if defined(__GNUC__) || defined(__clang__)
#define DROSS_MAIN_THREAD_HIDDEN __attribute__((visibility("hidden")))
#else
#define DROSS_MAIN_THREAD_HIDDEN
#endif

// native::is_main_thread(), cached per thread, since asking costs a system
// call. In the child of a fork() the thread that forked is the main one,
// whichever it was in the parent.
//
// fork() puts what the library keeps right only once this has been called in
// the process, so every main_thread_slot is filled, and every loop and record
// of a thread is made, after a call to this. Throws std::bad_alloc when there
// was no memory to have fork() call the library.
DROSS_MAIN_THREAD_HIDDEN bool on_main_thread();

// The one Storage the process keeps for its main thread: empty until it is
// first asked for, and never destroyed, as a thread still running when the
// program ends would otherwise reach a destroyed one. The pointer keeps it
// reachable, so a leak checker does not report it.
//
// Needs no lock, so the child of a fork() can change it whatever the
// parent's other threads were doing.
template <typename Storage>
class DROSS_MAIN_THREAD_HIDDEN main_thread_slot final {
public:
    using pointer = const std::shared_ptr<Storage>*;

    // nullptr while the slot is empty.
    [[nodiscard]] pointer peek() const noexcept
    {
        return _kept.load(std::memory_order_acquire);
    }

    // Keeps made if the slot is empty, and returns what the slot holds.
    pointer keep(std::shared_ptr<Storage> made)
    {
        auto offered = std::make_unique<const std::shared_ptr<Storage>>(std::move(made));
        pointer kept = nullptr;
        if (_kept.compare_exchange_strong(kept, offered.get(), std::memory_order_acq_rel, std::memory_order_acquire)) {
            kept = offered.release();
        }
        return kept;
    }

    // Deletes mine, unless it is the pointer the slot holds. In the child of a
    // fork() the slot takes over the pointer the forking thread made, so that
    // one stays.
    void discard_unless_kept(pointer mine) const noexcept
    {
        if (mine != peek()) {
            delete mine;
        }
    }

    // Puts other in the slot, or empties it. What it held is left as it is.
    // For the child of a fork(), before it has another thread.
    void replace(pointer other) noexcept
    {
        _kept.store(other, std::memory_order_release);
    }

private:
    std::atomic<pointer> _kept{ nullptr };
};

#undef DROSS_MAIN_THREAD_HIDDEN

}  // namespace dross
