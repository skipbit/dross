#include "dross/type/error.h"
#include "ipc/shared_memory_system.h"
#include "platform/last_error.h"

#include <unistd.h>

namespace dross {

// macOS sets the size of shared memory once and has no posix_fallocate().
// Its shared memory has no limit of its own to run out of.
std::expected<void, error> set_shared_memory_size(const int fd, const off_t size)
{
    if (::ftruncate(fd, size) != 0) {
        return std::unexpected(last_error("ftruncate"));
    }
    return {};
}

// macOS keeps no count of the names of shared memory.
bool shared_memory_lost_its_name(const int /*fd*/) noexcept
{
    return false;
}

}  // namespace dross
