#pragma once

#include "dross/type/error.h"

#include <cstddef>
#include <expected>
#include <memory>
#include <span>
#include <string>

namespace dross::ipc {

/**
 * @brief Memory other processes can read, made and written by one.
 *
 * The process that makes it writes its bytes and gives its name to the
 * others, which read them in place through a shared_memory_reader. Nothing
 * is copied from one process to another, so it suits what is too large to
 * send:
 * @code
 * #include <algorithm>
 *
 * int main()
 * {
 *     auto made = dross::ipc::shared_memory::create("player-cover-1", 4096);
 *     if (! made) {
 *         return 1;
 *     }
 *     std::ranges::fill(made->bytes(), std::byte{ 0x2a });
 *     // Now send "player-cover-1", such as in a notification.
 *
 *     const auto seen = dross::ipc::shared_memory_reader::open("player-cover-1");
 *     return (seen && (seen->bytes().size() == 4096)) ? 0 : 1;
 * }
 * @endcode
 *
 * Order of writing and reading:
 * - Nothing here makes a reader wait for the writer. Write all of it, send
 *   the name after that, and leave the bytes alone from then on. A reader
 *   sees what is written later at any moment, half done or not at all
 * - For new contents make another shared_memory, under another name while
 *   the earlier one is in use
 *
 * Names:
 * - A name is 1 to 30 characters without '/' or a null character, and is
 *   neither "." nor "..". The names of the whole system are in one place,
 *   so start one with the name of the program
 * - The name is removed when the shared_memory is destroyed, unless it
 *   names another one by then. Readers that have opened it keep the memory;
 *   one that opens the name later does not find it. Keep the shared_memory
 *   until every reader has opened it
 * - A process that ends without destroying it leaves the name, and the
 *   memory, until the system restarts or remove() is called
 * - Destroying it opens the name again to see that it is still its own, and
 *   leaves the name when that fails, such as with no file descriptor or
 *   memory left, or after a change of the effective user
 * - Only the process that made it removes the name. A child it forks has the
 *   memory too, but destroying it there leaves the name. A program that
 *   forks to go on in the child makes its shared memory after that
 * - Do not remove() a name that may be in use to make it again. The process
 *   that had it looks at the name and then removes it, and one made again
 *   just in between loses its name
 *
 * Access:
 * - Only processes of the same effective user open it, and they are
 *   trusted: one that opens the name by other means can change the memory
 *
 * Moved from, it has no bytes and an empty name.
 *
 * Thread safety:
 * - As for a plain value: calls on one shared_memory from several threads
 *   need a lock unless all of them only read
 */
class shared_memory final {
public:
    /**
     * @brief Make shared memory of size bytes, all zero.
     *
     * The size stays as it is made. The memory is set aside here, so that
     * writing it later does not run out.
     *
     * @param name What other processes open it by
     * @param size The number of bytes
     * @return The memory, or why it was not made: std::errc::file_exists
     *         when the name is taken, by one in use or by one left behind,
     *         std::errc::invalid_argument or std::errc::filename_too_long
     *         for a name that is not as described above,
     *         std::errc::file_too_large for a size the system cannot count,
     *         or the system's error, such as
     *         std::errc::no_space_on_device when Linux has too little room
     *         for shared memory
     */
    [[nodiscard]] static std::expected<shared_memory, error> create(const std::string& name, std::size_t size);

    /**
     * @brief Remove a name left by a process that ended without doing so.
     *
     * It does not tell one left behind from one in use. Removing one in use
     * keeps it from being opened again, while those that have it keep it.
     *
     * @param name The name to remove
     * @return Nothing, or why it was not removed:
     *         std::errc::no_such_file_or_directory when nothing has the
     *         name, an error for the name as in create(), or the system's
     *         error
     */
    [[nodiscard]] static std::expected<void, error> remove(const std::string& name);

    /**
     * @brief Move constructor, taking the memory over.
     * @param other The one to take it from, left without memory
     */
    shared_memory(shared_memory&& other) noexcept;

    /**
     * @brief Move assignment, letting go of what this has and taking the
     * other's memory over.
     * @param other The one to take it from, left without memory
     * @return Reference to this
     */
    shared_memory& operator=(shared_memory&& other) noexcept;

    /**
     * @brief Destructor, removing the name and letting go of the memory.
     */
    ~shared_memory();

    shared_memory(const shared_memory& other) = delete;
    shared_memory& operator=(const shared_memory& other) = delete;

    /**
     * @brief Get the bytes to write.
     * @return The bytes, which start on a page boundary and are valid until
     *         this is destroyed or assigned to
     */
    [[nodiscard]] std::span<std::byte> bytes() noexcept;

    /**
     * @brief Get the bytes to read.
     * @return The bytes, as above
     */
    [[nodiscard]] std::span<const std::byte> bytes() const noexcept;

    /**
     * @brief Get the name other processes open it by.
     * @return The name it was made with
     */
    [[nodiscard]] std::string name() const;

private:
    class storage;
    explicit shared_memory(std::unique_ptr<storage> store) noexcept;

    std::unique_ptr<storage> _store;
};

/**
 * @brief The memory of a shared_memory, opened to read, most often in
 * another process.
 *
 * It holds the memory for as long as it lives, whether or not the
 * shared_memory it opened still does. See dross::ipc::shared_memory for
 * when the bytes can be read, and for an example.
 *
 * Moved from, it has no bytes.
 *
 * Thread safety:
 * - As for a plain value: calls on one shared_memory_reader from several
 *   threads need a lock unless all of them only read
 */
class shared_memory_reader final {
public:
    /**
     * @brief Open the shared_memory that has this name.
     * @param name The name it was made with
     * @return The memory, or why it was not opened:
     *         std::errc::no_such_file_or_directory when nothing has the
     *         name, std::errc::resource_unavailable_try_again when it is
     *         still being made, or was left so by a process that ended,
     *         ipc_errc::peer_not_same_user when another user made it,
     *         std::errc::bad_message when something other than
     *         shared_memory did, an error for the name as in
     *         shared_memory::create(), or the system's error
     */
    [[nodiscard]] static std::expected<shared_memory_reader, error> open(const std::string& name);

    /**
     * @brief Move constructor, taking the memory over.
     * @param other The one to take it from, left without memory
     */
    shared_memory_reader(shared_memory_reader&& other) noexcept;

    /**
     * @brief Move assignment, letting go of what this has and taking the
     * other's memory over.
     * @param other The one to take it from, left without memory
     * @return Reference to this
     */
    shared_memory_reader& operator=(shared_memory_reader&& other) noexcept;

    /**
     * @brief Destructor, letting go of the memory.
     */
    ~shared_memory_reader();

    shared_memory_reader(const shared_memory_reader& other) = delete;
    shared_memory_reader& operator=(const shared_memory_reader& other) = delete;

    /**
     * @brief Get the bytes.
     * @return As many bytes as the shared_memory was made with, which start
     *         on a page boundary and are valid until this is destroyed or
     *         assigned to
     */
    [[nodiscard]] std::span<const std::byte> bytes() const noexcept;

private:
    class storage;
    explicit shared_memory_reader(std::unique_ptr<storage> store) noexcept;

    std::unique_ptr<storage> _store;
};

}  // namespace dross::ipc
