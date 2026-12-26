#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <utility>

// The callback of a timer or an io_source, which its loop calls on one
// thread while any thread may stop it.
namespace dross {

// Hides a declaration from the library's exported symbol table, as
// poller.h does.
#if defined(__GNUC__) || defined(__clang__)
#define DROSS_CALLBACK_SLOT_HIDDEN __attribute__((visibility("hidden")))
#else
#define DROSS_CALLBACK_SLOT_HIDDEN
#endif

// Holds a callback until it is stopped, and hands it out for the length of
// a call. It never destroys the callback itself while it lasts: whoever
// receives it does, holding no lock, because its captures may hold the last
// handle to what is stopped, which then stops it again.
template <typename... Args>
class DROSS_CALLBACK_SLOT_HIDDEN callback_slot final {
public:
    using function = std::function<void(Args...)>;

    explicit callback_slot(function callback)
        : _callback{ std::move(callback) }
    {
    }

    // Takes the callback out to be called. Empty once stopped, and while
    // another call has it.
    [[nodiscard]] function take()
    {
        function taken;
        const std::lock_guard<std::mutex> guard{ _mutex };
        taken.swap(_callback);
        return taken;
    }

    // Puts taken back after its call. Returns false, leaving taken with the
    // caller, when stopped meanwhile.
    [[nodiscard]] bool give_back(function& taken)
    {
        const std::lock_guard<std::mutex> guard{ _mutex };
        if (_stopped.load()) {
            return false;
        }
        _callback.swap(taken);
        return true;
    }

    // Stops for good. Returns the callback, empty while a call has it.
    [[nodiscard]] function stop()
    {
        function released;
        const std::lock_guard<std::mutex> guard{ _mutex };
        _stopped.store(true);
        released.swap(_callback);
        return released;
    }

    // Whether stop() has been called.
    [[nodiscard]] bool stopped() const
    {
        return _stopped.load();
    }

private:
    std::mutex _mutex;

    // Empty while a call has it and once stopped, so a callback holding a
    // handle to what it belongs to does not keep that alive.
    function _callback;

    // Written only under _mutex; read without it.
    std::atomic<bool> _stopped{ false };
};

#undef DROSS_CALLBACK_SLOT_HIDDEN

}  // namespace dross
