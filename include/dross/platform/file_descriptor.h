#pragma once

namespace dross {

/**
 * @brief The owner of one open file descriptor, which closes it on
 * destruction.
 *
 * A file_descriptor takes over a number the system gave, such as from
 * open() or socket(), so that every way out of a scope closes it once.
 *
 * Ownership:
 * - A descriptor has one owner. Once a file_descriptor holds it, leave
 *   closing it to that, and give it to no other owner
 * - Moving hands the descriptor over and leaves the source empty. There is
 *   no copy
 * - An error from closing is not reported. For a file written to, call
 *   fsync() first where that matters
 *
 * Empty state:
 * - One made without a descriptor, from a negative number, or moved from
 *   owns nothing: valid() is false and get() is -1. What open() returns
 *   can therefore be given to one before it is checked
 *
 * Thread safety:
 * - As for a plain value: calls on one file_descriptor from several threads
 *   need a lock unless all of them only read
 *
 * @code
 * #include <fcntl.h>
 * #include <unistd.h>
 *
 * dross::file_descriptor source{ ::open("/dev/null", O_RDONLY | O_CLOEXEC) };
 * if (source.valid()) {
 *     char byte = 0;
 *     const auto count = ::read(source.get(), &byte, 1);
 * }
 * @endcode
 */
class file_descriptor final {
public:
    /**
     * @brief Default constructor, owning nothing.
     */
    file_descriptor() noexcept = default;

    /**
     * @brief Take ownership of a descriptor.
     * @param fd An open descriptor nothing else closes, or a negative number
     * to own nothing
     */
    explicit file_descriptor(int fd) noexcept;

    /**
     * @brief Move constructor, taking the descriptor over.
     * @param other The owner to take it from, left empty
     */
    file_descriptor(file_descriptor&& other) noexcept;

    /**
     * @brief Move assignment, closing what this owns and taking the other's
     * descriptor over.
     * @param other The owner to take it from, left empty
     * @return Reference to this owner
     */
    file_descriptor& operator=(file_descriptor&& other) noexcept;

    /**
     * @brief Destructor, closing the descriptor if there is one.
     */
    ~file_descriptor();

    file_descriptor(const file_descriptor& other) = delete;
    file_descriptor& operator=(const file_descriptor& other) = delete;

    /**
     * @brief Test whether this owns a descriptor.
     * @return false when it is empty
     */
    [[nodiscard]] bool valid() const noexcept;

    /**
     * @brief Get the descriptor, which stays owned by this.
     * @return The descriptor, or -1 when there is none
     */
    [[nodiscard]] int get() const noexcept;

private:
    int _fd{ -1 };
};

}  // namespace dross
