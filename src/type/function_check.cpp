#include "dross/type/function_check.h"

#include "misuse.h"

namespace dross {

void function_check::stop(const char* where, const char* rule) noexcept
{
    stop_for_misuse(where, rule);
}

}  // namespace dross
