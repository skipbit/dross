#include "dross/platform/file_descriptor.h"

#include <algorithm>
#include <unistd.h>
#include <utility>

namespace dross {

file_descriptor::file_descriptor(const int fd) noexcept
    : _fd{ std::max(fd, -1) }
{
}

file_descriptor::file_descriptor(file_descriptor&& other) noexcept
    : _fd{ std::exchange(other._fd, -1) }
{
}

file_descriptor& file_descriptor::operator=(file_descriptor&& other) noexcept
{
    // What this owned goes to taken, which closes it. Assigning to itself
    // gives the descriptor back.
    file_descriptor taken{ std::move(other) };
    std::swap(_fd, taken._fd);
    return *this;
}

file_descriptor::~file_descriptor()
{
    if (valid()) {
        ::close(_fd);
    }
}

bool file_descriptor::valid() const noexcept
{
    return _fd >= 0;
}

int file_descriptor::get() const noexcept
{
    return _fd;
}

}  // namespace dross
