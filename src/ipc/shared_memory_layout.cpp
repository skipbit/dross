#include "ipc/shared_memory_layout.h"

#include "dross/type/error.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <sys/types.h>
#include <system_error>

namespace dross {

namespace {

[[nodiscard]] error unfinished()
{
    return error{ std::errc::resource_unavailable_try_again, "the shared memory is still being made" };
}

[[nodiscard]] error foreign()
{
    return error{ std::errc::bad_message, "not made by shared_memory" };
}

}  // namespace

std::expected<std::size_t, error> shared_memory_whole_size(const std::size_t size)
{
    constexpr std::size_t kAlignment = alignof(shared_memory_trailer);
    // off_t can be the wider of the two on a 32-bit system.
    constexpr std::uint64_t kLargest = std::min<std::uint64_t>(std::numeric_limits<off_t>::max(), std::numeric_limits<std::size_t>::max());
    if (size > (kLargest - sizeof(shared_memory_trailer) - kAlignment)) {
        return std::unexpected(error{ std::errc::file_too_large, "too large for shared memory" });
    }
    return ((size + kAlignment - 1) / kAlignment * kAlignment) + sizeof(shared_memory_trailer);
}

void write_shared_memory_trailer(const std::span<std::byte> whole, const std::uint64_t id, const std::size_t size) noexcept
{
    auto* const end = std::construct_at(reinterpret_cast<shared_memory_trailer*>(whole.last(sizeof(shared_memory_trailer)).data()));
    end->id = id;
    end->size = size;
    end->mark.store(kSharedMemoryFinished, std::memory_order_release);
}

std::expected<shared_memory_contents, error> read_shared_memory_trailer(const std::span<const std::byte> whole)
{
    if (whole.empty()) {
        return std::unexpected(unfinished());
    }
    if ((whole.size() < sizeof(shared_memory_trailer)) || ((whole.size() % alignof(shared_memory_trailer)) != 0)) {
        return std::unexpected(foreign());
    }
    const auto* const end = reinterpret_cast<const shared_memory_trailer*>(whole.last(sizeof(shared_memory_trailer)).data());
    const std::uint64_t mark = end->mark.load(std::memory_order_acquire);
    if (mark == 0) {
        return std::unexpected(unfinished());
    }
    const std::uint64_t size = end->size;
    if ((mark != kSharedMemoryFinished) || (size > (whole.size() - sizeof(shared_memory_trailer)))) {
        return std::unexpected(foreign());
    }
    return shared_memory_contents{ .id = end->id, .size = static_cast<std::size_t>(size) };
}

}  // namespace dross
