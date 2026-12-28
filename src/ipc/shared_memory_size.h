#pragma once

#include "dross/type/error.h"

#include <expected>
#include <sys/types.h>

namespace dross {

// Hides a declaration from the library's exported symbol table, as
// poller.h does.
#if defined(__GNUC__) || defined(__clang__)
#define DROSS_SHARED_MEMORY_SIZE_HIDDEN __attribute__((visibility("hidden")))
#else
#define DROSS_SHARED_MEMORY_SIZE_HIDDEN
#endif

// Gives the new, empty shared memory open at fd at least size bytes, all
// zero, and sets them aside where the system would otherwise find out only
// as they are written that it has no room.
[[nodiscard]] DROSS_SHARED_MEMORY_SIZE_HIDDEN std::expected<void, error> set_shared_memory_size(int fd, off_t size);

#undef DROSS_SHARED_MEMORY_SIZE_HIDDEN

}  // namespace dross
