#include "dross/type/error.h"
#include "ipc/shared_memory_layout.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <system_error>
#include <utility>
#include <vector>

namespace {

constexpr std::size_t kTrailerSize = sizeof(dross::shared_memory_trailer);

// Memory of size bytes, all zero, aligned as a mapping is for the trailer.
class zeroed_memory final {
public:
    explicit zeroed_memory(const std::size_t size)
        : _words((size + sizeof(std::uint64_t) - 1) / sizeof(std::uint64_t))
        , _size{ size }
    {
    }

    [[nodiscard]] std::span<std::byte> bytes() noexcept
    {
        return std::as_writable_bytes(std::span{ _words }).first(_size);
    }

private:
    std::vector<std::uint64_t> _words;
    std::size_t _size;
};

void expect_refused(const std::span<const std::byte> whole, const std::errc why)
{
    const auto read = dross::read_shared_memory_trailer(whole);
    ASSERT_FALSE(read.has_value()) << whole.size();
    EXPECT_EQ(read.error(), dross::error(why)) << whole.size();
}

TEST(shared_memory_layout_test, empty_or_all_zero_memory_is_still_being_made)
{
    expect_refused({}, std::errc::resource_unavailable_try_again);
    // The sizes seen while the memory grows are multiples of 1 MiB.
    for (const std::size_t size : { kTrailerSize, std::size_t{ 16384 }, std::size_t{ 1 } << 20U, std::size_t{ 3 } << 20U }) {
        zeroed_memory memory{ size };
        expect_refused(memory.bytes(), std::errc::resource_unavailable_try_again);
    }
}

TEST(shared_memory_layout_test, a_size_no_trailer_can_end_is_of_another_kind)
{
    for (const std::size_t size : { std::size_t{ 1 }, kTrailerSize - 8, kTrailerSize + 4, std::size_t{ 16383 } }) {
        zeroed_memory memory{ size };
        expect_refused(memory.bytes(), std::errc::bad_message);
    }
}

TEST(shared_memory_layout_test, another_mark_is_of_another_kind)
{
    zeroed_memory memory{ 64 };
    // The last number, where the size would be, stays 0 and so believable.
    std::ranges::fill(memory.bytes().first(64 - sizeof(std::uint64_t)), std::byte{ 1 });
    expect_refused(memory.bytes(), std::errc::bad_message);
}

TEST(shared_memory_layout_test, what_is_written_is_read_back)
{
    zeroed_memory memory{ 64 };
    dross::write_shared_memory_trailer(memory.bytes(), 42, 9);
    const auto read = dross::read_shared_memory_trailer(memory.bytes());
    ASSERT_TRUE(read.has_value()) << read.error().message();
    EXPECT_EQ(read->id, 42U);
    EXPECT_EQ(read->size, 9U);
}

TEST(shared_memory_layout_test, a_size_beyond_the_memory_is_not_believed)
{
    zeroed_memory memory{ 64 };
    constexpr std::size_t kLargest = 64 - kTrailerSize;
    dross::write_shared_memory_trailer(memory.bytes(), 42, kLargest);
    const auto read = dross::read_shared_memory_trailer(memory.bytes());
    ASSERT_TRUE(read.has_value()) << read.error().message();
    EXPECT_EQ(read->size, kLargest);

    dross::write_shared_memory_trailer(memory.bytes(), 42, kLargest + 1);
    expect_refused(memory.bytes(), std::errc::bad_message);
}

TEST(shared_memory_layout_test, the_whole_size_holds_the_bytes_aligned_and_the_trailer)
{
    for (const auto& [size, aligned] : { std::pair{ 0U, 0U }, { 1U, 8U }, { 7U, 8U }, { 8U, 8U }, { 9U, 16U }, { 4096U, 4096U } }) {
        const auto whole = dross::shared_memory_whole_size(size);
        ASSERT_TRUE(whole.has_value()) << size;
        EXPECT_EQ(*whole, aligned + kTrailerSize) << size;
    }
}

TEST(shared_memory_layout_test, a_size_the_system_cannot_count_has_no_whole_size)
{
    const auto whole = dross::shared_memory_whole_size(SIZE_MAX);
    ASSERT_FALSE(whole.has_value());
    EXPECT_EQ(whole.error(), dross::error(std::errc::file_too_large));
}

}  // namespace
