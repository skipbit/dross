#include "dross/ipc/pipe.h"
#include "dross/thread/io_source.h"
#include "dross/thread/runloop.h"
#include "dross/type/error.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#if defined(__APPLE__)
#include <cerrno>
#endif
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdlib>
#include <fcntl.h>
#include <limits>
#include <pthread.h>
#include <span>
#include <string>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <system_error>
#include <thread>
#include <tuple>
#include <type_traits>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

using dross::ipc::pipe_reader;
using dross::ipc::pipe_writer;
using ends = dross::ipc::pipe;

static_assert(! std::is_copy_constructible_v<pipe_reader>);
static_assert(! std::is_copy_constructible_v<pipe_writer>);
static_assert(std::is_nothrow_move_constructible_v<pipe_reader>);
static_assert(std::is_nothrow_move_constructible_v<pipe_writer>);
static_assert(std::is_nothrow_move_assignable_v<pipe_reader>);
static_assert(std::is_nothrow_move_assignable_v<pipe_writer>);

ends make()
{
    auto made = ends::create();
    if (! made) {
        ADD_FAILURE() << made.error().message();
        std::abort();
    }
    return std::move(*made);
}

// Bytes a shifted or cut copy would not match.
std::vector<std::byte> pattern(const std::size_t size)
{
    std::vector<std::byte> bytes(size);
    std::size_t at = 0;
    for (auto& one : bytes) {
        one = static_cast<std::byte>(at % 251);
        ++at;
    }
    return bytes;
}

std::vector<std::byte> read_to_the_end(pipe_reader& reader)
{
    std::vector<std::byte> all;
    std::array<std::byte, 5000> buffer{};
    while (true) {
        const auto count = reader.read(buffer);
        if (! count) {
            ADD_FAILURE() << count.error().message();
            return all;
        }
        if (*count == 0) {
            return all;
        }
        const auto read = std::span{ buffer }.first(*count);
        all.insert(all.end(), read.begin(), read.end());
    }
}

std::string text(const std::vector<std::byte>& bytes)
{
    std::string made;
    for (const auto one : bytes) {
        made.push_back(static_cast<char>(one));
    }
    return made;
}

bool closes_on_exec(const int fd)
{
    return (static_cast<unsigned int>(::fcntl(fd, F_GETFD)) & static_cast<unsigned int>(FD_CLOEXEC)) != 0;
}

bool is_nonblocking(const int fd)
{
    return (static_cast<unsigned int>(::fcntl(fd, F_GETFL)) & static_cast<unsigned int>(O_NONBLOCK)) != 0;
}

bool sigpipe_is_pending()
{
    sigset_t pending{};
    sigpending(&pending);
    return sigismember(&pending, SIGPIPE) == 1;
}

bool sigpipe_is_blocked()
{
    sigset_t blocked{};
    pthread_sigmask(SIG_SETMASK, nullptr, &blocked);
    return sigismember(&blocked, SIGPIPE) == 1;
}

// Blocks SIGPIPE on this thread, and on destruction drops one that is pending
// and puts the mask back.
class blocked_sigpipe final {
public:
    blocked_sigpipe()
    {
        sigemptyset(&_set);
        sigaddset(&_set, SIGPIPE);
        pthread_sigmask(SIG_BLOCK, &_set, &_before);
    }

    ~blocked_sigpipe()
    {
        if (sigpipe_is_pending()) {
            int taken = 0;
            sigwait(&_set, &taken);
        }
        pthread_sigmask(SIG_SETMASK, &_before, nullptr);
    }

    blocked_sigpipe(const blocked_sigpipe& other) = delete;
    blocked_sigpipe& operator=(const blocked_sigpipe& other) = delete;
    blocked_sigpipe(blocked_sigpipe&& other) = delete;
    blocked_sigpipe& operator=(blocked_sigpipe&& other) = delete;

private:
    sigset_t _set{};
    sigset_t _before{};
};

// More address space than one call to the system may ask for on macOS. None of
// it is touched but what a test uses.
class huge_buffer final {
public:
    huge_buffer()
        : _start{ ::mmap(nullptr, kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0) }
    {
    }

    ~huge_buffer()
    {
        if (valid()) {
            ::munmap(_start, kSize);
        }
    }

    huge_buffer(const huge_buffer& other) = delete;
    huge_buffer& operator=(const huge_buffer& other) = delete;
    huge_buffer(huge_buffer&& other) = delete;
    huge_buffer& operator=(huge_buffer&& other) = delete;

    [[nodiscard]] bool valid() const
    {
        return _start != MAP_FAILED;
    }

    [[nodiscard]] std::span<std::byte> bytes() const
    {
        return { static_cast<std::byte*>(_start), kSize };
    }

private:
    static constexpr std::size_t kSize = static_cast<std::size_t>(std::numeric_limits<int>::max()) + 4096;
    void* _start;
};

std::atomic<int>& interruptions()
{
    static std::atomic<int> count{ 0 };
    return count;
}

// Has SIGUSR1 interrupt the calls it arrives in rather than start them again.
class interrupting_signal final {
public:
    interrupting_signal()
    {
        interruptions() = 0;
        struct sigaction action { };
        action.sa_handler = [](int) {
            ++interruptions();
        };
        sigemptyset(&action.sa_mask);
        sigaction(SIGUSR1, &action, &_before);
    }

    ~interrupting_signal()
    {
        sigaction(SIGUSR1, &_before, nullptr);
    }

    interrupting_signal(const interrupting_signal& other) = delete;
    interrupting_signal& operator=(const interrupting_signal& other) = delete;
    interrupting_signal(interrupting_signal&& other) = delete;
    interrupting_signal& operator=(interrupting_signal&& other) = delete;

    static void send(const pthread_t target, const int times)
    {
        for (int i = 0; i < times; ++i) {
            pthread_kill(target, SIGUSR1);
            std::this_thread::sleep_for(std::chrono::milliseconds{ 1 });
        }
    }

private:
    struct sigaction _before { };
};

}  // namespace

TEST(pipe_test, what_is_written_is_read_in_order)
{
    auto [reader, writer] = make();
    const auto sent = pattern(1000);
    const auto first = writer.write(std::span{ sent }.first(400));
    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(*first, 400U);
    const auto second = writer.write(std::span{ sent }.subspan(400));
    ASSERT_TRUE(second.has_value());
    EXPECT_EQ(*second, 600U);
    {
        const auto closed = std::move(writer);
    }
    EXPECT_EQ(read_to_the_end(reader), sent);
}

TEST(pipe_test, both_ends_wait_and_close_on_exec)
{
    const auto made = make();
    EXPECT_TRUE(closes_on_exec(made.reader.fd()));
    EXPECT_TRUE(closes_on_exec(made.writer.fd()));
    EXPECT_FALSE(is_nonblocking(made.reader.fd()));
    EXPECT_FALSE(is_nonblocking(made.writer.fd()));
}

TEST(pipe_test, the_ends_keep_off_the_standard_streams)
{
    const pid_t child = ::fork();
    ASSERT_GE(child, 0);
    if (child == 0) {
        ::close(STDIN_FILENO);
        ::close(STDOUT_FILENO);
        ::close(STDERR_FILENO);
        const auto made = ends::create();
        const bool kept_off = made && (made->reader.fd() > STDERR_FILENO) && (made->writer.fd() > STDERR_FILENO);
        const bool left_open = (::fcntl(STDIN_FILENO, F_GETFD) != -1) || (::fcntl(STDOUT_FILENO, F_GETFD) != -1);
        const bool close = kept_off && closes_on_exec(made->reader.fd()) && closes_on_exec(made->writer.fd());
        ::_exit((close && ! left_open) ? 0 : 1);
    }
    int status = 0;
    ASSERT_EQ(::waitpid(child, &status, 0), child);
    EXPECT_TRUE(WIFEXITED(status) && (WEXITSTATUS(status) == 0));
}

TEST(pipe_test, a_waiting_write_returns_once_all_is_taken)
{
    auto [reader, writer] = make();
    const auto sent = pattern(1000000);
    std::vector<std::byte> received;
    std::thread other{ [&received, &reader] {
        received = read_to_the_end(reader);
    } };
    const auto written = writer.write(sent);
    {
        const auto closed = std::move(writer);
    }
    other.join();
    ASSERT_TRUE(written.has_value());
    EXPECT_EQ(*written, sent.size());
    EXPECT_EQ(received, sent);
}

TEST(pipe_test, reading_without_waiting_tells_nothing_from_the_end)
{
    auto [reader, writer] = make();
    ASSERT_TRUE(reader.set_nonblocking(true).has_value());
    std::array<std::byte, 8> buffer{};
    const auto nothing = reader.read(buffer);
    ASSERT_FALSE(nothing.has_value());
    EXPECT_EQ(nothing.error(), dross::error(std::errc::resource_unavailable_try_again));

    {
        const auto closed = std::move(writer);
    }
    const auto end = reader.read(buffer);
    ASSERT_TRUE(end.has_value());
    EXPECT_EQ(*end, 0U);
}

TEST(pipe_test, writing_without_waiting_writes_what_there_is_room_for)
{
    auto [reader, writer] = make();
    ASSERT_TRUE(writer.set_nonblocking(true).has_value());
    const auto sent = pattern(1000000);
    const auto written = writer.write(sent);
    ASSERT_TRUE(written.has_value());
    EXPECT_GT(*written, 0U);
    EXPECT_LT(*written, sent.size());

    const auto more = writer.write(sent);
    ASSERT_TRUE(more.has_value());
    EXPECT_EQ(*more, 0U);

    {
        const auto closed = std::move(writer);
    }
    EXPECT_TRUE(std::ranges::equal(read_to_the_end(reader), std::span{ sent }.first(*written)));
}

TEST(pipe_test, waiting_is_chosen_for_each_end_and_can_be_put_back)
{
    auto [reader, writer] = make();
    ASSERT_TRUE(reader.set_nonblocking(true).has_value());
    EXPECT_TRUE(is_nonblocking(reader.fd()));
    EXPECT_FALSE(is_nonblocking(writer.fd()));

    ASSERT_TRUE(writer.set_nonblocking(true).has_value());
    ASSERT_TRUE(reader.set_nonblocking(false).has_value());
    EXPECT_FALSE(is_nonblocking(reader.fd()));
    EXPECT_TRUE(is_nonblocking(writer.fd()));
}

// SIGPIPE is left at its default here, which would end the test program.
TEST(pipe_test, writing_when_the_reader_has_gone_fails_without_a_signal)
{
    auto [reader, writer] = make();
    {
        const auto closed = std::move(reader);
    }
    const auto written = writer.write(pattern(1));
    ASSERT_FALSE(written.has_value());
    EXPECT_EQ(written.error(), dross::error(std::errc::broken_pipe));
}

TEST(pipe_test, a_reader_that_goes_ends_a_waiting_write)
{
    auto [reader, writer] = make();
    std::thread other{ [gone = std::move(reader)]() mutable {
        std::array<std::byte, 100> buffer{};
        EXPECT_TRUE(gone.read(buffer).has_value());
        const auto closed = std::move(gone);
    } };
    const auto written = writer.write(pattern(1000000));
    other.join();
    ASSERT_FALSE(written.has_value());
    EXPECT_EQ(written.error(), dross::error(std::errc::broken_pipe));
}

TEST(pipe_test, a_failed_write_leaves_no_signal_pending)
{
    auto [reader, writer] = make();
    {
        const auto closed = std::move(reader);
    }
    const blocked_sigpipe blocked;
    EXPECT_FALSE(writer.write(pattern(1)).has_value());
    EXPECT_FALSE(sigpipe_is_pending());
}

TEST(pipe_test, a_failed_write_keeps_a_signal_that_was_pending)
{
    auto [reader, writer] = make();
    {
        const auto closed = std::move(reader);
    }
    const blocked_sigpipe blocked;
    ASSERT_EQ(raise(SIGPIPE), 0);
    EXPECT_FALSE(writer.write(pattern(1)).has_value());
    EXPECT_TRUE(sigpipe_is_pending());
}

TEST(pipe_test, a_write_leaves_the_signal_unblocked)
{
    auto [reader, writer] = make();
    ASSERT_FALSE(sigpipe_is_blocked());
    EXPECT_TRUE(writer.write(pattern(1)).has_value());
    EXPECT_FALSE(sigpipe_is_blocked());
    {
        const auto closed = std::move(reader);
    }
    EXPECT_FALSE(writer.write(pattern(1)).has_value());
    EXPECT_FALSE(sigpipe_is_blocked());
}

TEST(pipe_test, a_child_still_gets_the_signal_for_its_own_writes)
{
    auto [reader, writer] = make();
    {
        const auto closed = std::move(reader);
    }
    const pid_t child = ::fork();
    ASSERT_GE(child, 0);
    if (child == 0) {
        std::ignore = ::signal(SIGPIPE, SIG_DFL);
        std::ignore = ::write(writer.fd(), "x", 1);
        ::_exit(0);
    }
    int status = 0;
    ASSERT_EQ(::waitpid(child, &status, 0), child);
    ASSERT_TRUE(WIFSIGNALED(status));
    EXPECT_EQ(WTERMSIG(status), SIGPIPE);
}

#if defined(__APPLE__)
// Every copy of the end shares F_SETNOSIGPIPE, the child's too.
TEST(pipe_test, an_end_written_to_raises_no_signal_in_a_child)
{
    auto [reader, writer] = make();
    ASSERT_TRUE(writer.write(pattern(1)).has_value());
    {
        const auto closed = std::move(reader);
    }
    const pid_t child = ::fork();
    ASSERT_GE(child, 0);
    if (child == 0) {
        std::ignore = ::signal(SIGPIPE, SIG_DFL);
        const bool refused = (::write(writer.fd(), "x", 1) == -1) && (errno == EPIPE);
        ::_exit(refused ? 0 : 1);
    }
    int status = 0;
    ASSERT_EQ(::waitpid(child, &status, 0), child);
    EXPECT_TRUE(WIFEXITED(status) && (WEXITSTATUS(status) == 0));
}
#endif

TEST(pipe_test, a_program_writes_to_the_end_given_to_it)
{
    auto [reader, writer] = make();
    const pid_t child = ::fork();
    ASSERT_GE(child, 0);
    if (child == 0) {
        ::dup2(writer.fd(), STDOUT_FILENO);
        ::execl("/bin/sh", "sh", "-c", "printf 'from the child'", static_cast<char*>(nullptr));
        ::_exit(127);
    }
    {
        const auto closed = std::move(writer);
    }
    EXPECT_EQ(text(read_to_the_end(reader)), "from the child");
    int status = 0;
    ASSERT_EQ(::waitpid(child, &status, 0), child);
    EXPECT_TRUE(WIFEXITED(status) && (WEXITSTATUS(status) == 0));
}

TEST(pipe_test, a_signal_does_not_end_a_waiting_read)
{
    auto [reader, writer] = make();
    const interrupting_signal signal;
    std::thread other{ [target = pthread_self(), &writer] {
        interrupting_signal::send(target, 50);
        EXPECT_TRUE(writer.write(pattern(3)).has_value());
    } };
    std::array<std::byte, 8> buffer{};
    const auto count = reader.read(buffer);
    other.join();
    ASSERT_TRUE(count.has_value()) << count.error().message();
    EXPECT_EQ(*count, 3U);
    EXPECT_GT(interruptions().load(), 0);
}

TEST(pipe_test, a_signal_does_not_end_a_waiting_write)
{
    auto [reader, writer] = make();
    const interrupting_signal signal;
    const auto sent = pattern(1000000);
    std::vector<std::byte> received;
    std::thread other{ [target = pthread_self(), &received, &reader] {
        interrupting_signal::send(target, 50);
        received = read_to_the_end(reader);
    } };
    const auto written = writer.write(sent);
    {
        const auto closed = std::move(writer);
    }
    other.join();
    ASSERT_TRUE(written.has_value()) << written.error().message();
    EXPECT_EQ(*written, sent.size());
    EXPECT_EQ(received, sent);
    EXPECT_GT(interruptions().load(), 0);
}

TEST(pipe_test, a_run_loop_watches_an_end)
{
    auto [reader, writer] = make();
    ASSERT_TRUE(reader.set_nonblocking(true).has_value());
    const auto sent = pattern(200000);
    std::vector<std::byte> received;
    auto loop = dross::runloop::current();
    const auto source = dross::io_source::watch(
        reader.fd(), dross::io_source::interest::read, [&received, &reader, &loop](dross::io_source self, dross::io_source::readiness) {
        std::array<std::byte, 5000> buffer{};
        const auto count = reader.read(buffer);
        if (count && (*count > 0)) {
            const auto read = std::span{ buffer }.first(*count);
            received.insert(received.end(), read.begin(), read.end());
            return;
        }
        EXPECT_TRUE(count.has_value());
        self.invalidate();
        loop.quit();
    });
    ASSERT_TRUE(source.has_value());
    std::thread other{ [&sent, end = std::move(writer)]() mutable {
        EXPECT_TRUE(end.write(sent).has_value());
        const auto closed = std::move(end);
    } };
    loop.run();
    other.join();
    EXPECT_EQ(received, sent);
}

TEST(pipe_test, an_empty_span_reads_and_writes_nothing)
{
    auto [reader, writer] = make();
    const auto written = writer.write({});
    ASSERT_TRUE(written.has_value());
    EXPECT_EQ(*written, 0U);
    const auto count = reader.read({});
    ASSERT_TRUE(count.has_value());
    EXPECT_EQ(*count, 0U);
}

TEST(pipe_test, more_than_one_call_can_take_is_written_and_read)
{
    const huge_buffer huge;
    ASSERT_TRUE(huge.valid());
    auto [reader, writer] = make();
    ASSERT_TRUE(writer.set_nonblocking(true).has_value());
    const auto written = writer.write(huge.bytes());
    ASSERT_TRUE(written.has_value()) << written.error().message();
    EXPECT_GT(*written, 0U);
    const auto count = reader.read(huge.bytes());
    ASSERT_TRUE(count.has_value()) << count.error().message();
    EXPECT_GT(*count, 0U);
}

TEST(pipe_test, moved_from_ends_have_no_descriptor)
{
    auto [reader, writer] = make();
    const int reading = reader.fd();
    const int writing = writer.fd();
    const auto taken_reader = std::move(reader);
    const auto taken_writer = std::move(writer);
    EXPECT_EQ(taken_reader.fd(), reading);
    EXPECT_EQ(taken_writer.fd(), writing);
    EXPECT_TRUE(taken_reader.valid());
    EXPECT_TRUE(taken_writer.valid());

    EXPECT_FALSE(reader.valid());
    EXPECT_FALSE(writer.valid());
    EXPECT_EQ(reader.fd(), -1);
    EXPECT_EQ(writer.fd(), -1);
    std::array<std::byte, 1> one{};
    const auto count = reader.read(one);
    ASSERT_FALSE(count.has_value());
    EXPECT_EQ(count.error(), dross::error(std::errc::bad_file_descriptor));
    const auto written = writer.write(one);
    ASSERT_FALSE(written.has_value());
    EXPECT_EQ(written.error(), dross::error(std::errc::bad_file_descriptor));
    EXPECT_FALSE(reader.set_nonblocking(true).has_value());
}
