#include "dross/thread/io_source.h"

#include "dross/thread/runloop.h"
#include "dross/type/error.h"
#include "dross/type/function_check.h"
#include "misuse.h"
#include "platform/poller.h"
#include "thread/io_watch.h"
#include "thread/runloop_storage.h"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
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

// The state behind an io_source handle. Its handles, callback and validity
// follow the same rules as timer::storage's.
class DROSS_IO_SOURCE_STORAGE_HIDDEN io_source::storage final : public io_watch {
public:
    using function = std::function<void(io_source, readiness)>;

    storage(const int fd, function callback, std::weak_ptr<runloop::storage> loop)
        : _fd{ fd }
        , _callback{ std::move(callback) }
        , _loop{ std::move(loop) }
    {
    }

    // The pointer the first handle to store holds. Every handle shares one
    // owner, apart from the loop's own reference, and the owner stops the
    // source when the last handle goes. Called once, before store is
    // installed on its loop.
    static std::shared_ptr<storage> first_handle(const std::shared_ptr<storage>& store)
    {
        std::shared_ptr<storage> handle{ std::make_shared<handles>(store), store.get() };
        store->_handle = handle;
        return handle;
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
        // Destroyed last, once the loop has let go of the descriptor: its
        // captures may own the descriptor and close it.
        const function released = stop();
        leave_loop();
    }

    [[nodiscard]] bool valid() const
    {
        return _valid.load();
    }

    [[nodiscard]] int fd() const noexcept
    {
        return _fd;
    }

    void ready(const poller::event& what) override
    {
        // Expired when the last handle went after the loop took this call;
        // the handle's own invalidate() is then on its way.
        auto handle = _handle.lock();
        if (! handle) {
            return;
        }

        function running;
        {
            const std::lock_guard<std::mutex> guard{ _callback_mutex };
            running.swap(_callback);
        }
        // Empty when another thread stopped the source after the loop took
        // this call.
        if (! running) {
            return;
        }

        running(io_source{ std::move(handle) }, readiness{ .readable = what.readable, .writable = what.writable, .hangup = what.hangup });

        {
            const std::lock_guard<std::mutex> guard{ _callback_mutex };
            if (_valid.load()) {
                _callback.swap(running);
                return;
            }
        }
        // Stopped during the call. The thread that stopped it may not have
        // reached the loop yet, and running is destroyed on return.
        leave_loop();
    }

    void mark_invalid() override
    {
        const function released = stop();
    }

private:
    // Returns the callback for the caller to destroy, empty while a call is
    // running it. No lock may be held by then: its captures may hold a
    // handle to this source, and the last one going calls invalidate().
    [[nodiscard]] function stop()
    {
        function released;
        const std::lock_guard<std::mutex> guard{ _callback_mutex };
        _valid.store(false);
        released.swap(_callback);
        return released;
    }

    void leave_loop() const
    {
        if (const auto loop = _loop.lock()) {
            loop->remove_io_watch(this, _fd);
        }
    }

    // Owned by every handle to one source, and only by them; stops the
    // source when the last handle goes.
    class handles final {
    public:
        explicit handles(std::shared_ptr<storage> store) noexcept
            : _store{ std::move(store) }
        {
        }

        handles(const handles& other) = delete;
        handles(handles&& other) = delete;
        handles& operator=(const handles& other) = delete;
        handles& operator=(handles&& other) = delete;

        ~handles()
        {
            _store->invalidate();
        }

    private:
        const std::shared_ptr<storage> _store;
    };

    const int _fd;

    // Empty while a call is running it and once the source has stopped, so
    // a callback holding a handle to its own source does not keep it alive.
    std::mutex _callback_mutex;
    function _callback;

    const std::weak_ptr<runloop::storage> _loop;

    // Shares the handles' owner; expired once the last handle has gone.
    // Set by first_handle() before the source is installed, and only read
    // after, by the loop that calls it.
    std::weak_ptr<storage> _handle;

    // Written only under _callback_mutex; read without it.
    std::atomic<bool> _valid{ true };
};

#undef DROSS_IO_SOURCE_STORAGE_HIDDEN

std::expected<io_source, error> io_source::watch(const int fd, const interest wanted, std::function<void(io_source, readiness)> callback)
{
    return watch(fd, wanted, std::move(callback), runloop::current());
}

std::expected<io_source, error>
io_source::watch(const int fd, const interest wanted, std::function<void(io_source, readiness)> callback, const runloop& loop)
{
    function_check::require(callback, "io_source::watch", "the callback is empty");
    const auto wait_for = to_poller(wanted, "io_source::watch");

    const auto store = std::make_shared<storage>(fd, std::move(callback), loop._store);
    auto handle = storage::first_handle(store);
    if (auto installed = loop._store->install_io_watch(store, fd, wait_for); ! installed) {
        return std::unexpected(std::move(installed).error());
    }
    return io_source{ std::move(handle) };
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
