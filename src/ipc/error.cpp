#include "dross/ipc/error.h"

#include <string>
#include <system_error>

namespace dross {

namespace {

class ipc_category_type final : public std::error_category {
public:
    [[nodiscard]] const char* name() const noexcept override
    {
        return "dross.ipc";
    }

    [[nodiscard]] std::string message(int value) const override
    {
        // Converting first would cut value to the 8 bits of ipc_errc.
        switch (value) {
        case static_cast<int>(ipc_errc::message_too_large):
            return "message is larger than the connection carries";
        case static_cast<int>(ipc_errc::queue_overflow):
            return "more is waiting to be sent than the connection holds";
        case static_cast<int>(ipc_errc::peer_not_same_user):
            return "peer runs as another user";
        case static_cast<int>(ipc_errc::message_cut_short):
            return "connection ended in the middle of a message";
        default:
            return "unknown ipc error";
        }
    }
};

}  // namespace

const std::error_category& ipc_category() noexcept
{
    static const ipc_category_type kCategory;
    return kCategory;
}

std::error_code make_error_code(ipc_errc e) noexcept
{
    return { static_cast<int>(e), ipc_category() };
}

}  // namespace dross
