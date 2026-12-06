#include "dross/platform/environment.h"

#include <cstdlib>
#include <optional>
#include <string>

namespace dross {

std::optional<std::string> environment::value(const std::string& name)
{
    const char* value = std::getenv(name.c_str());
    return ((value != nullptr) ? std::make_optional<std::string>(value) : std::nullopt);
}

}  // namespace dross
