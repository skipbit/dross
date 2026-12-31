#pragma once

#include "dross/type/error.h"

#include <memory>
#include <optional>

namespace dross {

/**
 * @brief One notification, as broadcaster::notify() sent it.
 *
 * notify() returns one for every call. It names that one sending, not the
 * kind of notification, which is what a dross::topic names. Keeping it is
 * optional; most callers drop it.
 *
 * Handle semantics:
 * - A notification is a handle. Copying gives another handle to the same
 *   sending, and cancel() through any of them cancels that sending
 *
 * Cancelling:
 * - Once cancel() has returned, a delivery of the sending still queued on a
 *   run loop or an operation_queue no longer calls the subscriber's
 *   function, and on the thread that cancelled, nothing does
 * - It does not wait for a call on another thread. That call runs to its
 *   end, and one that was about to start there can still enter the function
 *   just after cancel() returns, as with subscription::reset()
 * - What has already run is not undone. A dross::delivery::direct()
 *   subscriber has already been called by the time notify() returns, unless
 *   the sending was deferred; see dross::notify_options
 * - Calling it again, from any thread or from inside a subscriber's
 *   function, does nothing more. On a sending no one was subscribed to, it
 *   does nothing
 *
 * Sending to other processes:
 * - unsent() tells why a notification did not go to the listeners in other
 *   processes: it is larger than the place carries, or its value cannot be
 *   turned into bytes, as a string that is not valid UTF-8. Listeners in this process still get it
 * @code
 * inline constexpr dross::topic<std::string> kReport{ "com.example.player.report" };
 *
 * int main()
 * {
 *     const dross::ipc::unix_socket place{ dross::path{ std::string{ "/run/user/1000/player.sock" } } };
 *     const auto news = dross::broadcaster::create(place);
 *     if (! news) {
 *         return 1;
 *     }
 *     auto sender = *news;
 *     if (const auto reason = sender.notify(kReport, "a long report").unsent()) {
 *         std::cerr << "not sent to other processes: " << reason->message() << '\n';
 *     }
 * }
 * @endcode
 */
class notification final {  // NOLINT(cppcoreguidelines-special-member-functions): a handle has no empty state, so moving copies
public:
    /**
     * @brief Copy constructor, giving another handle to the same sending.
     * @param other The handle to copy
     */
    notification(const notification& other);

    /**
     * @brief Destructor.
     */
    ~notification();

    /**
     * @brief Copy assignment, naming the same sending as the source.
     * @param other The handle to copy
     * @return Reference to this handle
     */
    notification& operator=(const notification& other);

    /**
     * @brief Stop every delivery of this sending that has not started.
     */
    void cancel() noexcept;

    /**
     * @brief Get why this sending did not go to other processes.
     * @return ipc_errc::message_too_large when it is larger than the place
     *         carries, or std::errc::operation_not_supported when its value
     *         cannot be turned into bytes; std::nullopt otherwise
     *
     * It is known once notify() returns, and stays the same after that. It
     * is std::nullopt when no listener in another process was subscribed,
     * and says nothing of a listener that fell behind or whose connection
     * ended.
     */
    [[nodiscard]] std::optional<error> unsent() const;

private:
    class storage;

    explicit notification(std::shared_ptr<storage> store) noexcept;

    std::shared_ptr<storage> _store;

    friend class broadcaster;
    friend class notification_access;
};

}  // namespace dross
