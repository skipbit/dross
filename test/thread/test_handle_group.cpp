#include "thread/handle_group.h"

#include <gtest/gtest.h>

#include <memory>

namespace {

// Stands in for timer::storage and io_source::storage, which are private.
struct fake_storage {
    void invalidate()
    {
        ++invalidations;
        locked_while_invalidating = handles.lock() != nullptr;
    }

    dross::handle_group<fake_storage> handles;
    int invalidations = 0;
    bool locked_while_invalidating = false;
};

}  // namespace

TEST(handle_group_test, the_store_is_invalidated_once_when_the_last_handle_goes)
{
    const auto store = std::make_shared<fake_storage>();
    auto first = store->handles.first(store);
    auto copy = first;

    first.reset();
    EXPECT_EQ(store->invalidations, 0);

    copy.reset();
    EXPECT_EQ(store->invalidations, 1);
}

TEST(handle_group_test, the_reference_the_loop_holds_is_not_a_handle)
{
    const auto store = std::make_shared<fake_storage>();
    const auto loop_reference = store;

    {
        const auto handle = store->handles.first(store);
        EXPECT_EQ(handle.get(), store.get());
    }

    EXPECT_EQ(store->invalidations, 1);
}

TEST(handle_group_test, a_locked_handle_counts_as_a_handle)
{
    const auto store = std::make_shared<fake_storage>();
    auto first = store->handles.first(store);
    auto locked = store->handles.lock();

    first.reset();

    EXPECT_EQ(locked.get(), store.get());
    EXPECT_EQ(store->invalidations, 0);

    locked.reset();
    EXPECT_EQ(store->invalidations, 1);
}

TEST(handle_group_test, lock_is_empty_once_the_last_handle_has_gone)
{
    const auto store = std::make_shared<fake_storage>();
    auto handle = store->handles.first(store);

    handle.reset();

    EXPECT_EQ(store->handles.lock(), nullptr);
}

TEST(handle_group_test, lock_is_empty_while_the_store_is_invalidated)
{
    const auto store = std::make_shared<fake_storage>();
    auto handle = store->handles.first(store);

    handle.reset();

    EXPECT_EQ(store->invalidations, 1);
    EXPECT_FALSE(store->locked_while_invalidating);
}
