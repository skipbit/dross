#include "dross/thread/io_source.h"

#include "dross/platform/file_descriptor.h"
#include "dross/thread/runloop.h"
#include "dross/type/error.h"
#include "dross/type/function_check.h"
#include "misuse.h"
#include "platform/poller.h"
#include "thread/callback_slot.h"
#include "thread/handle_group.h"
#include "thread/io_watch.h"
#include "thread/runloop_storage.h"

#include <atomic>
#include <functional>
#include <memory>
#include <system_error>
#include <utility>

namespace dross {

// Hides a declaration from the library's exported symbol table, as
// poller.h does.
#if defined(__GNUC__) || defined(__clang__)
#define DROSS_IO_SOURCE_STORAGE_HIDDEN __attribute__((visibility("hidden")))
#else
#define DROSS_IO_SOURCE_STORAGE_HIDDEN
#endif

namespace {

poller::interest to_poller(const io_source::interest wanted, const char* where)
{
    switch (wanted) {
    case io_source::interest::read:
        return poller::interest::read;
    case io_source::interest::write:
        return poller::interest::write;
    case io_source::interest::read_write:
        return poller::interest::read_write;
    }
    stop_for_misuse(where, "the interest is not one io_source::interest names");
}

}  // namespace

// The state behind an io_source handle.
class DROSS_IO_SOURCE_STORAGE_HIDDEN io_source::storage final : public io_watch, public std::enable_shared_from_this<storage> {
public:
    // Watches fd, which stays the caller's to close.
    storage(const int fd, std::function<void(io_source, readiness)> callback, std::weak_ptr<runloop::storage> loop)
        : _fd{ fd }
        , _callback{ std::move(callback) }
        , _loop{ std::move(loop) }
    {
    }

    // Watches fd and takes it over.
    storage(file_descriptor fd, std::function<void(io_source, readiness)> callback, std::weak_ptr<runloop::storage> loop)
        : _fd{ fd.get() }
        , _owned{ std::move(fd) }
        , _callback{ std::move(callback) }
        , _loop{ std::move(loop) }
    {
    }

    // Puts a source on loop. On failure it stops as its handle goes, which
    // closes the descriptor it owns.
    template <typename Descriptor>
    static std::expected<io_source, error>
    start(Descriptor fd, const interest wanted, std::function<void(io_source, readiness)> callback, const std::shared_ptr<runloop::storage>& loop)
    {
        function_check::require(callback, "io_source::watch", "the callback is empty");
        const auto wait_for = to_poller(wanted, "io_source::watch");

        const auto store = std::make_shared<storage>(std::move(fd), std::move(callback), loop);
        if (store->_fd < 0) {
            return std::unexpected(error{ std::errc::bad_file_descriptor, "the descriptor is negative" });
        }
        auto handle = store->_handles.first(store);
        if (auto installed = loop->install_io_watch(store, store->_fd, wait_for); ! installed) {
            return std::unexpected(std::move(installed).error());
        }
        return io_source{ std::move(handle) };
    }

    std::expected<void, error> set_interest(const poller::interest wanted) const
    {
        if (const auto loop = _loop.lock()) {
            return loop->change_io_watch(this, _fd, wanted);
        }
        return std::unexpected(error{ std::errc::invalid_argument, "the descriptor is no longer watched" });
    }

    void invalidate()
    {
        finish(_callback.stop());
    }

    [[nodiscard]] bool valid() const
    {
        return ! _callback.stopped();
    }

    [[nodiscard]] int fd() const noexcept
    {
        return _closed.load() ? -1 : _fd;
    }

    void ready(const poller::event& what) override
    {
        // Expired when the last handle went after the loop took this call;
        // the handle's own invalidate() is then on its way.
        auto handle = _handles.lock();
        if (! handle) {
            return;
        }

        // Empty when another thread stopped the source after the loop took
        // this call.
        auto running = _callback.take();
        if (! running) {
            return;
        }

        running(io_source{ std::move(handle) }, readiness{ .readable = what.readable, .writable = what.writable, .hangup = what.hangup });

        if (_callback.give_back(running)) {
            return;
        }
        // Stopped during the call, so the callback was left for here.
        finish(std::move(running));
    }

    void mark_invalid() override
    {
        finish(_callback.stop());
    }

private:
    // Follows every stop. released is the callback, which only one of the
    // threads stopping this receives; it is empty for the others, and while
    // a call still has it.
    void finish(std::function<void(io_source, readiness)> released)
    {
        // First, because the captures may own the descriptor and close it.
        // Each thread does it: the one that stopped this may not have
        // reached the loop yet when the one with the callback gets here.
        if (const auto loop = _loop.lock()) {
            loop->remove_io_watch(this, _fd);
        }
        if (! released) {
            return;
        }
        // The captures may hold the last handle to this.
        const auto alive = shared_from_this();
        released = nullptr;
        if (_owned.valid()) {
            _closed.store(true);
            _owned = file_descriptor{};
        }
    }

    const int _fd;

    // Empty when the descriptor is the caller's. Touched only by the thread
    // finish() gave the callback to.
    file_descriptor _owned;

    // Set before the number is free for another file.
    std::atomic<bool> _closed{ false };

    callback_slot<io_source, readiness> _callback;
    const std::weak_ptr<runloop::storage> _loop;

    handle_group<storage> _handles;
};

#undef DROSS_IO_SOURCE_STORAGE_HIDDEN

std::expected<io_source, error> io_source::watch(const int fd, const interest wanted, std::function<void(io_source, readiness)> callback)
{
    return watch(fd, wanted, std::move(callback), runloop::current());
}

std::expected<io_source, error>
io_source::watch(const int fd, const interest wanted, std::function<void(io_source, readiness)> callback, const runloop& loop)
{
    return storage::start(fd, wanted, std::move(callback), loop._store);
}

std::expected<io_source, error> io_source::watch(file_descriptor fd, const interest wanted, std::function<void(io_source, readiness)> callback)
{
    return watch(std::move(fd), wanted, std::move(callback), runloop::current());
}

std::expected<io_source, error>
io_source::watch(file_descriptor fd, const interest wanted, std::function<void(io_source, readiness)> callback, const runloop& loop)
{
    return storage::start(std::move(fd), wanted, std::move(callback), loop._store);
}

io_source::io_source(std::shared_ptr<storage> store) noexcept
    : _store{ std::move(store) }
{
}

io_source::io_source(const io_source& other) = default;

io_source::~io_source() = default;

io_source& io_source::operator=(const io_source& other) = default;

std::expected<void, error> io_source::set_interest(const interest wanted)
{
    return _store->set_interest(to_poller(wanted, "io_source::set_interest"));
}

void io_source::invalidate()
{
    _store->invalidate();
}

bool io_source::valid() const
{
    return _store->valid();
}

int io_source::fd() const noexcept
{
    return _store->fd();
}

bool io_source::operator==(const io_source& other) const noexcept
{
    return _store == other._store;
}

}  // namespace dross
