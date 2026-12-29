#include "dross/platform/file_descriptor.h"
#include "dross/type/error.h"
#include "ipc/pipe_system.h"
#include "platform/last_error.h"

#include <array>
#include <cerrno>
#include <cstddef>
#include <fcntl.h>
#include <span>
#include <sys/types.h>
#include <system_error>
#include <unistd.h>

namespace dross {

// macOS has no pipe2(), so the ends are set up after they are made.
std::expected<pipe_ends, error> open_pipe()
{
    std::array<int, 2> ends{};
    if (::pipe(ends.data()) != 0) {
        return std::unexpected(last_error("pipe"));
    }
    pipe_ends made{ .reader = file_descriptor{ ends[0] }, .writer = file_descriptor{ ends[1] } };
    for (const int fd : ends) {
        if (::fcntl(fd, F_SETFD, FD_CLOEXEC) != 0) {
            return std::unexpected(last_error("fcntl"));
        }
    }
    return made;
}

// F_SETNOSIGPIPE is on only for the write, so that a program given the end in a
// child, which may rely on SIGPIPE to stop, is not left with it.
std::expected<std::size_t, std::errc> write_without_signal(const int fd, const std::span<const std::byte> bytes) noexcept
{
    if (::fcntl(fd, F_SETNOSIGPIPE, 1) != 0) {
        return std::unexpected(static_cast<std::errc>(errno));
    }
    const ssize_t written = ::write(fd, bytes.data(), bytes.size());
    const auto failure = static_cast<std::errc>(errno);
    ::fcntl(fd, F_SETNOSIGPIPE, 0);
    if (written < 0) {
        return std::unexpected(failure);
    }
    return static_cast<std::size_t>(written);
}

}  // namespace dross
