#pragma once

#include "dross/platform/file_descriptor.h"
#include "dross/type/error.h"

#include <cstddef>
#include <expected>
#include <span>

namespace dross::ipc {

/**
 * @brief The end of a pipe that bytes are read from.
 *
 * Destroying it closes the end. See dross::ipc::pipe for how the two ends
 * work together, and for an example.
 *
 * Moved from, it has no descriptor: valid() is false, and reading fails
 * with std::errc::bad_file_descriptor.
 *
 * Thread safety:
 * - As for a plain value: calls on one pipe_reader from several threads need
 *   a lock unless all of them only call const functions
 */
class pipe_reader final {
public:
    /**
     * @brief Move constructor, taking the end over.
     * @param other The one to take it from, left without a descriptor
     */
    pipe_reader(pipe_reader&& other) noexcept;

    /**
     * @brief Move assignment, closing what this has and taking the other's
     * end over.
     * @param other The one to take it from, left without a descriptor
     * @return Reference to this
     */
    pipe_reader& operator=(pipe_reader&& other) noexcept;

    /**
     * @brief Destructor, closing the end.
     */
    ~pipe_reader();

    pipe_reader(const pipe_reader& other) = delete;
    pipe_reader& operator=(const pipe_reader& other) = delete;

    /**
     * @brief Read the bytes that have arrived, up to the size of buffer.
     *
     * Waits until there is at least one, or the end, unless
     * set_nonblocking() says otherwise. A signal does not end the wait.
     *
     * @param buffer Where to put them
     * @return How many were read, which is 0 at the end, once every copy of
     *         the writing end is closed and all bytes are read, and also for
     *         an empty buffer; or why none was:
     *         std::errc::resource_unavailable_try_again when it does not
     *         wait and nothing has arrived, or the system's error
     */
    [[nodiscard]] std::expected<std::size_t, error> read(std::span<std::byte> buffer);

    /**
     * @brief Choose whether read() waits. It does until this is called.
     *
     * The other end is not affected. A copy of this end in another process
     * is, since the system keeps this with the end and not with the
     * descriptor.
     *
     * @param on true to return at once when nothing has arrived
     * @return Nothing, or the system's error
     */
    [[nodiscard]] std::expected<void, error> set_nonblocking(bool on);

    /**
     * @brief Test whether this has an end.
     * @return false once moved from
     */
    [[nodiscard]] bool valid() const noexcept;

    /**
     * @brief Get the descriptor, which stays owned by this.
     * @return The descriptor, or -1 when there is none
     */
    [[nodiscard]] int fd() const noexcept;

private:
    friend struct pipe;
    explicit pipe_reader(file_descriptor end) noexcept;

    file_descriptor _end;
};

/**
 * @brief The end of a pipe that bytes are written to.
 *
 * Destroying it closes the end, which is how the reader is told that there
 * is no more. See dross::ipc::pipe for how the two ends work together, and
 * for an example.
 *
 * Moved from, it has no descriptor: valid() is false, and writing fails with
 * std::errc::bad_file_descriptor.
 *
 * Thread safety:
 * - As for a plain value: calls on one pipe_writer from several threads need
 *   a lock unless all of them only call const functions
 */
class pipe_writer final {
public:
    /**
     * @brief Move constructor, taking the end over.
     * @param other The one to take it from, left without a descriptor
     */
    pipe_writer(pipe_writer&& other) noexcept;

    /**
     * @brief Move assignment, closing what this has and taking the other's
     * end over.
     * @param other The one to take it from, left without a descriptor
     * @return Reference to this
     */
    pipe_writer& operator=(pipe_writer&& other) noexcept;

    /**
     * @brief Destructor, closing the end.
     */
    ~pipe_writer();

    pipe_writer(const pipe_writer& other) = delete;
    pipe_writer& operator=(const pipe_writer& other) = delete;

    /**
     * @brief Write bytes, in order.
     *
     * Waits until the pipe has taken all of them, unless set_nonblocking()
     * says otherwise. A signal does not end the wait. No SIGPIPE is raised
     * when the reader has gone.
     *
     * @param bytes What to write
     * @return How many were written: all of them, or, when it does not wait,
     *         as many as there was room for, which may be 0; or why it
     *         failed: std::errc::broken_pipe when every copy of the reading
     *         end is closed, or the system's error. Some of the bytes may
     *         have been written before it failed
     */
    [[nodiscard]] std::expected<std::size_t, error> write(std::span<const std::byte> bytes);

    /**
     * @brief Choose whether write() waits. It does until this is called.
     *
     * The other end is not affected. A copy of this end in another process
     * is, since the system keeps this with the end and not with the
     * descriptor.
     *
     * @param on true to write only what there is room for and return
     * @return Nothing, or the system's error
     */
    [[nodiscard]] std::expected<void, error> set_nonblocking(bool on);

    /**
     * @brief Test whether this has an end.
     * @return false once moved from
     */
    [[nodiscard]] bool valid() const noexcept;

    /**
     * @brief Get the descriptor, which stays owned by this.
     * @return The descriptor, or -1 when there is none
     */
    [[nodiscard]] int fd() const noexcept;

private:
    friend struct pipe;
    explicit pipe_writer(file_descriptor end) noexcept;

    file_descriptor _end;
};

/**
 * @brief The two ends of a new pipe, which carries bytes one way.
 *
 * It has no name, so it joins a process and the children it starts, or two
 * parts of one process. Between other processes use a
 * dross::ipc::unix_socket for messages, or a dross::ipc::shared_memory for
 * what is large.
 * @code
 * #include <array>
 * #include <cstddef>
 * #include <utility>
 *
 * int main()
 * {
 *     auto made = dross::ipc::pipe::create();
 *     if (! made) {
 *         return 1;
 *     }
 *     auto [reader, writer] = std::move(*made);
 *
 *     const std::array<std::byte, 3> sent{};
 *     if (! writer.write(sent)) {
 *         return 1;
 *     }
 *     std::array<std::byte, 16> buffer{};
 *     const auto count = reader.read(buffer);
 *     return (count && (*count == sent.size())) ? 0 : 1;
 * }
 * @endcode
 *
 * Bytes, not messages:
 * - What one write() wrote can come in several reads, and what several wrote
 *   can come in one
 * - The pipe holds a limited number of bytes that are not read yet, 65536 on
 *   Linux by default. A write() that waits needs someone else to read when
 *   it writes more than there is room for, or it waits for ever
 *
 * The end of the bytes:
 * - The reader comes to the end once every copy of the writing end is
 *   closed. fork() copies both ends, so each process closes the one it does
 *   not use
 *
 * Giving an end to a program:
 * - Both ends are closed on exec. In the child, between fork() and exec,
 *   give the program its end with dup2(), such as
 *   dup2(writer.fd(), STDOUT_FILENO). The copy stays open. Neither end has
 *   the number of standard input, output or error, even in a process that has
 *   closed those
 * - Leave that end waiting. Many programs fail when their input or output
 *   does not wait
 * - On macOS the two ends are made first and set to close on exec after
 *   that, so a program another thread starts just in between keeps them open
 *
 * On a run loop:
 * - Watch fd() with a dross::io_source, and call set_nonblocking() on that
 *   end so that a call does not keep the loop. The source stops before the
 *   end is destroyed
 *
 * SIGPIPE:
 * - Writing to fd() by other means raises it as usual when the reader has gone,
 *   also in a child
 * - On Linux, a write() that fails while a SIGPIPE another process sent is
 *   blocked and pending leaves one more pending for the thread
 * - On macOS raising it ends with the first write() of a pipe_writer, for
 *   every copy of the end. To a program that relies on SIGPIPE to stop, give
 *   an end not written to yet
 *
 * <unistd.h> declares a function pipe(), so where the type itself is named,
 * write it in full as dross::ipc::pipe.
 */
struct pipe final {
    /** Where the bytes come out. */
    pipe_reader reader;

    /** Where the bytes go in. */
    pipe_writer writer;

    /**
     * @brief Make a pipe.
     * @return Its two ends, or the system's error, such as
     *         std::errc::too_many_files_open
     */
    [[nodiscard]] static std::expected<pipe, error> create();
};

}  // namespace dross::ipc
