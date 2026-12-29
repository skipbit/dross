#include "dross/ipc/error.h"
#include "dross/ipc/shared_memory.h"
#include "dross/platform/file_descriptor.h"
#include "dross/type/error.h"
#include "ipc/shared_memory_layout.h"
#include "ipc/shared_memory_system.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fcntl.h>
#include <optional>
#include <span>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <unistd.h>
#include <utility>

namespace {

using dross::ipc::shared_memory;
using dross::ipc::shared_memory_reader;

static_assert(! std::is_copy_constructible_v<shared_memory>);
static_assert(! std::is_copy_constructible_v<shared_memory_reader>);
static_assert(std::is_nothrow_move_constructible_v<shared_memory>);
static_assert(std::is_nothrow_move_constructible_v<shared_memory_reader>);
static_assert(std::is_same_v<decltype(std::declval<const shared_memory&>().bytes()), std::span<const std::byte>>);
static_assert(std::is_same_v<decltype(std::declval<shared_memory_reader&>().bytes()), std::span<const std::byte>>);

// Writes a pattern a shifted or cut copy would not match.
void write_pattern(const std::span<std::byte> bytes)
{
    std::size_t at = 0;
    for (auto& one : bytes) {
        one = static_cast<std::byte>(at % 251);
        ++at;
    }
}

bool has_pattern(const std::span<const std::byte> bytes)
{
    std::size_t at = 0;
    return std::ranges::all_of(bytes, [&at](const std::byte one) {
        return one == static_cast<std::byte>(at++ % 251);
    });
}

// All of what fd holds, mapped to write until destroyed.
class writable_mapping final {
public:
    explicit writable_mapping(const int fd)
    {
        struct stat status { };
        EXPECT_EQ(::fstat(fd, &status), 0);
        const auto size = static_cast<std::size_t>(status.st_size);
        void* const start = ::mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        EXPECT_NE(start, MAP_FAILED);
        if (start != MAP_FAILED) {
            _bytes = { static_cast<std::byte*>(start), size };
        }
    }

    ~writable_mapping()
    {
        if (! _bytes.empty()) {
            ::munmap(_bytes.data(), _bytes.size());
        }
    }

    writable_mapping(const writable_mapping& other) = delete;
    writable_mapping(writable_mapping&& other) = delete;
    writable_mapping& operator=(const writable_mapping& other) = delete;
    writable_mapping& operator=(writable_mapping&& other) = delete;

    [[nodiscard]] std::span<std::byte> bytes() const noexcept
    {
        return _bytes;
    }

    [[nodiscard]] dross::shared_memory_trailer& trailer() const noexcept
    {
        return *reinterpret_cast<dross::shared_memory_trailer*>(_bytes.last(sizeof(dross::shared_memory_trailer)).data());
    }

private:
    std::span<std::byte> _bytes;
};

// Gives each test names of its own, removed at its end.
class shared_memory_test : public ::testing::Test {
protected:
    void TearDown() override
    {
        std::ignore = shared_memory::remove(_name);
        std::ignore = shared_memory::remove(other_name());
        std::ignore = shared_memory::remove(longest_name());
    }

    [[nodiscard]] const std::string& name() const
    {
        return _name;
    }

    [[nodiscard]] std::string other_name() const
    {
        return _name + "-b";
    }

    [[nodiscard]] std::string longest_name() const
    {
        return _name + std::string(30 - _name.size(), 'x');
    }

    // Makes what the name stands for without shared_memory.
    [[nodiscard]] dross::file_descriptor make_by_hand(const off_t size) const
    {
        const std::string path = "/" + _name;
        dross::file_descriptor made{ ::shm_open(path.c_str(), O_RDWR | O_CREAT | O_EXCL, S_IRUSR | S_IWUSR) };
        EXPECT_TRUE(made.valid());
        if (size != 0) {
            EXPECT_EQ(::ftruncate(made.get(), size), 0);
        }
        return made;
    }

private:
    std::string _name = "dross-test-" + std::to_string(::getpid());
};

using shared_memory_death_test = shared_memory_test;

TEST_F(shared_memory_test, a_reader_sees_what_was_written_at_the_size_it_was_made)
{
    // Around the trailer's alignment and the page sizes of 4 and 16 KiB.
    for (const std::size_t size : { 0U, 1U, 7U, 8U, 9U, 4071U, 4072U, 4073U, 4096U, 16360U, 16361U, 16384U, 3000001U }) {
        auto made = shared_memory::create(name(), size);
        ASSERT_TRUE(made.has_value()) << size << ": " << made.error().message();
        EXPECT_EQ(made->bytes().size(), size);
        write_pattern(made->bytes());

        const auto seen = shared_memory_reader::open(name());
        ASSERT_TRUE(seen.has_value()) << size << ": " << seen.error().message();
        EXPECT_EQ(seen->bytes().size(), size);
        EXPECT_TRUE(has_pattern(seen->bytes())) << size;
        EXPECT_EQ(made->name(), name());
    }
}

TEST_F(shared_memory_test, new_memory_is_all_zero_and_starts_on_a_page)
{
    const auto made = shared_memory::create(name(), 100000);
    ASSERT_TRUE(made.has_value());
    EXPECT_TRUE(std::ranges::all_of(made->bytes(), [](const std::byte one) {
        return one == std::byte{};
    }));
    const auto page = static_cast<std::uintptr_t>(::sysconf(_SC_PAGESIZE));
    EXPECT_EQ(reinterpret_cast<std::uintptr_t>(made->bytes().data()) % page, 0U);

    const auto seen = shared_memory_reader::open(name());
    ASSERT_TRUE(seen.has_value());
    EXPECT_EQ(reinterpret_cast<std::uintptr_t>(seen->bytes().data()) % page, 0U);
}

TEST_F(shared_memory_test, a_reader_shares_the_memory_instead_of_copying_it)
{
    auto made = shared_memory::create(name(), 16);
    ASSERT_TRUE(made.has_value());
    const auto seen = shared_memory_reader::open(name());
    ASSERT_TRUE(seen.has_value());
    made->bytes()[3] = std::byte{ 42 };
    EXPECT_EQ(seen->bytes()[3], std::byte{ 42 });
}

TEST_F(shared_memory_test, a_name_in_use_is_not_made_again)
{
    auto made = shared_memory::create(name(), 16);
    ASSERT_TRUE(made.has_value());
    write_pattern(made->bytes());

    const auto again = shared_memory::create(name(), 32);
    ASSERT_FALSE(again.has_value());
    EXPECT_EQ(again.error(), dross::error(std::errc::file_exists));

    const auto seen = shared_memory_reader::open(name());
    ASSERT_TRUE(seen.has_value());
    EXPECT_EQ(seen->bytes().size(), 16U);
    EXPECT_TRUE(has_pattern(seen->bytes()));
}

TEST_F(shared_memory_test, destroying_it_removes_the_name_and_leaves_readers_the_memory)
{
    std::optional<shared_memory_reader> seen;
    {
        auto made = shared_memory::create(name(), 5000);
        ASSERT_TRUE(made.has_value());
        write_pattern(made->bytes());
        auto opened = shared_memory_reader::open(name());
        ASSERT_TRUE(opened.has_value());
        seen.emplace(std::move(*opened));
    }
    const auto late = shared_memory_reader::open(name());
    ASSERT_FALSE(late.has_value());
    EXPECT_EQ(late.error(), dross::error(std::errc::no_such_file_or_directory));
    EXPECT_TRUE(has_pattern(seen->bytes()));
}

TEST_F(shared_memory_test, destroying_it_leaves_the_name_to_another_made_since)
{
    std::optional<shared_memory> first;
    {
        auto made = shared_memory::create(name(), 16);
        ASSERT_TRUE(made.has_value());
        first.emplace(std::move(*made));
    }
    ASSERT_TRUE(shared_memory::remove(name()).has_value());
    const auto second = shared_memory::create(name(), 32);
    ASSERT_TRUE(second.has_value());

    first.reset();
    const auto seen = shared_memory_reader::open(name());
    ASSERT_TRUE(seen.has_value());
    EXPECT_EQ(seen->bytes().size(), 32U);
}

TEST_F(shared_memory_test, removing_a_name_nothing_has_fails)
{
    const auto removed = shared_memory::remove(name());
    ASSERT_FALSE(removed.has_value());
    EXPECT_EQ(removed.error(), dross::error(std::errc::no_such_file_or_directory));
}

TEST_F(shared_memory_test, names_are_checked_the_same_everywhere)
{
    const auto check = [](const std::string& wrong, const std::errc why) {
        const auto made = shared_memory::create(wrong, 16);
        ASSERT_FALSE(made.has_value()) << wrong;
        EXPECT_EQ(made.error(), dross::error(why)) << wrong;
        const auto seen = shared_memory_reader::open(wrong);
        ASSERT_FALSE(seen.has_value()) << wrong;
        EXPECT_EQ(seen.error(), dross::error(why)) << wrong;
        const auto removed = shared_memory::remove(wrong);
        ASSERT_FALSE(removed.has_value()) << wrong;
        EXPECT_EQ(removed.error(), dross::error(why)) << wrong;
    };
    check("", std::errc::invalid_argument);
    check(".", std::errc::invalid_argument);
    check("..", std::errc::invalid_argument);
    check("/dross", std::errc::invalid_argument);
    check("dross/test", std::errc::invalid_argument);
    check(std::string{ "dross\0test", 10 }, std::errc::invalid_argument);
    check(std::string(31, 'd'), std::errc::filename_too_long);
}

TEST_F(shared_memory_test, a_name_of_30_characters_is_taken)
{
    const auto made = shared_memory::create(longest_name(), 16);
    ASSERT_TRUE(made.has_value()) << made.error().message();
    EXPECT_TRUE(shared_memory_reader::open(longest_name()).has_value());
}

TEST_F(shared_memory_test, a_size_the_system_cannot_count_is_refused_and_leaves_no_name)
{
    const auto made = shared_memory::create(name(), SIZE_MAX);
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error(), dross::error(std::errc::file_too_large));
    EXPECT_TRUE(shared_memory::create(name(), 16).has_value());
}

#if defined(__linux__)
TEST_F(shared_memory_test, too_little_room_is_told_when_it_is_made_and_leaves_no_name)
{
    const auto made = shared_memory::create(name(), std::size_t{ 1 } << 50U);
    ASSERT_FALSE(made.has_value());
    EXPECT_EQ(made.error(), dross::error(std::errc::no_space_on_device));
    EXPECT_TRUE(shared_memory::create(name(), 16).has_value());
}

TEST_F(shared_memory_death_test, a_fifo_of_the_name_is_refused_without_waiting)
{
    const std::string path = "/dev/shm/" + name();
    ASSERT_EQ(::mkfifo(path.c_str(), S_IRUSR | S_IWUSR), 0);
    EXPECT_EXIT(
        {
            ::alarm(10);
            const auto seen = shared_memory_reader::open(name());
            ::_exit((! seen && (seen.error() == dross::error(std::errc::bad_message))) ? 0 : 1);
        },
        ::testing::ExitedWithCode(0),
        "");
}

TEST_F(shared_memory_test, whether_the_name_is_lost_is_told_from_the_memory)
{
    const auto made = make_by_hand(0);
    EXPECT_FALSE(dross::shared_memory_lost_its_name(made.get()));
    ASSERT_TRUE(shared_memory::remove(name()).has_value());
    EXPECT_TRUE(dross::shared_memory_lost_its_name(made.get()));
    const auto again = make_by_hand(0);
    EXPECT_TRUE(dross::shared_memory_lost_its_name(made.get()));
    EXPECT_FALSE(dross::shared_memory_lost_its_name(again.get()));
}
#endif

TEST_F(shared_memory_test, memory_still_being_made_is_told_from_memory_of_another_kind)
{
    const auto opening_fails_with = [this](const std::errc why) {
        const auto seen = shared_memory_reader::open(name());
        ASSERT_FALSE(seen.has_value());
        EXPECT_EQ(seen.error(), dross::error(why));
    };
    {
        const auto empty = make_by_hand(0);
        opening_fails_with(std::errc::resource_unavailable_try_again);
        ASSERT_TRUE(shared_memory::remove(name()).has_value());
    }
    {
        const auto zeros = make_by_hand(16384);
        opening_fails_with(std::errc::resource_unavailable_try_again);
        ASSERT_TRUE(shared_memory::remove(name()).has_value());
    }
    const auto foreign = make_by_hand(16384);
    const writable_mapping memory{ foreign.get() };
    ASSERT_FALSE(memory.bytes().empty());
    std::ranges::fill(memory.bytes(), std::byte{ 1 });
    // The size stays 0 and so believable.
    memory.trailer().size = 0;
    opening_fails_with(std::errc::bad_message);
}

TEST_F(shared_memory_test, a_size_beyond_the_memory_is_not_believed)
{
    const auto made = shared_memory::create(name(), 16);
    ASSERT_TRUE(made.has_value());
    const std::string path = "/" + name();
    const dross::file_descriptor source{ ::shm_open(path.c_str(), O_RDWR, 0) };
    ASSERT_TRUE(source.valid());
    const writable_mapping memory{ source.get() };
    ASSERT_FALSE(memory.bytes().empty());
    memory.trailer().size = UINT64_MAX;
    const auto seen = shared_memory_reader::open(name());
    ASSERT_FALSE(seen.has_value());
    EXPECT_EQ(seen.error(), dross::error(std::errc::bad_message));
}

TEST_F(shared_memory_test, only_its_user_has_access)
{
    const auto made = shared_memory::create(name(), 16);
    ASSERT_TRUE(made.has_value());
    const std::string path = "/" + name();
    const dross::file_descriptor source{ ::shm_open(path.c_str(), O_RDONLY, 0) };
    ASSERT_TRUE(source.valid());
    struct stat status { };
    ASSERT_EQ(::fstat(source.get(), &status), 0);
    EXPECT_EQ(status.st_mode & 0777U, 0600U);
}

TEST_F(shared_memory_test, memory_the_system_keeps_from_this_user_is_told_as_another_users)
{
    if (::geteuid() == 0) {
        GTEST_SKIP() << "nothing is kept from root";
    }
    const std::string path = "/" + name();
    const dross::file_descriptor made{ ::shm_open(path.c_str(), O_RDWR | O_CREAT | O_EXCL, 0) };
    ASSERT_TRUE(made.valid());
    const auto seen = shared_memory_reader::open(name());
    ASSERT_FALSE(seen.has_value());
    EXPECT_EQ(seen.error(), dross::error(dross::ipc_errc::peer_not_same_user));
}

TEST_F(shared_memory_test, moving_hands_the_memory_and_the_name_over)
{
    auto first = shared_memory::create(name(), 16);
    auto second = shared_memory::create(other_name(), 32);
    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(second.has_value());

    *first = std::move(*second);
    EXPECT_EQ(first->name(), other_name());
    EXPECT_EQ(first->bytes().size(), 32U);
    EXPECT_EQ(second->name(), "");
    EXPECT_TRUE(second->bytes().empty());
    EXPECT_FALSE(shared_memory_reader::open(name()).has_value());

    auto seen = shared_memory_reader::open(other_name());
    ASSERT_TRUE(seen.has_value());
    const shared_memory_reader taken = std::move(*seen);
    EXPECT_EQ(taken.bytes().size(), 32U);
    EXPECT_TRUE(seen->bytes().empty());
}

TEST_F(shared_memory_death_test, another_process_reads_it)
{
    auto made = shared_memory::create(name(), 3000001);
    ASSERT_TRUE(made.has_value());
    write_pattern(made->bytes());
    EXPECT_EXIT(
        {
            const auto seen = shared_memory_reader::open(name());
            ::_exit((seen && (seen->bytes().size() == 3000001U) && has_pattern(seen->bytes())) ? 0 : 1);
        },
        ::testing::ExitedWithCode(0),
        "");
}

TEST_F(shared_memory_death_test, a_forked_child_leaves_the_name)
{
    auto made = shared_memory::create(name(), 16);
    ASSERT_TRUE(made.has_value());
    EXPECT_EXIT(
        {
            {
                const shared_memory taken = std::move(*made);
            }
            ::_exit(0);
        },
        ::testing::ExitedWithCode(0),
        "");
    EXPECT_TRUE(shared_memory_reader::open(name()).has_value());
}

TEST_F(shared_memory_death_test, one_left_by_a_process_that_ended_is_read_and_removed)
{
    EXPECT_EXIT(
        {
            auto made = shared_memory::create(name(), 5000);
            if (made) {
                write_pattern(made->bytes());
            }
            ::_exit(made ? 0 : 1);
        },
        ::testing::ExitedWithCode(0),
        "");

    const auto seen = shared_memory_reader::open(name());
    ASSERT_TRUE(seen.has_value());
    EXPECT_TRUE(has_pattern(seen->bytes()));

    const auto taken = shared_memory::create(name(), 16);
    ASSERT_FALSE(taken.has_value());
    EXPECT_EQ(taken.error(), dross::error(std::errc::file_exists));
    ASSERT_TRUE(shared_memory::remove(name()).has_value());
    EXPECT_TRUE(shared_memory::create(name(), 16).has_value());
}

}  // namespace
