// json.h alone brings the conversions of containers here, so this fails to
// compile when it leaves one out.
#include "dross/format/json.h"

#include <gtest/gtest.h>

#include <map>
#include <string>
#include <vector>

TEST(json_header_test, containers_are_written_and_read_with_the_header_alone)
{
    const std::map<std::string, std::vector<int>> object{ { "a", { 1, 2 } } };

    const auto text = dross::json::serialize(object);
    ASSERT_TRUE(text.has_value());
    EXPECT_EQ((dross::json::deserialize<std::map<std::string, std::vector<int>>>(*text)), object);
}
