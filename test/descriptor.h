#pragma once

#include <fcntl.h>

namespace dross_test {

// Whether fd names an open descriptor.
inline bool is_open(const int fd)
{
    return ::fcntl(fd, F_GETFD) != -1;
}

}  // namespace dross_test
