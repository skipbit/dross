#pragma once

#include "dross/ipc/message_acceptor.h"
#include "dross/ipc/message_place.h"
#include "dross/ipc/unix_socket.h"
#include "dross/notification/notification.h"
#include "dross/notification/topic.h"
// Brings every conversion to and from a value: without its conversion, a
// topic's value would silently stay in this process.
#include "dross/type/dictionary.h"
#include "dross/type/error.h"
#include "dross/type/value.h"

#include <concepts>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <string_view>
#include <type_traits>
#include <typeinfo>
#include <utility>

namespace dross {

/**
 * @brief When notify() runs the functions of subscribers that chose
 * dross::delivery::direct().
 *
 * Subscribers that chose any other delivery are queued the same way either
 * way.
 */
enum class notify_timing : std::uint8_t {
    immediate,  ///< Inside notify(), on the sending thread, before it returns
    deferred,   ///< On the sending thread's run loop, once notify() has returned
};

/**
 * @brief How broadcaster::notify() sends one notification.
 *
 * Every member has a default, so a notification given no options gets them
 * all, and one given some can name just those:
 * @code
 * struct progress {
 *     int done;
 *     int total;
 * };
 *
 * inline constexpr dross::topic<progress> kProgress{ "com.example.player.progress" };
 *
 * int main()
 * {
 *     auto news = dross::broadcaster::create();
 *     news.notify(kProgress, progress{ 3, 10 }, { .timing = dross::notify_timing::deferred });
 *     dross::runloop::current().run_pending();  // direct subscribers run here
 * }
 * @endcode
 *
 * Deferring:
 * - No subscriber's function runs before notify() returns. A sender uses it
 *   when a subscriber must not run in the middle of what the sender is doing
 * - The calls are queued on the sending thread's run loop in the order of
 *   the subscribers, and run when that thread runs its loop. Until then the
 *   notification can still be cancelled
 * - So a deferred notification reaches a direct subscriber after any sent
 *   later from the same thread without deferring, before the loop runs
 * - A loop that is not running yet holds them until it runs, and drops them
 *   if its thread ends first, as it does any task
 */
struct notify_options final {
    notify_timing timing{ notify_timing::immediate };  ///< When direct subscribers run
};

/**
 * @brief Sends notifications to whoever subscribes to them through a
 * dross::listener.
 *
 * A broadcaster only sends. Receiving goes through a listener made from it,
 * so the two sides are told apart by their type.
 *
 * @code
 * struct progress {
 *     int done;
 *     int total;
 * };
 *
 * inline constexpr dross::topic<progress> kProgress{ "com.example.player.progress" };
 *
 * void play(dross::broadcaster news)
 * {
 *     for (int done = 1; done <= 10; ++done) {
 *         news.notify(kProgress, progress{ done, 10 });
 *     }
 * }
 *
 * int main()
 * {
 *     play(dross::broadcaster::create());
 * }
 * @endcode
 *
 * Sending:
 * - notify() hands the value to each subscriber of the topic, the way each
 *   one's dross::delivery says. Every subscriber is handed the same value,
 *   copied or moved once when notify() is called
 * - The subscribers are those subscribed when notify() is called. One that
 *   subscribes from inside a subscriber's function receives the next
 *   notification, not this one
 * - A notification sent while no one is subscribed reaches no one, and is
 *   not kept for later subscribers
 * - Notifications are not merged: each one sent is handed on
 * - notify() returns a dross::notification, through which the deliveries
 *   that have not started can be cancelled
 *
 * Handle semantics:
 * - A broadcaster is a handle, made by create(). Copying gives another handle
 *   to the same broadcaster, and operator== asks whether two handles name
 *   the same one
 * - There is no empty handle and no null state, so moving copies
 *
 * Lifetime:
 * - A listener does not keep its broadcaster going. Once the last handle
 *   goes, nothing more is sent, and every subscription made through its
 *   listeners is no longer active
 *
 * Thread safety:
 * - Every operation is free of data races when called from any thread,
 *   including from inside a subscriber's function
 *
 * Publishing to other processes:
 * - A broadcaster made by create() with a place is published there, and a
 *   dross::listener in another process made with the same place hears it.
 *   Every notification it sends goes out, so its topics carry a type with
 *   dross::value_traits, which turns the value into a dross::value on the
 *   way. Sending a type without them stops the program, as a misuse
 * - A listener in this process can still be made from it, and is handed
 *   each value directly, without turning it into a dross::value
 * - A notification goes to a listener in another process only once that
 *   listener's subscription has reached this one. One sent before then
 *   does not reach it, and is not kept
 * - Between processes a topic is told apart by its name alone. A listener
 *   that cannot turn the value back into its own type says so on
 *   dross::listener::kLink
 * - A notification larger than the place carries, or whose value nests
 *   arrays and dictionaries more than 127 deep or holds a number of more
 *   than 4096 digits from its first nonzero digit to its last, or after the
 *   decimal point, is not sent to other processes, while listeners in this
 *   process still get it. dross::notification::unsent() on what notify()
 *   returned tells why
 * - So is one whose floating-point numbers that no double holds, written
 *   out without exponents, have more than 16777216 zeros in all at the end
 *   of whole numbers and at the start of fractions, as about 42 thousand
 *   times 1e400 has
 * - So is one that holds a string or a dictionary key that is not valid
 *   UTF-8. Bytes that are not text are sent as dross::data
 * - A topic whose name is not valid UTF-8 never reaches another process
 * - For what is too large to send, or holds up the notifications after it,
 *   put the bytes in a dross::ipc::shared_memory and notify its name. The
 *   place has to reach only processes of the same machine and user
 * - A listener that falls further behind than the place lets wait is
 *   disconnected, and connects again
 * - When what listens stops on a failure of its own, the place is listened
 *   at once more
 * - Nothing tells the sender that a listener connected, went or fell
 *   behind
 *
 * Published at a dross::ipc::unix_socket:
 * - A notification is at most 1 MiB once turned into bytes, and at most
 *   4 MiB waits to be sent to one listener
 * - Only processes of the same effective user can connect. The socket file
 *   is made for its owner alone, and removed when the last handle goes
 * - When a connection cannot be accepted, as when the process has no file
 *   descriptor left, accepting pauses for a while. macOS drops the
 *   connection it could not accept, so that listener connects again
 *
 * Exceptions:
 * - A subscriber's function lets no exception out. One that does is a
 *   misuse: a line goes to standard error, with what() for a
 *   std::exception, and the program stops, whether the function was called
 *   with dross::delivery::direct() inside notify() or later
 *
 * Type identity:
 * - Topic types are told apart through typeid, so code that sends or
 *   subscribes is compiled with run-time type information
 */
class broadcaster final {  // NOLINT(cppcoreguidelines-special-member-functions): a handle has no empty state, so moving copies
public:
    /**
     * @brief Make a broadcaster that sends within this process.
     * @return A handle to the new broadcaster
     */
    [[nodiscard]] static broadcaster create();

    /**
     * @brief Make a broadcaster published at place, which listeners in other
     * processes can hear.
     * @param place Where to listen, copied to listen there again when what
     * listens stops on a failure of its own. At a dross::ipc::unix_socket, a
     * socket file left by a process that has gone is replaced; one that a
     * live process listens on is not
     * @return A handle to the new broadcaster, or the error that kept it
     * from listening at place, such as std::errc::address_in_use when
     * another process listens at a dross::ipc::unix_socket, or
     * std::errc::filename_too_long for a path longer than the system takes
     */
    template <ipc::message_listenable_place_type P>
    [[nodiscard]] static std::expected<broadcaster, error> create(const P& place);

    /**
     * @brief Copy constructor, giving another handle to the same
     * broadcaster.
     * @param other The handle to copy
     */
    broadcaster(const broadcaster& other);

    /**
     * @brief Destructor.
     */
    ~broadcaster();

    /**
     * @brief Copy assignment, naming the same broadcaster as the source.
     * @param other The handle to copy
     * @return Reference to this handle
     */
    broadcaster& operator=(const broadcaster& other);

    /**
     * @brief Send value on which to its subscribers.
     * @param which The topic
     * @param value The value, moved into the one copy every subscriber is
     * handed
     * @param how How to send it; by default, direct subscribers run before
     * this returns
     * @return The notification sent, through which it can be cancelled, and
     * which tells whether it could go to other processes
     *
     * Returns once each subscriber has been handed the notification: after
     * the function has run for one given dross::delivery::direct() unless
     * how defers it, and once it is queued for the others. A notification to
     * other processes is queued to be sent before any subscriber here runs.
     *
     * On a published broadcaster, T has dross::value_traits; without them,
     * this stops the program as a misuse, whether or not anyone listens.
     */
    template <std::move_constructible T>
    notification notify(const topic<T>& which, std::type_identity_t<T> value, const notify_options& how = {});

    /**
     * @brief Test whether two handles name the same broadcaster.
     * @param other The handle to compare with
     * @return true when both name one broadcaster
     */
    bool operator==(const broadcaster& other) const noexcept;

private:
    class storage;

    explicit broadcaster(std::shared_ptr<storage> store) noexcept;

    // Starts listening at a place with the events given.
    using listen_function = std::function<std::expected<std::unique_ptr<ipc::message_acceptor>, error>(std::shared_ptr<ipc::message_acceptor_events>)>;

    // create() with a place, past the type of the place.
    [[nodiscard]] static std::expected<broadcaster, error> publish(listen_function listen);

    // Turns the value notify() made into a dross::value; null for a type
    // without dross::value_traits.
    using value_writer = dross::value (*)(const void* made);

    // notify() without its type. make is called only when someone is
    // subscribed, so a notification no one receives allocates nothing.
    notification notify_any(std::string_view name,
                            const std::type_info& type,
                            const std::function<std::shared_ptr<const void>()>& make,
                            const notify_options& how,
                            value_writer write);

    std::shared_ptr<storage> _store;

    friend class broadcaster_access;
};

template <ipc::message_listenable_place_type P>
std::expected<broadcaster, error> broadcaster::create(const P& place)
{
    return publish([place](std::shared_ptr<ipc::message_acceptor_events> events) {
        return place.listen(std::move(events));
    });
}

template <std::move_constructible T>
notification broadcaster::notify(const topic<T>& which, std::type_identity_t<T> value, const notify_options& how)
{
    // Made here, not in the library, so the value is put in on the same side
    // of a shared library boundary as the subscriber's function takes it out.
    value_writer write = nullptr;
    if constexpr (value_convertible_type<T>) {
        write = [](const void* made) {
            return value_traits<T>::to_value(*static_cast<const T*>(made));
        };
    }
    return notify_any(which.name(), topic<T>::type(), [&value]() {
        return std::shared_ptr<const void>{ std::make_shared<const T>(std::move(value)) };
    }, how, write);
}

}  // namespace dross
