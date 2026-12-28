#include "dross/ipc/shared_memory.h"

#include "dross/ipc/error.h"
#include "dross/platform/file_descriptor.h"
#include "dross/type/error.h"
#include "ipc/shared_memory_size.h"
#include "platform/last_error.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <fcntl.h>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <system_error>
#include <unistd.h>
#include <utility>

namespace dross::ipc {

namespace {

// macOS takes 31 characters, with the slash in front.
constexpr std::size_t kMaxNameLength = 30;

// What follows the bytes, at the very end of the memory. The size is kept
// here because the system may round the one it was given up to whole pages.
struct trailer {
    std::atomic<std::uint64_t> mark{ 0 };  // kFinished once the rest is written
    std::uint64_t id{ 0 };                 // Tells one from another of the same name
    std::uint64_t size{ 0 };               // How many bytes the user asked for
};

static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

// "drossshm", which also stands for this layout.
constexpr std::uint64_t kFinished = 0x64726f737373686d;

// Memory mapped from a descriptor, let go of on destruction.
class mapping final {
public:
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
    mapping& operator=(mapping&& other) = delete;

    [[nodiscard]] std::byte* start() const noexcept
    {
        return _start;
    }

    [[nodiscard]] std::byte* end_part() const noexcept
    {
        return _start + (_size - sizeof(trailer));
    }

private:
    mapping(std::byte* const start, const std::size_t size) noexcept
        : _start{ start }
        , _size{ size }
    {
    }

    std::byte* _start;
    std::size_t _size;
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

[[nodiscard]] std::uint64_t new_id()
{
    std::random_device source;
    return (std::uint64_t{ source() } << 32U) | source();
}

// Memory of this layout opened to read, with what its trailer says.
struct opened {
    mapping memory;
    std::uint64_t id;
    std::size_t size;
};

[[nodiscard]] std::expected<opened, error> open_to_read(const std::string& path)
{
    const file_descriptor source{ ::shm_open(path.c_str(), O_RDONLY, 0) };
    if (! source.valid()) {
        return std::unexpected(last_error("shm_open"));
    }
    const auto status = status_of(source.get());
    if (! status) {
        return std::unexpected(status.error());
    }
    if (status->st_uid != ::geteuid()) {
        return std::unexpected(error{ ipc_errc::peer_not_same_user });
    }
    const error unfinished{ std::errc::resource_unavailable_try_again, "the shared memory is still being made" };
    const error foreign{ std::errc::bad_message, "not made by shared_memory" };
    if (status->st_size == 0) {
        return std::unexpected(unfinished);
    }
    const auto whole = static_cast<std::size_t>(status->st_size);
    if ((whole < sizeof(trailer)) || ((whole % alignof(trailer)) != 0)) {
        return std::unexpected(foreign);
    }

    auto memory = mapping::make(source.get(), whole, PROT_READ);
    if (! memory) {
        return std::unexpected(std::move(memory).error());
    }
    const auto* const end = reinterpret_cast<const trailer*>(memory->end_part());
    const std::uint64_t mark = end->mark.load(std::memory_order_acquire);
    if (mark == 0) {
        return std::unexpected(unfinished);
    }
    const std::uint64_t size = end->size;
    if ((mark != kFinished) || (size > (whole - sizeof(trailer)))) {
        return std::unexpected(foreign);
    }
    return opened{ .memory = std::move(*memory), .id = end->id, .size = static_cast<std::size_t>(size) };
}

// Sizes, maps and finishes the new shared memory open at fd.
[[nodiscard]] std::expected<mapping, error> lay_out(const int fd, const std::size_t size, const std::uint64_t id)
{
    if (size > (static_cast<std::uint64_t>(std::numeric_limits<off_t>::max()) - sizeof(trailer) - alignof(trailer))) {
        return std::unexpected(error{ std::errc::file_too_large, "too large for shared memory" });
    }
    const std::size_t needed = ((size + alignof(trailer) - 1) / alignof(trailer) * alignof(trailer)) + sizeof(trailer);
    if (auto sized = set_shared_memory_size(fd, static_cast<off_t>(needed)); ! sized) {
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
    auto* const end = std::construct_at(reinterpret_cast<trailer*>(memory->end_part()));
    end->id = id;
    end->size = size;
    end->mark.store(kFinished, std::memory_order_release);
    return memory;
}

}  // namespace

// The memory and its name, which goes with it.
class shared_memory::storage final {
public:
    storage(std::string path, mapping memory, const std::size_t size, const std::uint64_t id) noexcept
        : _path{ std::move(path) }
        , _memory{ std::move(memory) }
        , _size{ size }
        , _id{ id }
    {
    }

    ~storage()
    {
        if (const auto named = open_to_read(_path); named && (named->id == _id)) {
            ::shm_unlink(_path.c_str());
        }
    }

    storage(const storage& other) = delete;
    storage(storage&& other) = delete;
    storage& operator=(const storage& other) = delete;
    storage& operator=(storage&& other) = delete;

    [[nodiscard]] std::span<std::byte> bytes() const noexcept
    {
        return { _memory.start(), _size };
    }

    [[nodiscard]] std::string name() const
    {
        return _path.substr(1);
    }

private:
    std::string _path;
    mapping _memory;
    std::size_t _size;
    std::uint64_t _id;
};

std::expected<shared_memory, error> shared_memory::create(const std::string& name, const std::size_t size)
{
    auto path = system_name(name);
    if (! path) {
        return std::unexpected(std::move(path).error());
    }
    const std::uint64_t id = new_id();
    const file_descriptor made{ ::shm_open(path->c_str(), O_RDWR | O_CREAT | O_EXCL, S_IRUSR | S_IWUSR) };
    if (! made.valid()) {
        return std::unexpected(last_error("shm_open"));
    }
    auto memory = lay_out(made.get(), size, id);
    if (! memory) {
        ::shm_unlink(path->c_str());
        return std::unexpected(std::move(memory).error());
    }
    return shared_memory{ std::make_unique<storage>(std::move(*path), std::move(*memory), size, id) };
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
    explicit storage(opened source) noexcept
        : _source{ std::move(source) }
    {
    }

    [[nodiscard]] std::span<const std::byte> bytes() const noexcept
    {
        return { _source.memory.start(), _source.size };
    }

private:
    opened _source;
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
