#include "dross/type/array.h"
#include "dross/type/dictionary.h"
#include "dross/type/value.h"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <utility>

namespace {

// Deep enough to use up an 8 MiB stack at 17 bytes a level.
constexpr int kTooDeepForTheStack = 500'000;

// The library recurses down to 64 levels, so these are on both sides of
// where it stops and of twice that.
constexpr std::array kAroundTheRecursionLimit{ 1, 2, 63, 64, 65, 66, 127, 128, 129, 130, 200 };

enum class shape : std::uint8_t {
    arrays,
    dictionaries,
    both
};

dross::value wrap_in_array(dross::value inner)
{
    dross::array a;
    a.append(std::move(inner));
    return a;
}

dross::value wrap_in_dictionary(dross::value inner)
{
    dross::dictionary d;
    d["key"] = std::move(inner);
    return d;
}

dross::value nested(const shape of, const int levels, const int innermost)
{
    dross::value v{ innermost };
    for (int level = 0; level < levels; ++level) {
        const bool in_array = (of == shape::arrays) || ((of == shape::both) && (level % 2 == 0));
        v = in_array ? wrap_in_array(std::move(v)) : wrap_in_dictionary(std::move(v));
    }
    return v;
}

// Two branches at every level, so that a level put off has others beside it.
dross::value branching(const int levels, const int innermost)
{
    dross::value v{ innermost };
    for (int level = 0; level < levels; ++level) {
        dross::array beside{ dross::value{ level }, dross::array{ dross::value{ -level } } };
        dross::dictionary d;
        d["after"] = beside;
        d["before"] = std::move(beside);
        d["deeper"] = std::move(v);
        v = std::move(d);
    }
    return v;
}

// Follows the single branch down without the operations under test.
int levels_of(const dross::value& v)
{
    int levels = 0;
    const dross::value* at = &v;
    while (true) {
        if (const auto* const a = at->get_if<dross::array>()) {
            at = &(*a)[0];
        } else if (const auto* const d = at->get_if<dross::dictionary>()) {
            at = &(*d)["key"];
        } else {
            return levels;
        }
        ++levels;
    }
}

}  // namespace

TEST(nesting_test, a_value_too_deep_for_the_stack_is_destroyed)
{
    const dross::value v = nested(shape::both, kTooDeepForTheStack, 1);
    EXPECT_EQ(levels_of(v), kTooDeepForTheStack);
}

TEST(nesting_test, a_value_too_deep_for_the_stack_is_copied)
{
    const dross::value v = nested(shape::both, kTooDeepForTheStack, 1);
    const dross::value copy{ v };
    EXPECT_EQ(levels_of(copy), kTooDeepForTheStack);
}

TEST(nesting_test, a_value_too_deep_for_the_stack_is_assigned_over_one_of_the_same_shape)
{
    const dross::value v = nested(shape::both, kTooDeepForTheStack, 1);
    dross::value target = nested(shape::both, kTooDeepForTheStack, 2);
    target = v;
    EXPECT_EQ(levels_of(target), kTooDeepForTheStack);
}

TEST(nesting_test, values_too_deep_for_the_stack_are_compared)
{
    const dross::value v = nested(shape::both, kTooDeepForTheStack, 1);
    EXPECT_TRUE(v == nested(shape::both, kTooDeepForTheStack, 1));
    EXPECT_FALSE(v == nested(shape::both, kTooDeepForTheStack, 2));
}

TEST(nesting_test, copies_are_equal_and_independent_around_the_recursion_limit)
{
    for (const shape of : { shape::arrays, shape::dictionaries, shape::both }) {
        for (const int levels : kAroundTheRecursionLimit) {
            SCOPED_TRACE(testing::Message() << "shape " << static_cast<int>(of) << ", levels " << levels);
            const dross::value original = nested(of, levels, 1);
            const dross::value other = nested(of, levels, 2);

            dross::value copy{ original };
            EXPECT_EQ(levels_of(copy), levels);
            EXPECT_TRUE(copy == original);
            EXPECT_FALSE(copy == other);

            copy = other;
            EXPECT_EQ(levels_of(copy), levels);
            EXPECT_TRUE(copy == other);
            EXPECT_TRUE(original == nested(of, levels, 1));
        }
    }
}

TEST(nesting_test, levels_with_several_branches_are_copied_assigned_and_compared)
{
    for (const int levels : kAroundTheRecursionLimit) {
        SCOPED_TRACE(levels);
        const dross::value original = branching(levels, 1);
        const dross::value other = branching(levels, 2);

        dross::value copy{ original };
        EXPECT_TRUE(copy == original);
        EXPECT_FALSE(copy == other);

        copy = other;
        EXPECT_TRUE(copy == other);
        EXPECT_FALSE(copy == original);
    }
}

TEST(nesting_test, values_of_different_depth_are_assigned_and_differ)
{
    const dross::value shallow = nested(shape::both, 10, 1);
    const dross::value deep = nested(shape::both, 200, 1);
    EXPECT_FALSE(shallow == deep);

    dross::value v{ shallow };
    v = deep;
    EXPECT_TRUE(v == deep);
    v = shallow;
    EXPECT_TRUE(v == shallow);
}
