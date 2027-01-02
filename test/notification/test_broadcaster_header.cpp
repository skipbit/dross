// broadcaster.h alone brings the conversions of containers here, so these checks
// fail to compile when it leaves one out, which would keep a topic's value in
// one process.
#include "dross/notification/broadcaster.h"
#include "dross/type/value.h"

#include <map>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

static_assert(std::is_move_constructible_v<dross::broadcaster>);
static_assert(dross::value_convertible_type<std::vector<int>>);
static_assert(dross::value_convertible_type<std::map<std::string, int>>);
static_assert(dross::value_convertible_type<std::unordered_map<std::string, int>>);
