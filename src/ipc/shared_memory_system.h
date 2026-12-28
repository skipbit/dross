#pragma once

#include "dross/platform/file_descriptor.h"
#include "dross/type/error.h"

#include <expected>
#include <string>
#include <sys/types.h>

namespace dross {

// Hides a declaration from the library's exported symbol table, as
// poller.h does.
#if defined(__GNUC__) || defined(__clang__)
#define DROSS_SHARED_MEMORY_SYSTEM_HIDDEN __attribute__((visibility("hidden")))
#else
#define DROSS_SHARED_MEMORY_SYSTEM_HIDDEN
#endif

// Opens what path stands for to read, without waiting where something else can
// be there. errno tells why when the result is not valid.
[[nodiscard]] DROSS_SHARED_MEMORY_SYSTEM_HIDDEN file_descriptor open_shared_memory(const std::string& path);

// Gives the new, empty shared memory open at fd at least size bytes, all
// zero, and sets them aside where the system would otherwise find out only
// as they are written that it has no room. Another process that looks before
// this returns finds the size 0, a multiple of 1 MiB, or size.
[[nodiscard]] DROSS_SHARED_MEMORY_SYSTEM_HIDDEN std::expected<void, error> set_shared_memory_size(int fd, off_t size);

// Whether the shared memory open at fd is known to have lost its name, which
// may stand for another by now. false where the system does not tell.
[[nodiscard]] DROSS_SHARED_MEMORY_SYSTEM_HIDDEN bool shared_memory_lost_its_name(int fd) noexcept;

#undef DROSS_SHARED_MEMORY_SYSTEM_HIDDEN

}  // namespace dross
