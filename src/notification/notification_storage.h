#pragma once

#include "dross/notification/notification.h"
#include "dross/type/error.h"

#include <atomic>
#include <optional>

// The state behind a notification handle: whether the sending has been
// cancelled, and why it did not go to other processes. Each delivery of the
// sending holds it and reads whether it was cancelled just before calling
// the subscriber's function.
namespace dross {

class notification::storage final {
public:
    storage();

    // unsent is why the sending did not go to other processes, if it could
    // not.
    explicit storage(std::optional<error> unsent) noexcept;

    void cancel() noexcept;

    [[nodiscard]] bool cancelled() const noexcept;

    [[nodiscard]] const std::optional<error>& unsent() const noexcept;

private:
    const std::optional<error> _unsent;
    std::atomic<bool> _cancelled{ false };
};

}  // namespace dross
