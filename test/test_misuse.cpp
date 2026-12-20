#include "dross/notification/observable.h"
#include "dross/thread/runloop.h"

#include <gtest/gtest.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace {

constexpr int kHandled = 3;

void read_after_a_move()
{
    dross::observable<int> first{ 1 };
    const dross::observable<int> second{ std::move(first) };
    std::ignore = first.get();
}

void let_an_exception_out_of_a_task()
{
    dross::runloop loop = dross::runloop::current();
    std::ignore = loop.perform([]() {
        throw std::runtime_error{ "from a task" };
    });
    loop.run_pending();
}

}  // namespace

TEST(misuse_death_test, aborts_when_no_terminate_handler_is_set)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(read_after_a_move(), testing::KilledBySignal(SIGABRT), "dross: observable::get: called on an observable that has been moved from");
}

TEST(misuse_death_test, runs_the_terminate_handler_after_the_line)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(
        {
            std::set_terminate([]() {
                std::ignore = std::fputs("handled\n", stderr);
                std::_Exit(kHandled);
            });
            read_after_a_move();
        },
        testing::ExitedWithCode(kHandled),
        "moved from\nhandled");
}

TEST(misuse_death_test, gives_the_terminate_handler_the_exception_let_out)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(
        {
            std::set_terminate([]() {
                try {
                    std::rethrow_exception(std::current_exception());
                } catch (const std::runtime_error& thrown) {
                    std::ignore = std::fprintf(stderr, "handled %s\n", thrown.what());
                }
                std::_Exit(kHandled);
            });
            let_an_exception_out_of_a_task();
        },
        testing::ExitedWithCode(kHandled),
        "let an exception out: from a task\nhandled from a task");
}
