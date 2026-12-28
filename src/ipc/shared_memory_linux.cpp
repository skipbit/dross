#include "dross/platform/file_descriptor.h"
#include "dross/type/error.h"
#include "ipc/shared_memory_system.h"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <system_error>

namespace dross {

// Any user can put a FIFO among the names, and opening one waits for a writer
// without O_NONBLOCK.
file_descriptor open_shared_memory(const std::string& path)
{
    return file_descriptor{ ::shm_open(path.c_str(), O_RDONLY | O_NONBLOCK, 0) };
}

// ftruncate() would leave the pages to be found on the first write, which
// ends the process with SIGBUS when there is no room.
//
// A signal undoes the call it interrupts, so asking for a large size at once
// might never finish in a process with a profiling timer. Each interruption
// halves what the next call asks for, in whole steps of 1 MiB. The first asks
// for everything, which the system refuses at once when it could never fit.
std::expected<void, error> set_shared_memory_size(const int fd, const off_t size)
{
    constexpr off_t kSmallestStep = 1048576;
    off_t step = size;
    off_t done = 0;
    while (done < size) {
        const off_t asked = std::min(step, size - done);
        const int failure = ::posix_fallocate(fd, done, asked);
        if (failure == EINTR) {
            step = std::max(asked / 2 / kSmallestStep * kSmallestStep, kSmallestStep);
            continue;
        }
        if (failure != 0) {
            return std::unexpected(error{ static_cast<std::errc>(failure), "posix_fallocate" });
        }
        done += asked;
    }
    return {};
}

bool shared_memory_lost_its_name(const int fd) noexcept
{
    struct stat status { };
    return (::fstat(fd, &status) == 0) && (status.st_nlink == 0);
}

}  // namespace dross
