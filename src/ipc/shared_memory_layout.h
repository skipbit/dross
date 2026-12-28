#pragma once

#include "dross/type/error.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace dross {

// Hides a declaration from the library's exported symbol table, as
// poller.h does.
#if defined(__GNUC__) || defined(__clang__)
#define DROSS_SHARED_MEMORY_LAYOUT_HIDDEN __attribute__((visibility("hidden")))
#else
#define DROSS_SHARED_MEMORY_LAYOUT_HIDDEN
#endif

// What follows the user's bytes, at the very end of the memory. The size is
// kept here because the system may round the one it was given up to whole
// pages.
struct shared_memory_trailer {
    std::atomic<std::uint64_t> mark{ 0 };  // kSharedMemoryFinished once the rest is written
    std::uint64_t id{ 0 };                 // Tells one from another of the same name
    std::uint64_t size{ 0 };               // How many bytes the user asked for
};

static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

// "drossshm", which also stands for this layout.
inline constexpr std::uint64_t kSharedMemoryFinished = 0x64726f737373686d;

// What the trailer says of the memory it ends.
struct shared_memory_contents {
    std::uint64_t id;
    std::size_t size;
};

// The size of the whole memory that holds size bytes of the user's and the
// trailer. A size the system cannot count fails with file_too_large.
[[nodiscard]] DROSS_SHARED_MEMORY_LAYOUT_HIDDEN std::expected<std::size_t, error> shared_memory_whole_size(std::size_t size);

// Writes the trailer at the end of whole, marking it finished last. whole
// starts on a page and is at least shared_memory_whole_size(size) long.
DROSS_SHARED_MEMORY_LAYOUT_HIDDEN void write_shared_memory_trailer(std::span<std::byte> whole, std::uint64_t id, std::size_t size) noexcept;

// Reads the trailer at the end of whole, which starts on a page. Memory still
// being made fails with resource_unavailable_try_again, and memory of another
// kind with bad_message.
[[nodiscard]] DROSS_SHARED_MEMORY_LAYOUT_HIDDEN std::expected<shared_memory_contents, error> read_shared_memory_trailer(
    std::span<const std::byte> whole);

#undef DROSS_SHARED_MEMORY_LAYOUT_HIDDEN

}  // namespace dross
