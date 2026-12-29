#include "dross/platform/file_descriptor.h"
#include "dross/type/error.h"
#include "ipc/pipe_system.h"
#include "platform/last_error.h"

#include <array>
#include <cerrno>
#include <csignal>
#include <cstddef>
#include <ctime>
#include <fcntl.h>
#include <span>
#include <sys/types.h>
#include <system_error>
#include <unistd.h>

namespace dross {

namespace {

// Keeps the SIGPIPE a write raises from reaching the program. Linux raises it
// for the writing thread, so blocking it there and taking it back is enough.
// One that was waiting before is the program's own and stays.
class sigpipe_guard final {
public:
    sigpipe_guard() noexcept
    {
        ::sigemptyset(&_sigpipe);
        ::sigaddset(&_sigpipe, SIGPIPE);
        ::pthread_sigmask(SIG_BLOCK, &_sigpipe, &_before);

        sigset_t waiting{};
        ::sigpending(&waiting);
        _was_waiting = ::sigismember(&waiting, SIGPIPE) == 1;
    }

    ~sigpipe_guard()
    {
        ::pthread_sigmask(SIG_SETMASK, &_before, nullptr);
    }

    sigpipe_guard(const sigpipe_guard& other) = delete;
    sigpipe_guard& operator=(const sigpipe_guard& other) = delete;
    sigpipe_guard(sigpipe_guard&& other) = delete;
    sigpipe_guard& operator=(sigpipe_guard&& other) = delete;

    void take_back() const noexcept
    {
        if (_was_waiting) {
            return;
        }
        const timespec at_once{};
        while ((::sigtimedwait(&_sigpipe, nullptr, &at_once) < 0) && (errno == EINTR)) {
        }
    }

private:
    sigset_t _sigpipe{};
    sigset_t _before{};
    bool _was_waiting{ false };
};

}  // namespace

std::expected<pipe_ends, error> open_pipe()
{
    std::array<int, 2> ends{};
    if (::pipe2(ends.data(), O_CLOEXEC) != 0) {
        return std::unexpected(last_error("pipe2"));
    }
    return pipe_ends{ .reader = file_descriptor{ ends[0] }, .writer = file_descriptor{ ends[1] } };
}

std::expected<std::size_t, std::errc> write_without_signal(const int fd, const std::span<const std::byte> bytes) noexcept
{
    const sigpipe_guard guard;
    const ssize_t written = ::write(fd, bytes.data(), bytes.size());
    const auto failure = static_cast<std::errc>(errno);
    // One that wrote some before the reader went raises it as well.
    if (written != static_cast<ssize_t>(bytes.size())) {
        guard.take_back();
    }
    if (written < 0) {
        return std::unexpected(failure);
    }
    return static_cast<std::size_t>(written);
}

}  // namespace dross
