#pragma once

#include <gtest/gtest.h>

#include <array>
#include <sys/socket.h>
#include <unistd.h>

namespace dross_test {

// A connected pair of stream sockets, closed at the end of the test.
class socket_pair final {
public:
    socket_pair()
    {
        EXPECT_EQ(::socketpair(AF_UNIX, SOCK_STREAM, 0, _fds.data()), 0);
    }

    ~socket_pair()
    {
        close_one();
        close_other();
    }

    socket_pair(const socket_pair& other) = delete;
    socket_pair(socket_pair&& other) = delete;
    socket_pair& operator=(const socket_pair& other) = delete;
    socket_pair& operator=(socket_pair&& other) = delete;

    [[nodiscard]] int one() const noexcept
    {
        return _fds[0];
    }

    [[nodiscard]] int other() const noexcept
    {
        return _fds[1];
    }

    void close_other() noexcept
    {
        if (_fds[1] >= 0) {
            ::close(_fds[1]);
            _fds[1] = -1;
        }
    }

private:
    void close_one() noexcept
    {
        if (_fds[0] >= 0) {
            ::close(_fds[0]);
            _fds[0] = -1;
        }
    }

    std::array<int, 2> _fds{ -1, -1 };
};

inline void send_byte(const int fd)
{
    const char byte = 'x';
    EXPECT_EQ(::write(fd, &byte, 1), 1);
}

inline void take_byte(const int fd)
{
    char byte = 0;
    EXPECT_EQ(::read(fd, &byte, 1), 1);
}

}  // namespace dross_test
