#include "dross/type/error.h"
#include "ipc/shared_memory_size.h"
#include "platform/last_error.h"

#include <sys/types.h>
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

}  // namespace dross
