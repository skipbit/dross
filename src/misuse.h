#pragma once

#include <cstdio>
#include <exception>
#include <tuple>

namespace dross {

// Hides a declaration from the library's exported symbol table, as
// poller.h does.
#if defined(__GNUC__) || defined(__clang__)
#define DROSS_MISUSE_HIDDEN __attribute__((visibility("hidden")))
#else
#define DROSS_MISUSE_HIDDEN
#endif

// Stops the program for a misuse: writes one line to standard error, naming
// where it was found and the rule that was broken, with detail after them
// when there is one, and calls std::terminate().
[[noreturn]] DROSS_MISUSE_HIDDEN inline void stop_for_misuse(const char* where, const char* rule, const char* detail = nullptr) noexcept
{
    if (detail == nullptr) {
        std::ignore = std::fprintf(stderr, "dross: %s: %s\n", where, rule);
    } else {
        std::ignore = std::fprintf(stderr, "dross: %s: %s: %s\n", where, rule, detail);
    }
    std::terminate();
}

#undef DROSS_MISUSE_HIDDEN

}  // namespace dross
