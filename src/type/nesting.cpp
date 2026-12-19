#include "type/nesting.h"

#include <memory>

namespace dross::nesting {

progress& current() noexcept
{
    constinit thread_local progress now;
    return now;
}

void destroy(std::unique_ptr<node> unwanted) noexcept
{
    auto& now = current();
    if (now.destroying >= kMaximumRecursion) {
        unwanted->_next = now.unwanted;
        now.unwanted = unwanted.release();
        return;
    }

    const level here(now.destroying);
    unwanted.reset();
    while (here.outermost() && (now.unwanted != nullptr)) {
        unwanted.reset(now.unwanted);
        now.unwanted = unwanted->_next;
        unwanted.reset();
    }
}

}  // namespace dross::nesting
