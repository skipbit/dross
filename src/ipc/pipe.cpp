#include "dross/ipc/pipe.h"

#include "dross/platform/file_descriptor.h"
#include "dross/type/error.h"
#include "ipc/pipe_system.h"
#include "platform/last_error.h"

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <fcntl.h>
#include <limits>
#include <span>
#include <sys/types.h>
#include <system_error>
#include <unistd.h>
#include <utility>

namespace dross::ipc {

namespace {

// macOS refuses a call for more than INT_MAX bytes.
constexpr std::size_t kMostInOneCall = std::numeric_limits<int>::max();

[[nodiscard]] std::expected<void, error> set_nonblocking_at(const int fd, const bool on)
{
    const int status = ::fcntl(fd, F_GETFL);
    if (status < 0) {
        return std::unexpected(last_error("fcntl"));
    }
    constexpr unsigned int kFlag = O_NONBLOCK;
    const auto others = static_cast<unsigned int>(status) & ~kFlag;
    if (::fcntl(fd, F_SETFL, on ? (others | kFlag) : others) != 0) {
        return std::unexpected(last_error("fcntl"));
    }
    return {};
}

}  // namespace

pipe_reader::pipe_reader(file_descriptor end) noexcept
    : _end{ std::move(end) }
{
}

pipe_reader::pipe_reader(pipe_reader&& other) noexcept = default;

pipe_reader& pipe_reader::operator=(pipe_reader&& other) noexcept = default;

pipe_reader::~pipe_reader() = default;

std::expected<std::size_t, error> pipe_reader::read(const std::span<std::byte> buffer)
{
    const auto asked = buffer.first(std::min(buffer.size(), kMostInOneCall));
    while (true) {
        const ssize_t count = ::read(_end.get(), asked.data(), asked.size());
        if (count >= 0) {
            return static_cast<std::size_t>(count);
        }
        if (errno != EINTR) {
            return std::unexpected(last_error("read"));
        }
    }
}

std::expected<void, error> pipe_reader::set_nonblocking(const bool on)
{
    return set_nonblocking_at(_end.get(), on);
}

bool pipe_reader::valid() const noexcept
{
    return _end.valid();
}

int pipe_reader::fd() const noexcept
{
    return _end.get();
}

pipe_writer::pipe_writer(file_descriptor end) noexcept
    : _end{ std::move(end) }
{
}

pipe_writer::pipe_writer(pipe_writer&& other) noexcept = default;

pipe_writer& pipe_writer::operator=(pipe_writer&& other) noexcept = default;

pipe_writer::~pipe_writer() = default;

std::expected<std::size_t, error> pipe_writer::write(const std::span<const std::byte> bytes)
{
    auto rest = bytes;
    while (! rest.empty()) {
        const auto count = write_without_signal(_end.get(), rest.first(std::min(rest.size(), kMostInOneCall)));
        if (count) {
            rest = rest.subspan(*count);
            continue;
        }
        if (count.error() == std::errc::resource_unavailable_try_again) {
            break;
        }
        if (count.error() != std::errc::interrupted) {
            return std::unexpected(error{ count.error(), "write" });
        }
    }
    return bytes.size() - rest.size();
}

std::expected<void, error> pipe_writer::set_nonblocking(const bool on)
{
    return set_nonblocking_at(_end.get(), on);
}

bool pipe_writer::valid() const noexcept
{
    return _end.valid();
}

int pipe_writer::fd() const noexcept
{
    return _end.get();
}

std::expected<pipe, error> pipe::create()
{
    auto made = open_pipe();
    if (! made) {
        return std::unexpected(std::move(made).error());
    }
    return pipe{ .reader = pipe_reader{ std::move(made->reader) }, .writer = pipe_writer{ std::move(made->writer) } };
}

}  // namespace dross::ipc
