#include "dross/ipc/message_channel.h"
#include "dross/type/error.h"
#include "notification/subscriber_table.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace {

class quiet_channel final : public dross::ipc::message_channel {
public:
    std::expected<void, dross::error> send(std::span<const std::byte>) override
    {
        return {};
    }

    void close() override
    {
    }
};

using channels = std::vector<dross::subscriber_table::channel>;

class subscriber_table_test : public ::testing::Test {
protected:
    // The receivers of name, in the order of _one, _two and _three.
    [[nodiscard]] channels receivers(const dross::subscriber_table& table, std::string_view name) const
    {
        channels found = table.receivers(name);
        channels ordered;
        for (const auto& each : { _one, _two, _three }) {
            if (std::ranges::find(found, each) != found.end()) {
                ordered.push_back(each);
            }
        }
        EXPECT_EQ(ordered.size(), found.size());
        return ordered;
    }

    const dross::subscriber_table::channel _one = std::make_shared<quiet_channel>();
    const dross::subscriber_table::channel _two = std::make_shared<quiet_channel>();
    const dross::subscriber_table::channel _three = std::make_shared<quiet_channel>();
};

TEST_F(subscriber_table_test, a_name_added_before_the_connection_joined_is_ignored)
{
    dross::subscriber_table table;
    table.add(_one, "a");
    EXPECT_FALSE(table.wanted("a"));
    EXPECT_TRUE(table.receivers("a").empty());
}

TEST_F(subscriber_table_test, a_name_added_twice_counts_once)
{
    dross::subscriber_table table;
    table.join(_one);
    table.add(_one, "a");
    table.add(_one, "a");
    table.remove(_one, "a");
    EXPECT_FALSE(table.wanted("a"));
}

TEST_F(subscriber_table_test, a_name_stays_wanted_until_its_last_subscriber_goes)
{
    dross::subscriber_table table;
    table.join(_one);
    table.join(_two);
    table.add(_one, "a");
    table.add(_two, "a");
    table.remove(_one, "a");
    EXPECT_TRUE(table.wanted("a"));
    table.remove(_two, "a");
    EXPECT_FALSE(table.wanted("a"));
}

TEST_F(subscriber_table_test, leaving_drops_all_the_names_and_counts_of_the_connection)
{
    dross::subscriber_table table;
    table.join(_one);
    table.join(_two);
    table.add(_one, "a");
    table.add(_one, "b");
    table.add(_two, "b");
    table.leave(_one);
    EXPECT_FALSE(table.wanted("a"));
    EXPECT_TRUE(table.wanted("b"));
    EXPECT_EQ(receivers(table, "b"), channels{ _two });
    table.leave(_two);
    EXPECT_FALSE(table.wanted("b"));
}

TEST_F(subscriber_table_test, receivers_are_the_connections_with_that_name)
{
    dross::subscriber_table table;
    table.join(_one);
    table.join(_two);
    table.join(_three);
    table.add(_one, "a");
    table.add(_two, "b");
    table.add(_three, "a");
    EXPECT_EQ(receivers(table, "a"), (channels{ _one, _three }));
    EXPECT_EQ(receivers(table, "b"), channels{ _two });
    EXPECT_TRUE(table.receivers("c").empty());
}

TEST_F(subscriber_table_test, removing_an_unknown_name_or_connection_changes_nothing)
{
    dross::subscriber_table table;
    table.join(_one);
    table.add(_one, "a");
    table.remove(_one, "b");
    table.remove(_two, "a");
    table.leave(_two);
    EXPECT_TRUE(table.wanted("a"));
    EXPECT_EQ(receivers(table, "a"), channels{ _one });
}

TEST_F(subscriber_table_test, clearing_drops_every_connection_and_name)
{
    dross::subscriber_table table;
    table.join(_one);
    table.join(_two);
    table.add(_one, "a");
    table.add(_two, "b");
    table.clear();
    EXPECT_FALSE(table.wanted("a"));
    EXPECT_FALSE(table.wanted("b"));
    table.add(_one, "a");
    EXPECT_FALSE(table.wanted("a"));
}

TEST_F(subscriber_table_test, the_table_holds_the_channels_that_joined_until_they_leave)
{
    dross::subscriber_table table;
    std::weak_ptr<dross::ipc::message_channel> watched;
    {
        auto held = std::make_shared<quiet_channel>();
        watched = held;
        table.join(held);
    }
    EXPECT_FALSE(watched.expired());
    table.leave(watched.lock());
    EXPECT_TRUE(watched.expired());
}

}  // namespace
