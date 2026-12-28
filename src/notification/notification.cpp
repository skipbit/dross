#include "dross/notification/notification.h"

#include "dross/type/error.h"
#include "notification/notification_storage.h"

#include <memory>
#include <optional>
#include <utility>

namespace dross {

notification::storage::storage() = default;

notification::storage::storage(std::optional<error> unsent) noexcept
    : _unsent{ std::move(unsent) }
{
}

void notification::storage::cancel() noexcept
{
    _cancelled.store(true);
}

bool notification::storage::cancelled() const noexcept
{
    return _cancelled.load();
}

const std::optional<error>& notification::storage::unsent() const noexcept
{
    return _unsent;
}

notification::notification(std::shared_ptr<storage> store) noexcept
    : _store{ std::move(store) }
{
}

notification::notification(const notification& other) = default;

notification::~notification() = default;

notification& notification::operator=(const notification& other) = default;

void notification::cancel() noexcept
{
    if (_store) {
        _store->cancel();
    }
}

std::optional<error> notification::unsent() const
{
    return _store ? _store->unsent() : std::nullopt;
}

}  // namespace dross
