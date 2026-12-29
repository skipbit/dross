#include "dross/platform/file_descriptor.h"
#include "dross/type/error.h"
#include "ipc/shared_memory_system.h"
#include "platform/last_error.h"

#include <fcntl.h>
#include <string>
#include <sys/mman.h>
#include <unistd.h>

namespace dross {

// Only shared memory has these names. macOS 26 refuses O_NONBLOCK.
file_descriptor open_shared_memory(const std::string& path)
{
    return file_descriptor{ ::shm_open(path.c_str(), O_RDONLY, 0) };
}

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
