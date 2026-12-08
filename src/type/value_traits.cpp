#include "dross/type/value_traits.h"

#include <string>
#include <system_error>

namespace dross {

namespace {

class value_category_type final : public std::error_category {
public:
    [[nodiscard]] const char* name() const noexcept override
    {
        return "dross.value";
    }

    [[nodiscard]] std::string message(int value) const override
    {
        // Converting first would cut value to the 8 bits of value_errc.
        switch (value) {
        case static_cast<int>(value_errc::kind_mismatch):
            return "value holds another kind";
        case static_cast<int>(value_errc::out_of_range):
            return "number is out of range for the type";
        default:
            return "unknown value error";
        }
    }
};

}  // namespace

const std::error_category& value_category() noexcept
{
    static const value_category_type kCategory;
    return kCategory;
}

std::error_code make_error_code(value_errc e) noexcept
{
    return { static_cast<int>(e), value_category() };
}

}  // namespace dross
