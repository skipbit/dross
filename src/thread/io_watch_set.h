#pragma once

#include "dross/type/error.h"
#include "platform/poller.h"
#include "thread/io_watch.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace dross {

// Hides a declaration from the library's exported symbol table, as
// poller.h does.
#if defined(__GNUC__) || defined(__clang__)
#define DROSS_IO_WATCH_SET_HIDDEN __attribute__((visibility("hidden")))
#else
#define DROSS_IO_WATCH_SET_HIDDEN
#endif

// The file descriptors watched on one loop, and the poller the loop sleeps
// on because of them. The poller is made for the first watch and kept until
// remove_all(), so a loop that never watches anything has none.
//
// Every call is made with the loop's lock held. A handle that is taken out
// is returned, for the caller to release outside that lock.
class DROSS_IO_WATCH_SET_HIDDEN io_watch_set final {
public:
    using handle = std::shared_ptr<io_watch>;

    // A descriptor collect() found ready. The id tells its watch from a later
    // one on a descriptor with the same number, and the turn whether the
    // watch has had one since.
    struct ready_watch final {
        std::uint64_t id;
        std::uint64_t last_turn;
        poller::event what;
    };

    // A watch whose turn it is, to be given back with release().
    struct claimed_watch final {
        std::uint64_t id;
        poller::event what;
        handle which;
    };

    // Fails when fd is already watched here or the system refuses it. Keeps a
    // copy of which only when it does not.
    [[nodiscard]] std::expected<void, error> install(const handle& which, int fd, poller::interest wanted);

    // Fails when which is not installed on fd.
    [[nodiscard]] std::expected<void, error> change(const io_watch* which, int fd, poller::interest wanted);

    // Empty when which is not installed on fd.
    handle remove(const io_watch* which, int fd);

    std::vector<handle> remove_all();

    // The descriptors ready now, without waiting. The last is the one whose
    // watch has gone longest without a turn, and claim() takes that one.
    [[nodiscard]] std::expected<std::vector<ready_watch>, error> collect();

    // Takes the next of ready that is still installed, still wants what
    // happened and has had no turn since. Nothing when none remains.
    std::optional<claimed_watch> claim(std::vector<ready_watch>& ready);

    // Ends the turn of a claimed watch. Returns the watch, taken out, when
    // its descriptor can no longer be watched, and is empty otherwise.
    handle release(const claimed_watch& claimed);

    // The poller to sleep on, or nullptr when there is none. Leaves out the
    // descriptors whose watch is having its turn: one still unread would
    // keep a loop run from inside that turn from ever sleeping.
    std::shared_ptr<poller> prepare_wait();

    void wake() noexcept;

    [[nodiscard]] bool empty() const noexcept;

private:
    struct slot final {
        handle which;
        poller::interest wanted;
        std::uint64_t id;
        std::uint64_t last_turn{ 0 };
        bool claimed{ false };
        bool left_out{ false };
    };

    // The slot of which, or nullptr when it is not installed on fd.
    slot* find(const io_watch* which, int fd);

    std::shared_ptr<poller> _poller;
    std::unordered_map<int, slot> _slots;
    std::uint64_t _next_id{ 0 };
    std::uint64_t _turns{ 0 };
    // How many slots are claimed.
    std::size_t _claimed{ 0 };
};

#undef DROSS_IO_WATCH_SET_HIDDEN

}  // namespace dross
