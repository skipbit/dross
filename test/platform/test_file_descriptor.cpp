#include "dross/platform/file_descriptor.h"

#include <gtest/gtest.h>

#include <fcntl.h>
#include <type_traits>
#include <utility>

namespace {

using dross::file_descriptor;

static_assert(! std::is_copy_constructible_v<file_descriptor>);
static_assert(! std::is_copy_assignable_v<file_descriptor>);
static_assert(std::is_nothrow_move_constructible_v<file_descriptor>);
static_assert(std::is_nothrow_move_assignable_v<file_descriptor>);
static_assert(! std::is_convertible_v<int, file_descriptor>);

int open_one()
{
    const int fd = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    EXPECT_GE(fd, 0);
    return fd;
}

bool is_open(const int fd)
{
    return ::fcntl(fd, F_GETFD) != -1;
}

}  // namespace

TEST(file_descriptor_test, destruction_closes_the_descriptor)
{
    const int fd = open_one();
    {
        const file_descriptor owner{ fd };
        EXPECT_TRUE(owner.valid());
        EXPECT_EQ(owner.get(), fd);
        EXPECT_TRUE(is_open(fd));
    }
    EXPECT_FALSE(is_open(fd));
}

TEST(file_descriptor_test, one_without_a_descriptor_is_empty)
{
    const file_descriptor none;
    EXPECT_FALSE(none.valid());
    EXPECT_EQ(none.get(), -1);

    const file_descriptor refused{ -1 };
    EXPECT_FALSE(refused.valid());
    EXPECT_EQ(refused.get(), -1);

    const file_descriptor negative{ -100 };
    EXPECT_FALSE(negative.valid());
    EXPECT_EQ(negative.get(), -1);
}

TEST(file_descriptor_test, moving_hands_the_descriptor_over)
{
    const int fd = open_one();
    file_descriptor first{ fd };
    {
        const file_descriptor second{ std::move(first) };
        EXPECT_EQ(second.get(), fd);
        EXPECT_FALSE(first.valid());
        EXPECT_EQ(first.get(), -1);
        EXPECT_TRUE(is_open(fd));
    }
    EXPECT_FALSE(is_open(fd));
}

TEST(file_descriptor_test, move_assignment_closes_what_was_owned)
{
    const int replaced = open_one();
    const int taken = open_one();
    file_descriptor target{ replaced };
    file_descriptor source{ taken };

    target = std::move(source);
    EXPECT_FALSE(is_open(replaced));
    EXPECT_TRUE(is_open(taken));
    EXPECT_EQ(target.get(), taken);

    target = file_descriptor{};
    EXPECT_FALSE(is_open(taken));
    EXPECT_FALSE(target.valid());
}

TEST(file_descriptor_test, assigning_to_itself_keeps_the_descriptor)
{
    const int fd = open_one();
    file_descriptor owner{ fd };
    file_descriptor& same = owner;
    owner = std::move(same);
    EXPECT_EQ(owner.get(), fd);
    EXPECT_TRUE(is_open(fd));
}
