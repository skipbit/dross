#include "dross/type/array.h"
#include "dross/type/boolean.h"
#include "dross/type/data.h"
#include "dross/type/dictionary.h"
#include "dross/type/number.h"
#include "dross/type/string.h"
#include "dross/type/timestamp.h"
#include "dross/type/value.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

// Each operation here is given something that lies inside what it changes,
// or that holds what it changes.

namespace {

// Long enough to be kept on the heap, where a read after it is freed shows.
dross::value a_text()
{
    return dross::string{ "a text long enough to be kept on the heap" };
}

dross::value a_list()
{
    return dross::array{ a_text(), dross::value{ 2 }, a_text() };
}

dross::value a_table()
{
    dross::dictionary d;
    d["text"] = a_text();
    d["number"] = 1;
    return d;
}

dross::value table_holding(const dross::value& v)
{
    dross::dictionary d;
    d["key"] = v;
    return d;
}

std::vector<dross::value> one_of_each_type()
{
    return { dross::value{},
             dross::value{ dross::boolean{ true } },
             dross::value{ 7 },
             a_text(),
             a_list(),
             a_table(),
             dross::value{ dross::timestamp::now() },
             dross::value{ dross::data{ std::vector<std::uint8_t>(64, 0x5a) } } };
}

}  // namespace

TEST(aliasing_test, an_array_is_assigned_an_array_inside_itself)
{
    const dross::value inner = a_list();
    dross::array a{ inner, dross::value{ 9 }, dross::value{ 8 }, dross::value{ 7 } };

    a = *a[0].get_if<dross::array>();

    EXPECT_EQ(dross::value{ a }, inner);
}

TEST(aliasing_test, a_dictionary_is_assigned_a_dictionary_inside_itself)
{
    const dross::value inner = a_table();
    dross::dictionary d;
    d["key"] = inner;

    d = *d["key"].get_if<dross::dictionary>();

    EXPECT_EQ(dross::value{ d }, inner);
}

TEST(aliasing_test, an_array_is_assigned_one_several_levels_inside_itself)
{
    const dross::value inner = a_list();
    dross::array a{ table_holding(table_holding(inner)), dross::value{ 9 }, dross::value{ 8 }, dross::value{ 7 } };

    const auto& outer_table = *a[0].get_if<dross::dictionary>();
    const auto& inner_table = *outer_table["key"].get_if<dross::dictionary>();
    a = *inner_table["key"].get_if<dross::array>();

    EXPECT_EQ(dross::value{ a }, inner);
}

TEST(aliasing_test, a_value_is_assigned_a_value_of_any_type_inside_itself)
{
    for (const auto& inner : one_of_each_type()) {
        dross::value in_table = table_holding(inner);
        in_table = (*in_table.get_if<dross::dictionary>())["key"];
        EXPECT_EQ(in_table, inner);

        dross::value in_list = dross::array{ inner, dross::value{ 9 }, dross::value{ 8 }, dross::value{ 7 } };
        in_list = (*in_list.get_if<dross::array>())[0];
        EXPECT_EQ(in_list, inner);

        dross::value nested = table_holding(dross::array{ inner });
        nested = nested["key"][0];
        EXPECT_EQ(nested, inner);
    }
}

template <typename T>
void expect_assignable_from_inside(const T& inner)
{
    dross::value v = table_holding(dross::value{ inner });
    v = *(*v.get_if<dross::dictionary>())["key"].template get_if<T>();
    EXPECT_EQ(v, dross::value{ inner });
}

TEST(aliasing_test, a_value_is_assigned_what_a_value_inside_itself_holds)
{
    expect_assignable_from_inside(dross::boolean{ true });
    expect_assignable_from_inside(dross::number{ 7 });
    expect_assignable_from_inside(a_text().as<dross::string>().value());
    expect_assignable_from_inside(a_list().as<dross::array>().value());
    expect_assignable_from_inside(a_table().as<dross::dictionary>().value());
    expect_assignable_from_inside(dross::timestamp::now());
    expect_assignable_from_inside(dross::data{ std::vector<std::uint8_t>(64, 0x5a) });
}

TEST(aliasing_test, an_element_is_assigned_the_array_that_holds_it)
{
    dross::array a{ dross::value{ 3 }, a_list() };
    const dross::array before = a;

    a[1] = a;

    EXPECT_EQ(a, (dross::array{ dross::value{ 3 }, before }));
}

TEST(aliasing_test, an_entry_is_assigned_the_dictionary_that_holds_it)
{
    dross::dictionary d;
    d["first"] = 1;
    d["key"] = a_table();
    const dross::dictionary before = d;

    d["key"] = d;

    EXPECT_EQ(d["key"], dross::value{ before });
    EXPECT_EQ(d["first"], dross::value{ 1 });
    EXPECT_EQ(d.size(), 2);
}

TEST(aliasing_test, an_array_is_appended_its_own_elements)
{
    dross::array a{ a_text(), dross::value{ 2 }, a_text() };

    a.append(a.begin(), a.end());
    EXPECT_EQ(a, (dross::array{ a_text(), dross::value{ 2 }, a_text(), a_text(), dross::value{ 2 }, a_text() }));

    a.append(a.cbegin(), a.cend());
    EXPECT_EQ(a.length(), 12);
}

TEST(aliasing_test, an_array_is_told_to_remove_one_of_its_own_elements)
{
    const dross::array original{ dross::value{ 1 }, dross::value{ 2 }, dross::value{ 1 }, dross::value{ 3 }, dross::value{ 2 } };

    dross::array without_first = original;
    without_first.remove(without_first[0]);
    EXPECT_EQ(without_first, (dross::array{ dross::value{ 2 }, dross::value{ 3 }, dross::value{ 2 } }));

    dross::array without_second = original;
    without_second.remove(without_second[1]);
    EXPECT_EQ(without_second, (dross::array{ dross::value{ 1 }, dross::value{ 1 }, dross::value{ 3 } }));
}
