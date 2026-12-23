#include "thread/io_watch_set.h"

#include "dross/type/error.h"
#include "platform/poller.h"
#include "thread/io_watch.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <system_error>
#include <utility>
#include <vector>

namespace dross {

namespace {

[[nodiscard]] bool wants(const poller::interest wanted, const poller::interest one)
{
    return (static_cast<std::uint8_t>(wanted) & static_cast<std::uint8_t>(one)) != 0;
}

}  // namespace

std::expected<void, error> io_watch_set::install(const handle& which, const int fd, const poller::interest wanted)
{
    // Checked here because the platforms differ on a descriptor added twice.
    if (_slots.contains(fd)) {
        return std::unexpected(error{ std::errc::file_exists, "the descriptor is already watched on this run loop" });
    }
    if (! _poller) {
        auto made = poller::create();
        if (! made) {
            return std::unexpected(std::move(made).error());
        }
        _poller = std::make_shared<poller>(std::move(made).value());
    }
    if (auto added = _poller->add(fd, wanted); ! added) {
        return added;
    }
    _slots.emplace(fd, slot{ .which = which, .wanted = wanted, .id = _next_id++ });
    return {};
}

std::expected<void, error> io_watch_set::change(const io_watch* which, const int fd, const poller::interest wanted)
{
    slot* const found = find(which, fd);
    if (found == nullptr) {
        return std::unexpected(error{ std::errc::invalid_argument, "the descriptor is not watched on this run loop" });
    }
    // One left out goes back with its new interest in release().
    if (! found->left_out) {
        if (auto changed = _poller->change(fd, wanted); ! changed) {
            return changed;
        }
    }
    found->wanted = wanted;
    return {};
}

io_watch_set::handle io_watch_set::remove(const io_watch* which, const int fd)
{
    slot* const found = find(which, fd);
    if (found == nullptr) {
        return nullptr;
    }
    if (! found->left_out) {
        _poller->remove(fd);
    }
    if (found->claimed) {
        --_claimed;
    }
    handle removed = std::move(found->which);
    _slots.erase(fd);
    return removed;
}

std::vector<io_watch_set::handle> io_watch_set::remove_all()
{
    std::vector<handle> removed;
    removed.reserve(_slots.size());
    for (auto& [fd, each] : _slots) {
        removed.push_back(std::move(each.which));
    }
    _slots.clear();
    _claimed = 0;
    _poller.reset();
    return removed;
}

std::expected<std::vector<io_watch_set::ready_watch>, error> io_watch_set::collect()
{
    std::vector<ready_watch> ready;
    if (_slots.empty()) {
        return ready;
    }
    const auto events = _poller->wait(std::chrono::milliseconds{ 0 });
    if (! events) {
        return std::unexpected(events.error());
    }
    ready.reserve(events->size());
    for (const auto& each : *events) {
        const auto found = _slots.find(each.fd);
        if ((found != _slots.end()) && (! found->second.claimed)) {
            ready.push_back({ found->second.id, found->second.last_turn, each });
        }
    }
    std::ranges::sort(ready, std::ranges::greater{}, &ready_watch::last_turn);
    return ready;
}

std::optional<io_watch_set::claimed_watch> io_watch_set::claim(std::vector<ready_watch>& ready)
{
    while (! ready.empty()) {
        ready_watch next = ready.back();
        ready.pop_back();

        const auto found = _slots.find(next.what.fd);
        if ((found == _slots.end()) || (found->second.id != next.id)) {
            continue;
        }
        slot& mine = found->second;
        // A run from inside another watch's turn may have called this one,
        // which may have used up what was ready.
        if (mine.last_turn != next.last_turn) {
            continue;
        }
        next.what.readable = next.what.readable && wants(mine.wanted, poller::interest::read);
        next.what.writable = next.what.writable && wants(mine.wanted, poller::interest::write);
        if (! (next.what.readable || next.what.writable || next.what.hangup)) {
            continue;
        }
        mine.claimed = true;
        ++_claimed;
        mine.last_turn = ++_turns;
        return claimed_watch{ next.id, next.what, mine.which };
    }
    return std::nullopt;
}

io_watch_set::handle io_watch_set::release(const claimed_watch& claimed)
{
    const int fd = claimed.what.fd;
    const auto found = _slots.find(fd);
    if ((found == _slots.end()) || (found->second.id != claimed.id)) {
        return nullptr;
    }
    slot& mine = found->second;
    mine.claimed = false;
    --_claimed;
    if (! mine.left_out) {
        return nullptr;
    }
    mine.left_out = false;
    if (_poller->add(fd, mine.wanted)) {
        return nullptr;
    }
    handle removed = std::move(mine.which);
    _slots.erase(found);
    return removed;
}

std::shared_ptr<poller> io_watch_set::prepare_wait()
{
    // None is claimed unless this is a run from inside a turn.
    if (_claimed == 0) {
        return _poller;
    }
    for (auto& [fd, each] : _slots) {
        if (each.claimed && (! each.left_out)) {
            _poller->remove(fd);
            each.left_out = true;
        }
    }
    return _poller;
}

void io_watch_set::wake() noexcept
{
    if (_poller) {
        _poller->wake();
    }
}

bool io_watch_set::empty() const noexcept
{
    return _slots.empty();
}

io_watch_set::slot* io_watch_set::find(const io_watch* which, const int fd)
{
    const auto found = _slots.find(fd);
    if ((found == _slots.end()) || (found->second.which.get() != which)) {
        return nullptr;
    }
    return &found->second;
}

}  // namespace dross
