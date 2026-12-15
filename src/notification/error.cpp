#include "dross/notification/error.h"

#include <string>
#include <system_error>

namespace dross {

namespace {

class notification_category_type final : public std::error_category {
public:
    [[nodiscard]] const char* name() const noexcept override
    {
        return "dross.notification";
    }

    [[nodiscard]] std::string message(int value) const override
    {
        // Converting first would cut value to the 8 bits of notification_errc.
        switch (value) {
        case static_cast<int>(notification_errc::empty_function):
            return "subscriber function is empty";
        case static_cast<int>(notification_errc::type_not_convertible):
            return "type has no dross::value_traits to cross between processes";
        default:
            return "unknown notification error";
        }
    }
};

}  // namespace

const std::error_category& notification_category() noexcept
{
    static const notification_category_type kCategory;
    return kCategory;
}

std::error_code make_error_code(notification_errc e) noexcept
{
    return { static_cast<int>(e), notification_category() };
}

}  // namespace dross
