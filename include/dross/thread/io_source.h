#pragma once

#include <dross/platform/file_descriptor.h>
#include <dross/thread/runloop.h>
#include <dross/type/error.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>

namespace dross {

/**
 * @brief A file descriptor watched on a run loop, calling a callback while
 * it can be read or written.
 *
 * An io_source brings what happens outside the program, such as bytes
 * arriving on a socket, onto the thread of a run loop, among its tasks and
 * timers.
 *
 * Handle semantics:
 * - An io_source is a handle to an installed source, not the source itself.
 *   Copying gives another handle to the same source
 * - operator== asks whether two handles name the same source
 * - There is no empty handle and no null state. Moving copies, so a
 *   moved-from handle is still a usable handle
 *
 * Lifetime:
 * - A source is watched only while a handle to it remains. Dropping the
 *   last handle stops it the same as invalidate(), so keep one for as long
 *   as it is to be watched
 * - The handle the callback receives is one of them while the callback
 *   runs. A copy of it kept from there keeps the source going, and one held
 *   in the callback's own captures keeps it going until invalidate()
 * - A source releases its callback, and with it the callback's captures,
 *   once it has stopped: at once if the callback is not running, or else
 *   when it returns. The loop no longer watches the descriptor by then
 * - A source stops, and valid() becomes false, when its loop's thread ends
 * - A thread made with thread::create(body) does not end before the sources
 *   on its loop have stopped
 *
 * The descriptor:
 * - dross neither reads nor writes it
 * - Given as a file_descriptor, it is the source's to close. The source
 *   closes it once it has stopped and released its callback, so it is open
 *   for as long as the callback runs, even after invalidate() there, and
 *   while the captures are destroyed. watch() closes it too when it fails
 * - Given as a number, it stays the caller's to close. Call invalidate()
 *   before that: a descriptor closed while watched may go on being
 *   reported, or its number may be given to another file. invalidate() does
 *   not wait for a callback running on the loop's thread, so the place to
 *   close it is that thread, such as in the callback itself or in a task
 * - fd() is -1 once the source has closed it, since the system may give the
 *   number to another file. A number taken from fd() on another thread may
 *   be closed right after, so use it where the source cannot stop meanwhile
 * - One run loop watches a descriptor once; watch it for reading and
 *   writing together with interest::read_write
 *
 * Calling:
 * - The callback is called again for as long as what it waits for lasts,
 *   not once when it begins. One that leaves the bytes unread is therefore
 *   called over and over, and keeps the thread busy. So does one that
 *   waits to write with nothing to write, since a descriptor can be written
 *   most of the time; leave write out with set_interest() until there is
 *   something
 * - After the other end has gone, the callback is called until invalidate()
 * - Each ready source is called once in a pass of the loop, after the
 *   timers that are due and before a task; see runloop::run()
 * - It is not called while the loop is suspended, nor by a run the callback
 *   itself starts
 * - When the loop runs on another thread, the callback may be called before
 *   watch() has returned
 *
 * Exceptions:
 * - The callback lets no exception out. One that does is a misuse, and the
 *   program stops, the same as for a task; see runloop
 *
 * Misuse:
 * - An empty callback given to watch(), or an interest that interest does
 *   not name, stops the program
 *
 * @code
 * #include <array>
 * #include <cstddef>
 * #include <span>
 * #include <unistd.h>
 *
 * int connect_somewhere();
 * void take(std::span<const char> bytes);
 *
 * // Takes what arrives until the other end is done. The source closes the
 * // descriptor once it has stopped.
 * auto incoming = dross::io_source::watch(
 *     dross::file_descriptor{ connect_somewhere() }, dross::io_source::interest::read,
 *     [](dross::io_source self, dross::io_source::readiness) {
 *         std::array<char, 4096> buffer{};
 *         const auto count = ::read(self.fd(), buffer.data(), buffer.size());
 *         if (count > 0) {
 *             take(std::span{ buffer }.first(static_cast<std::size_t>(count)));
 *             return;
 *         }
 *         self.invalidate();
 *     });
 * if (! incoming) {
 *     // incoming.error() tells why the descriptor is not watched.
 * }
 * @endcode
 */
class io_source final {  // NOLINT(cppcoreguidelines-special-member-functions): a handle has no empty state, so moving copies
public:
    /**
     * @brief What to wait for on a file descriptor.
     */
    enum class interest : std::uint8_t {
        read,        ///< Until it can be read
        write,       ///< Until it can be written
        read_write,  ///< Until it can be read or written
    };

    /**
     * @brief What a callback is told about its descriptor.
     *
     * At least one is true. readable and writable are only ever set for
     * what the source waits for; hangup is set whatever that is.
     */
    struct readiness final {
        /** A read does not block: there are bytes, or the end. */
        bool readable;

        /** A write does not block. */
        bool writable;

        /**
         * The other end has gone, or the descriptor is in error. Bytes may
         * still be left to read. Linux and macOS set this at different
         * times, such as when the other end has only finished writing, so
         * take the end from what read() or write() returns.
         */
        bool hangup;
    };

    /**
     * @brief Watch a file descriptor on runloop::current().
     * @param fd The descriptor, open for as long as it is watched
     * @param wanted What to wait for
     * @param callback Called with the source itself and what is ready
     * @return A handle to the source, or an error as the overload taking a
     * loop returns
     */
    [[nodiscard]] static std::expected<io_source, error> watch(int fd, interest wanted, std::function<void(io_source, readiness)> callback);

    /**
     * @brief Watch a file descriptor on the given loop.
     * @param fd The descriptor, open for as long as it is watched
     * @param wanted What to wait for
     * @param callback Called with the source itself and what is ready
     * @param loop The loop to watch it on
     * @return A handle to the source, or an error when it is not watched:
     * std::errc::bad_file_descriptor when fd is negative,
     * std::errc::file_exists when loop already watches fd,
     * std::errc::invalid_argument when loop has already finished, or what
     * the system says when it refuses fd. Linux refuses a regular file
     *
     * Callable from any thread.
     */
    [[nodiscard]] static std::expected<io_source, error>
    watch(int fd, interest wanted, std::function<void(io_source, readiness)> callback, const runloop& loop);

    /**
     * @brief Watch a file descriptor on runloop::current(), and close it
     * once the source has stopped.
     * @param fd The owner of the descriptor, handed over to the source
     * @param wanted What to wait for
     * @param callback Called with the source itself and what is ready
     * @return A handle to the source, or an error as the overload taking a
     * loop returns
     */
    [[nodiscard]] static std::expected<io_source, error>
    watch(file_descriptor fd, interest wanted, std::function<void(io_source, readiness)> callback);

    /**
     * @brief Watch a file descriptor on the given loop, and close it once
     * the source has stopped.
     * @param fd The owner of the descriptor, handed over to the source
     * @param wanted What to wait for
     * @param callback Called with the source itself and what is ready
     * @param loop The loop to watch it on
     * @return A handle to the source, or an error as the overload taking a
     * number returns, with the descriptor closed. An empty fd is
     * std::errc::bad_file_descriptor
     *
     * Callable from any thread.
     */
    [[nodiscard]] static std::expected<io_source, error>
    watch(file_descriptor fd, interest wanted, std::function<void(io_source, readiness)> callback, const runloop& loop);

    /**
     * @brief Refuses nullptr, which is an empty callback.
     */
    static std::expected<io_source, error> watch(int fd, interest wanted, std::nullptr_t) = delete;

    static std::expected<io_source, error> watch(int fd, interest wanted, std::nullptr_t, const runloop& loop) = delete;

    static std::expected<io_source, error> watch(file_descriptor fd, interest wanted, std::nullptr_t) = delete;

    static std::expected<io_source, error> watch(file_descriptor fd, interest wanted, std::nullptr_t, const runloop& loop) = delete;

    /**
     * @brief Copy constructor, giving another handle to the same source.
     * @param other The handle to copy
     */
    io_source(const io_source& other);

    /**
     * @brief Destructor.
     *
     * Destroying the last handle stops the source, the same as
     * invalidate().
     */
    ~io_source();

    /**
     * @brief Copy assignment, naming the same source as the other.
     * @param other The handle to copy
     * @return Reference to this handle
     */
    io_source& operator=(const io_source& other);

    /**
     * @brief Change what this source waits for.
     * @param wanted What to wait for from now on
     * @return Nothing when it was changed, or an error when it was not:
     * std::errc::invalid_argument when this source has stopped, or what the
     * system says when it refuses, and the source then waits for what it
     * did before
     *
     * Callable from any thread. A callback already running is not affected.
     */
    [[nodiscard]] std::expected<void, error> set_interest(interest wanted);

    /**
     * @brief Stop this source and drop it from its loop.
     *
     * Callable from any thread and idempotent. Makes valid() false at once.
     * A call the loop has already taken, whether about to run or already
     * running, is not waited for and may still run to completion; no new
     * one is taken after this returns.
     */
    void invalidate();

    /**
     * @brief Test whether this source is still watched.
     * @return false once invalidate() has been called or the loop has
     * finished, or when the system would not take the descriptor back after
     * a run the callback had started
     */
    [[nodiscard]] bool valid() const;

    /**
     * @brief Get the descriptor given to watch().
     * @return The descriptor, also after the source has stopped, or -1 once
     * the source has closed it
     */
    [[nodiscard]] int fd() const noexcept;

    /**
     * @brief Test whether two handles name the same source.
     * @param other The handle to compare with
     * @return true when both name one source
     */
    bool operator==(const io_source& other) const noexcept;

private:
    class storage;

    explicit io_source(std::shared_ptr<storage> store) noexcept;

    std::shared_ptr<storage> _store;
};

}  // namespace dross
