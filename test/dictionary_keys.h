#pragma once

#include "dross/type/dictionary.h"

#include <string>
#include <vector>

namespace dross_test {

// The keys of the entries, in the order they are visited.
inline std::vector<std::string> keys_of(const dross::dictionary& entries)
{
    std::vector<std::string> keys;
    for (const auto& [key, held] : entries) {
        keys.push_back(key);
    }
    return keys;
}

}  // namespace dross_test
