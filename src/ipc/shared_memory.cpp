#include "dross/ipc/shared_memory.h"

#include "dross/ipc/error.h"
#include "dross/platform/file_descriptor.h"
#include "dross/type/error.h"
#include "ipc/shared_memory_layout.h"
#include "ipc/shared_memory_system.h"
#include "platform/last_error.h"

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <fcntl.h>
#include <memory>
#include <new>
#include <span>
#include <string>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <system_error>
#include <unistd.h>
#include <utility>

namespace dross::ipc {

namespace {

// macOS takes 31 characters, with the slash in front.
constexpr std::size_t kMaxNameLength = 30;

// Memory mapped from a descriptor, let go of on destruction.
class mapping final {
public:
    mapping() noexcept = default;

    [[nodiscard]] static std::expected<mapping, error> make(const int fd, const std::size_t size, const int protection)
    {
        void* const start = ::mmap(nullptr, size, protection, MAP_SHARED, fd, 0);
        if (start == MAP_FAILED) {
            return std::unexpected(last_error("mmap"));
        }
        return mapping{ static_cast<std::byte*>(start), size };
    }

    mapping(mapping&& other) noexcept
        : _start{ std::exchange(other._start, nullptr) }
        , _size{ other._size }
    {
    }

    ~mapping()
    {
        if (_start != nullptr) {
            ::munmap(_start, _size);
        }
    }

    mapping(const mapping& other) = delete;
    mapping& operator=(const mapping& other) = delete;

    mapping& operator=(mapping&& other) noexcept
    {
        std::swap(_start, other._start);
        std::swap(_size, other._size);
        return *this;
    }

    [[nodiscard]] std::span<std::byte> whole() const noexcept
    {
        return { _start, _size };
    }

private:
    mapping(std::byte* const start, const std::size_t size) noexcept
        : _start{ start }
        , _size{ size }
    {
    }

    std::byte* _start{ nullptr };
    std::size_t _size{ 0 };
};

// The name as the system takes it.
[[nodiscard]] std::expected<std::string, error> system_name(const std::string& name)
{
    if (name.empty() || (name == ".") || (name == "..") || name.contains('/') || name.contains('\0')) {
        return std::unexpected(error{ std::errc::invalid_argument, "not a name for shared memory" });
    }
    if (name.size() > kMaxNameLength) {
        return std::unexpected(error{ std::errc::filename_too_long, "a name for shared memory is at most 30 characters" });
    }
    return "/" + name;
}

[[nodiscard]] std::expected<struct stat, error> status_of(const int fd)
{
    struct stat status { };
    if (::fstat(fd, &status) != 0) {
        return std::unexpected(last_error("fstat"));
    }
    return status;
}

[[nodiscard]] std::expected<std::uint64_t, error> new_id()
{
    std::uint64_t id = 0;
    if (::getentropy(&id, sizeof(id)) != 0) {
        return std::unexpected(last_error("getentropy"));
    }
    return id;
}

// Memory of this layout as mapped, with what its trailer says.
struct region {
    mapping memory;
    std::uint64_t id{ 0 };
    std::size_t size{ 0 };

    // The user's bytes.
    [[nodiscard]] std::span<std::byte> bytes() const noexcept
    {
        return memory.whole().first(size);
    }
};

// Whether the system says this is something other than shared memory, such as
// a FIFO put among the names on Linux. macOS says nothing of the kind.
[[nodiscard]] bool is_another_kind(const struct stat& status) noexcept
{
    return ((status.st_mode & S_IFMT) != 0) && ! S_ISREG(status.st_mode);
}

[[nodiscard]] std::expected<region, error> open_to_read(const std::string& path)
{
    // O_NONBLOCK keeps a FIFO of that name from holding this up.
    const file_descriptor source{ ::shm_open(path.c_str(), O_RDONLY | O_NONBLOCK, 0) };
    if (! source.valid()) {
        // The user who makes it can always read it.
        if (errno == EACCES) {
            return std::unexpected(error{ ipc_errc::peer_not_same_user });
        }
        return std::unexpected(last_error("shm_open"));
    }
    const auto status = status_of(source.get());
    if (! status) {
        return std::unexpected(status.error());
    }
    if (status->st_uid != ::geteuid()) {
        return std::unexpected(error{ ipc_errc::peer_not_same_user });
    }
    if (is_another_kind(*status)) {
        return std::unexpected(error{ std::errc::bad_message, "not shared memory" });
    }
    // mmap() refuses a length of 0.
    if (status->st_size == 0) {
        return std::unexpected(read_shared_memory_trailer({}).error());
    }
    auto memory = mapping::make(source.get(), static_cast<std::size_t>(status->st_size), PROT_READ);
    if (! memory) {
        return std::unexpected(std::move(memory).error());
    }
    const auto contents = read_shared_memory_trailer(memory->whole());
    if (! contents) {
        // While it grows, its end is somewhere else by now.
        const auto later = status_of(source.get());
        if (later && (later->st_size != status->st_size)) {
            return std::unexpected(read_shared_memory_trailer({}).error());
        }
        return std::unexpected(contents.error());
    }
    return region{ .memory = std::move(*memory), .id = contents->id, .size = contents->size };
}

// Whether path stands for the memory of this id. false when that cannot be
// found out.
[[nodiscard]] bool stands_for(const std::string& path, const std::uint64_t id) noexcept
{
    try {
        const auto named = open_to_read(path);
        return named && (named->id == id);
    } catch (const std::bad_alloc&) {
        return false;
    }
}

// Gives the new shared memory open at fd its whole size, maps it and finishes
// it for size bytes of the user's.
[[nodiscard]] std::expected<region, error> lay_out(const int fd, const std::size_t whole, const std::size_t size, const std::uint64_t id)
{
    if (auto sized = set_shared_memory_size(fd, static_cast<off_t>(whole)); ! sized) {
        return std::unexpected(std::move(sized).error());
    }
    const auto status = status_of(fd);
    if (! status) {
        return std::unexpected(status.error());
    }
    auto memory = mapping::make(fd, static_cast<std::size_t>(status->st_size), PROT_READ | PROT_WRITE);
    if (! memory) {
        return std::unexpected(std::move(memory).error());
    }
    write_shared_memory_trailer(memory->whole(), id, size);
    return region{ .memory = std::move(*memory), .id = id, .size = size };
}

}  // namespace

// The memory and its name, which goes with it in the process that made it.
class shared_memory::storage final {
public:
    explicit storage(std::string path) noexcept
        : _path{ std::move(path) }
    {
    }

    ~storage()
    {
        if ((_maker == ::getpid()) && stands_for(_path, _region.id)) {
            ::shm_unlink(_path.c_str());
        }
    }

    // Makes the memory. Everything else is allocated by then, so that running
    // out leaves no name.
    [[nodiscard]] std::expected<void, error> make(const std::size_t size)
    {
        const auto whole = shared_memory_whole_size(size);
        if (! whole) {
            return std::unexpected(whole.error());
        }
        const auto id = new_id();
        if (! id) {
            return std::unexpected(id.error());
        }
        const file_descriptor made{ ::shm_open(_path.c_str(), O_RDWR | O_CREAT | O_EXCL, S_IRUSR | S_IWUSR) };
        if (! made.valid()) {
            return std::unexpected(last_error("shm_open"));
        }
        auto memory = lay_out(made.get(), *whole, size, *id);
        if (! memory) {
            if (! shared_memory_lost_its_name(made.get())) {
                ::shm_unlink(_path.c_str());
            }
            return std::unexpected(std::move(memory).error());
        }
        _region = std::move(*memory);
        _maker = ::getpid();
        return {};
    }

    storage(const storage& other) = delete;
    storage(storage&& other) = delete;
    storage& operator=(const storage& other) = delete;
    storage& operator=(storage&& other) = delete;

    [[nodiscard]] std::span<std::byte> bytes() const noexcept
    {
        return _region.bytes();
    }

    [[nodiscard]] std::string name() const
    {
        return _path.substr(1);
    }

private:
    std::string _path;
    region _region;
    pid_t _maker{ 0 };  // 0 until made. A forked child is not the maker
};

std::expected<shared_memory, error> shared_memory::create(const std::string& name, const std::size_t size)
{
    auto path = system_name(name);
    if (! path) {
        return std::unexpected(std::move(path).error());
    }
    auto store = std::make_unique<storage>(std::move(*path));
    if (auto made = store->make(size); ! made) {
        return std::unexpected(std::move(made).error());
    }
    return shared_memory{ std::move(store) };
}

std::expected<void, error> shared_memory::remove(const std::string& name)
{
    const auto path = system_name(name);
    if (! path) {
        return std::unexpected(path.error());
    }
    if (::shm_unlink(path->c_str()) != 0) {
        return std::unexpected(last_error("shm_unlink"));
    }
    return {};
}

shared_memory::shared_memory(std::unique_ptr<storage> store) noexcept
    : _store{ std::move(store) }
{
}

shared_memory::shared_memory(shared_memory&& other) noexcept = default;
shared_memory& shared_memory::operator=(shared_memory&& other) noexcept = default;
shared_memory::~shared_memory() = default;

std::span<std::byte> shared_memory::bytes() noexcept
{
    return _store ? _store->bytes() : std::span<std::byte>{};
}

std::span<const std::byte> shared_memory::bytes() const noexcept
{
    return _store ? _store->bytes() : std::span<std::byte>{};
}

std::string shared_memory::name() const
{
    return _store ? _store->name() : std::string{};
}

// The memory as it was opened.
class shared_memory_reader::storage final {
public:
    explicit storage(region memory) noexcept
        : _region{ std::move(memory) }
    {
    }

    [[nodiscard]] std::span<const std::byte> bytes() const noexcept
    {
        return _region.bytes();
    }

private:
    region _region;
};

std::expected<shared_memory_reader, error> shared_memory_reader::open(const std::string& name)
{
    const auto path = system_name(name);
    if (! path) {
        return std::unexpected(path.error());
    }
    auto source = open_to_read(*path);
    if (! source) {
        return std::unexpected(std::move(source).error());
    }
    return shared_memory_reader{ std::make_unique<storage>(std::move(*source)) };
}

shared_memory_reader::shared_memory_reader(std::unique_ptr<storage> store) noexcept
    : _store{ std::move(store) }
{
}

shared_memory_reader::shared_memory_reader(shared_memory_reader&& other) noexcept = default;
shared_memory_reader& shared_memory_reader::operator=(shared_memory_reader&& other) noexcept = default;
shared_memory_reader::~shared_memory_reader() = default;

std::span<const std::byte> shared_memory_reader::bytes() const noexcept
{
    return _store ? _store->bytes() : std::span<const std::byte>{};
}

}  // namespace dross::ipc
