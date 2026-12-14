#include "ipc/frame.h"

#include "dross/ipc/error.h"
#include "dross/type/error.h"
#include "ipc/limits.h"

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <span>
#include <vector>

namespace dross {

namespace {

[[nodiscard]] std::size_t length_at(const std::byte* head)
{
    std::uint32_t length = 0;
    for (std::size_t i = 0; i < kFrameHeaderSize; ++i) {
        length = (length << 8U) | std::to_integer<std::uint32_t>(head[i]);
    }
    return length;
}

}  // namespace

std::expected<std::vector<std::byte>, error> frame_message(const std::span<const std::byte> message)
{
    if (message.size() > kMaxMessageSize) {
        return std::unexpected(error{ ipc_errc::message_too_large });
    }
    const auto length = static_cast<std::uint32_t>(message.size());
    std::vector<std::byte> framed;
    framed.reserve(kFrameHeaderSize + message.size());
    for (std::size_t i = kFrameHeaderSize; i > 0; --i) {
        framed.push_back(static_cast<std::byte>(length >> ((i - 1) * 8U)));
    }
    framed.insert(framed.end(), message.begin(), message.end());
    return framed;
}

std::expected<std::vector<std::vector<std::byte>>, error> frame_reader::take(const std::span<const std::byte> bytes)
{
    if (_failed) {
        return std::unexpected(error{ ipc_errc::message_too_large });
    }
    _pending.insert(_pending.end(), bytes.begin(), bytes.end());
    std::vector<std::vector<std::byte>> messages;
    std::size_t used = 0;
    while ((_pending.size() - used) >= kFrameHeaderSize) {
        const std::size_t length = length_at(_pending.data() + used);
        if (length > kMaxMessageSize) {
            _failed = true;
            _pending.clear();
            return std::unexpected(error{ ipc_errc::message_too_large });
        }
        if ((_pending.size() - used - kFrameHeaderSize) < length) {
            break;
        }
        const auto start = std::next(_pending.begin(), static_cast<std::ptrdiff_t>(used + kFrameHeaderSize));
        messages.emplace_back(start, std::next(start, static_cast<std::ptrdiff_t>(length)));
        used += kFrameHeaderSize + length;
    }
    _pending.erase(_pending.begin(), std::next(_pending.begin(), static_cast<std::ptrdiff_t>(used)));
    return messages;
}

bool frame_reader::holds_partial() const noexcept
{
    return ! _pending.empty();
}

}  // namespace dross
