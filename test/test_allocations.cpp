// Counts allocations with a replacement of operator new, which reaches
// every test in the program, so this file is a test executable of its own.
#include "allocation_counter.h"
#include "dross/format/toml.h"
#include "dross/notification/delivery.h"
#include "dross/notification/observable.h"
#include "dross/thread/runloop.h"
#include "dross/thread/thread.h"
#include "dross/type/array.h"
#include "dross/type/data.h"
#include "dross/type/dictionary.h"
#include "dross/type/number.h"
#include "dross/type/string.h"
#include "dross/type/timestamp.h"
#include "dross/type/timezone.h"
#include "dross/type/value.h"

#include <gtest/gtest.h>

#include <chrono>
#include <new>
#include <optional>
#include <string>
#include <sys/types.h>
#include <sys/wait.h>
#include <tuple>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

template <typename Function>
long count_allocations(Function function)
{
    const long before = dross_test::allocations();
    function();
    return dross_test::allocations() - before;
}

template <typename Function>
long count_deallocations(Function function)
{
    const long before = dross_test::deallocations();
    function();
    return dross_test::deallocations() - before;
}

template <typename Function>
void expect_no_allocation(const char* what, Function function)
{
    EXPECT_EQ(count_allocations(function), 0) << what;
}

}  // namespace

// A timestamp holds its date, time and timezone directly.
TEST(timestamp_allocation_test, building_and_copying_allocate_nothing)
{
    const auto tz = dross::timezone::offset(9);
    const dross::timestamp original(2024, 1, 21, 15, 30, 0, tz);
    const std::chrono::system_clock::time_point tp = original;

    expect_no_allocation("default", [&] {
        const dross::timestamp built;
    });
    expect_no_allocation("components", [&] {
        const dross::timestamp built(2024, 1, 21, 15, 30, 0, tz);
    });
    expect_no_allocation("from_components", [&] {
        std::ignore = dross::timestamp::from_components(2024, 1, 21, 15, 30, 0, tz);
    });
    expect_no_allocation("time point", [&] {
        const dross::timestamp built(tp);
    });
    expect_no_allocation("from_time_point", [&] {
        std::ignore = dross::timestamp::from_time_point(tp);
    });
    expect_no_allocation("now", [&] {
        std::ignore = dross::timestamp::now();
    });
    expect_no_allocation("add", [&] {
        std::ignore = original.add(std::chrono::seconds(1));
    });
    expect_no_allocation("subtract", [&] {
        std::ignore = original.subtract(std::chrono::seconds(1));
    });
    expect_no_allocation("arithmetic operators", [&] {
        std::ignore = original + std::chrono::seconds(1);
        std::ignore = original - std::chrono::seconds(1);
        std::ignore = original + std::chrono::minutes(1);
        std::ignore = original - std::chrono::minutes(1);
        std::ignore = original + std::chrono::hours(1);
        std::ignore = original - std::chrono::hours(1);
    });
    expect_no_allocation("rejected components", [&] {
        const dross::timestamp built(2024, 13, 1);
    });
    expect_no_allocation("time point limits", [&] {
        const dross::timestamp latest(std::chrono::system_clock::time_point::max());
        const dross::timestamp earliest(std::chrono::system_clock::time_point::min());
    });
    expect_no_allocation("copy and move", [&] {
        dross::timestamp copied(original);
        dross::timestamp moved(std::move(copied));
        copied = moved;
        moved = std::move(copied);
    });
}

TEST(timestamp_allocation_test, copying_the_parts_allocates_nothing)
{
    const dross::timestamp original(2024, 1, 21, 15, 30, 0, dross::timezone::offset(9));

    expect_no_allocation("date", [&] {
        auto date = original.date();
        date = original.date();
    });
    expect_no_allocation("time", [&] {
        auto time = original.time();
        time = original.time();
    });
    expect_no_allocation("timezone", [&] {
        auto tz = original.timezone();
        tz = dross::timezone::utc();
        tz = dross::timezone::offset(9);
    });
}

// Up to 19 significant digits are held in the number itself, and the zeros an
// exponent stands for are not held.
TEST(number_allocation_test, copying_up_to_19_digits_allocates_nothing)
{
    for (const char* text : { "0", "-7", "3.14", "9999999999999999999", "-0.1234567890123456789", "1e4095", "1e-4094", "nan" }) {
        const dross::number original(text);
        expect_no_allocation(text, [&] {
            const dross::number copied(original);
            std::ignore = copied.is_nan();
        });
    }
}

// Numbers of any length move without allocating.
TEST(number_allocation_test, moving_allocates_nothing)
{
    for (const char* text : { "7", "12345678901234567890", "1234567890123456789012345678901234567890.5" }) {
        dross::number original(text);
        dross::number target(text);
        expect_no_allocation(text, [&] {
            dross::number moved(std::move(original));
            target = std::move(moved);
        });
        EXPECT_EQ(std::string(target), text);
    }
}

TEST(number_allocation_test, comparing_allocates_nothing)
{
    const dross::number longer("1234567890123456789012345678901234567890.5");
    const dross::number wide("1e4095");
    expect_no_allocation("compare", [&] {
        EXPECT_LT(longer, wide);
        EXPECT_EQ(wide, wide);
    });
}

// Moving hands the source one new, empty storage, whatever it held.
TEST(dictionary_allocation_test, moving_allocates_at_most_once)
{
    dross::dictionary original;
    for (int i = 0; i < 10; ++i) {
        original[std::to_string(i)] = dross::value(dross::number(i));
    }

    dross::dictionary source(original);
    const long construction = count_allocations([&] {
        const dross::dictionary moved(std::move(source));
    });
    EXPECT_LE(construction, 1);

    dross::dictionary assigned_from(original);
    dross::dictionary target;
    const long assignment = count_allocations([&] {
        target = std::move(assigned_from);
    });
    EXPECT_EQ(assignment, 0);
    EXPECT_EQ(target, original);
}

TEST(array_allocation_test, moving_allocates_at_most_once)
{
    dross::array original;
    for (int i = 0; i < 10; ++i) {
        original.append(dross::value(dross::number(i)));
    }

    dross::array source(original);
    const long construction = count_allocations([&] {
        const dross::array moved(std::move(source));
    });
    EXPECT_LE(construction, 1);

    dross::array assigned_from(original);
    dross::array target;
    const long assignment = count_allocations([&] {
        target = std::move(assigned_from);
    });
    EXPECT_EQ(assignment, 0);
    EXPECT_EQ(target, original);
}

TEST(string_allocation_test, moving_allocates_at_most_once)
{
    const dross::string original{ "a string long enough that it does not fit in the small string buffer" };

    dross::string source(original);
    const long construction = count_allocations([&] {
        const dross::string moved(std::move(source));
    });
    EXPECT_LE(construction, 1);

    dross::string assigned_from(original);
    dross::string target;
    const long assignment = count_allocations([&] {
        target = std::move(assigned_from);
    });
    EXPECT_EQ(assignment, 0);
    EXPECT_EQ(target, original);
}

TEST(value_allocation_test, moving_allocates_at_most_once)
{
    dross::array elements;
    for (int i = 0; i < 10; ++i) {
        elements.append(dross::value(dross::number(i)));
    }
    const dross::value original{ elements };

    dross::value source(original);
    const long construction = count_allocations([&] {
        const dross::value moved(std::move(source));
    });
    EXPECT_LE(construction, 1);

    dross::value assigned_from(original);
    dross::value target;
    const long assignment = count_allocations([&] {
        target = std::move(assigned_from);
    });
    EXPECT_EQ(assignment, 0);
    EXPECT_EQ(target, original);

    dross::dictionary entries;
    for (int i = 0; i < 10; ++i) {
        entries[std::to_string(i)] = dross::value(dross::number(i));
    }
    dross::value holding_a_dictionary{ entries };
    const long from_a_dictionary = count_allocations([&] {
        const dross::value moved(std::move(holding_a_dictionary));
    });
    EXPECT_LE(from_a_dictionary, 1);
}

// One storage for the value and one that the source of the move is left with.
TEST(value_allocation_test, building_from_a_temporary_does_not_copy_its_contents)
{
    dross::array elements;
    dross::dictionary entries;
    for (int i = 0; i < 10; ++i) {
        elements.append(dross::value(dross::number(i)));
        entries[std::to_string(i)] = dross::value(dross::number(i));
    }

    const long from_array = count_allocations([&] {
        const dross::value built(std::move(elements));
    });
    EXPECT_LE(from_array, 2);

    const long from_dictionary = count_allocations([&] {
        const dross::value built(std::move(entries));
    });
    EXPECT_LE(from_dictionary, 2);

    dross::string text{ std::string(1000, 'x') };
    const long from_string = count_allocations([&] {
        const dross::value built(std::move(text));
    });
    EXPECT_LE(from_string, 2);

    dross::data bytes{ std::string(1000, 'x') };
    const long from_data = count_allocations([&] {
        const dross::value built(std::move(bytes));
    });
    EXPECT_LE(from_data, 2);
}

TEST(value_allocation_test, assigning_a_temporary_does_not_copy_its_contents)
{
    dross::array elements;
    dross::dictionary entries;
    for (int i = 0; i < 10; ++i) {
        elements.append(dross::value(dross::number(i)));
        entries[std::to_string(i)] = dross::value(dross::number(i));
    }
    dross::value target;

    const long from_array = count_allocations([&] {
        target = std::move(elements);
    });
    EXPECT_LE(from_array, 1);

    const long from_dictionary = count_allocations([&] {
        target = std::move(entries);
    });
    EXPECT_LE(from_dictionary, 1);
}

// One allocation for the array to hold the element, and one for the empty
// storage the moved-from value keeps.
TEST(array_allocation_test, appending_a_temporary_does_not_copy_its_contents)
{
    dross::array elements;
    for (int i = 0; i < 10; ++i) {
        elements.append(dross::value(dross::number(i)));
    }
    dross::value element{ std::move(elements) };
    dross::array target;

    const long count = count_allocations([&] {
        target.append(std::move(element));
    });
    EXPECT_LE(count, 2);
}

// The target of a move assignment gives up what it held there and then,
// rather than when the source goes away.
TEST(string_allocation_test, move_assignment_releases_the_old_text)
{
    const std::string text(1000, 'x');
    dross::string source{ text };
    dross::string target{ text };
    const long released = count_deallocations([&] {
        target = std::move(source);
    });
    EXPECT_GE(released, 1);
}

TEST(array_allocation_test, move_assignment_releases_the_old_elements)
{
    dross::array source;
    dross::array target;
    for (int i = 0; i < 10; ++i) {
        source.append(dross::value(dross::number(i)));
        target.append(dross::value(dross::number(i)));
    }
    const long released = count_deallocations([&] {
        target = std::move(source);
    });
    EXPECT_GE(released, 10);
}

TEST(dictionary_allocation_test, move_assignment_releases_the_old_entries)
{
    dross::dictionary source;
    dross::dictionary target;
    for (int i = 0; i < 10; ++i) {
        source[std::to_string(i)] = dross::value(dross::number(i));
        target[std::to_string(i)] = dross::value(dross::number(i));
    }
    const long released = count_deallocations([&] {
        target = std::move(source);
    });
    EXPECT_GE(released, 10);
}

TEST(value_allocation_test, move_assignment_releases_what_was_held)
{
    dross::array elements;
    for (int i = 0; i < 10; ++i) {
        elements.append(dross::value(dross::number(i)));
    }
    dross::value source{ elements };
    dross::value target{ elements };
    const long released = count_deallocations([&] {
        target = std::move(source);
    });
    EXPECT_GE(released, 10);
}

namespace {

std::string tables(const std::string& parent, int count)
{
    std::string text;
    for (int i = 0; i < count; ++i) {
        const std::string n = std::to_string(i);
        text.append("[").append(parent).append(".s").append(n);
        text.append("]\nhost = \"h").append(n).append("\"\nport = ").append(n).append("\n");
    }
    return text;
}

}  // namespace

// Doubling the tables under one parent roughly doubles the allocations of
// reading them, where copying the parent or one above it for each header
// would quadruple them.
TEST(toml_allocation_test, reading_tables_under_one_parent_allocates_in_proportion)
{
    for (const std::string parent : { "servers", "org.servers" }) {
        SCOPED_TRACE(parent);
        const dross::data small{ tables(parent, 200) };
        const dross::data large{ tables(parent, 400) };

        const long small_count = count_allocations([&] {
            ASSERT_TRUE(dross::toml::deserialize(small));
        });
        const long large_count = count_allocations([&] {
            ASSERT_TRUE(dross::toml::deserialize(large));
        });

        ASSERT_GT(small_count, 0);
        EXPECT_LE(large_count, 3 * small_count);
    }
}

// A set() that runs out of memory, at whichever of its allocations, leaves
// the observable handing on the changes after it.
TEST(observable_allocation_test, running_out_of_memory_in_set_leaves_later_changes_handed_on)
{
    dross::runloop loop = dross::runloop::main();
    const dross::observable<int> volume{ 0 };
    std::vector<int> seen;
    auto token = volume.when_changed([&seen](const int& now) {
        seen.push_back(now);
    }, dross::delivery::queued());

    int failed = 0;
    for (int nth = 0; nth < 100; ++nth) {
        SCOPED_TRACE(nth);
        bool threw = false;
        dross_test::fail_allocation_after(nth);
        try {
            std::ignore = volume.set(nth + 1);
        } catch (const std::bad_alloc&) {
            threw = true;
        }
        dross_test::fail_allocation_after(-1);
        loop.run_pending();
        if (! threw) {
            break;
        }
        ++failed;

        seen.clear();
        std::ignore = volume.set(-(nth + 1));
        loop.run_pending();
        ASSERT_EQ(seen.size(), 1U);
        EXPECT_EQ(seen.front(), -(nth + 1));
    }
    EXPECT_GT(failed, 0);
}

namespace {

dross::value nested_value(const int levels)
{
    dross::value v{ dross::string{ "text long enough to be allocated on its own" } };
    for (int level = 0; level < levels; ++level) {
        dross::array a;
        a.append(std::move(v));
        dross::dictionary d;
        d["key"] = std::move(a);
        v = std::move(d);
    }
    return v;
}

// Makes each allocation of an operation fail in turn until it runs through,
// and returns how many failed.
template <typename Function>
int fail_each_allocation(Function function)
{
    for (int nth = 0;; ++nth) {
        dross_test::fail_allocation_after(nth);
        try {
            function();
            dross_test::fail_allocation_after(-1);
            return nth;
        } catch (const std::bad_alloc&) {
            dross_test::fail_allocation_after(-1);
        }
    }
}

}  // namespace

TEST(nesting_allocation_test, destroying_a_deeply_nested_value_allocates_nothing)
{
    std::optional<dross::value> v{ nested_value(200) };
    expect_no_allocation("destroying", [&v] {
        v.reset();
    });
}

TEST(nesting_allocation_test, comparing_a_value_of_ordinary_depth_allocates_nothing)
{
    const dross::value v = nested_value(30);
    const dross::value same{ v };
    bool equal = false;
    expect_no_allocation("comparing", [&] {
        equal = (v == same);
    });
    EXPECT_TRUE(equal);
}

TEST(nesting_allocation_test, a_failed_allocation_leaves_deeply_nested_values_usable)
{
    const dross::value original = nested_value(100);
    const dross::value same{ original };

    const long held_before = dross_test::allocations() - dross_test::deallocations();
    // A failed allocation is counted too, though there is nothing to free.
    long failed = 0;
    {
        const int failed_copies = fail_each_allocation([&original] {
            const dross::value copy{ original };
        });
        EXPECT_GT(failed_copies, 0);

        const int failed_comparisons = fail_each_allocation([&original, &same] {
            EXPECT_TRUE(original == same);
        });
        EXPECT_GT(failed_comparisons, 0);

        dross::value target{ original };
        const int failed_assignments = fail_each_allocation([&original, &target] {
            target = original;
        });
        EXPECT_GT(failed_assignments, 0);
        EXPECT_TRUE(target == original);
        failed = failed_copies + failed_comparisons + failed_assignments;
    }
    EXPECT_EQ(dross_test::allocations() - dross_test::deallocations() - failed, held_before);

    const dross::value copy{ original };
    EXPECT_TRUE(copy == same);
}

// Each failure in a child of its own, as what one call has made is there for
// the next. No child finds the record made already as long as this runs in a
// process of its own, which is how ctest runs it.
TEST(thread_allocation_test, running_out_of_memory_in_main_leaves_no_second_record)
{
    constexpr int kRanThrough = 0;
    constexpr int kFailed = 1;
    constexpr int kSecondRecord = 2;
    int nth = 0;
    int ended = kFailed;
    for (; ended == kFailed; ++nth) {
        const pid_t child = ::fork();
        ASSERT_GE(child, 0);
        if (child == 0) {
            bool threw = false;
            dross_test::fail_allocation_after(nth);
            try {
                std::ignore = dross::thread::main();
            } catch (const std::bad_alloc&) {
                threw = true;
            }
            dross_test::fail_allocation_after(-1);
            std::ignore = dross::thread::main();
            if (dross::thread::all().size() != 1) {
                ::_exit(kSecondRecord);
            }
            ::_exit(threw ? kFailed : kRanThrough);
        }
        int status = 0;
        ASSERT_EQ(::waitpid(child, &status, 0), child);
        ASSERT_TRUE(WIFEXITED(status));
        ended = WEXITSTATUS(status);
    }
    EXPECT_EQ(ended, kRanThrough) << "failing allocation " << (nth - 1);
    EXPECT_GT(nth, 1);
}
