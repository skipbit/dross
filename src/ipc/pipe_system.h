#pragma once

#include "dross/platform/file_descriptor.h"
#include "dross/type/error.h"

#include <cstddef>
#include <expected>
#include <span>
#include <sys/types.h>

namespace dross {

// Hides a declaration from the library's exported symbol table, as
// poller.h does.
#if defined(__GNUC__) || defined(__clang__)
#define DROSS_PIPE_SYSTEM_HIDDEN __attribute__((visibility("hidden")))
#else
#define DROSS_PIPE_SYSTEM_HIDDEN
#endif

struct pipe_ends final {
    file_descriptor reader;
    file_descriptor writer;
};

// Makes a pipe whose ends are blocking and closed on exec.
[[nodiscard]] DROSS_PIPE_SYSTEM_HIDDEN std::expected<pipe_ends, error> open_pipe();

// Calls ::write() once, without raising SIGPIPE. The result and errno are
// those of the call.
[[nodiscard]] DROSS_PIPE_SYSTEM_HIDDEN ssize_t write_without_signal(int fd, std::span<const std::byte> bytes) noexcept;

#undef DROSS_PIPE_SYSTEM_HIDDEN

}  // namespace dross
