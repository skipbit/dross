#pragma once

#include <string_view>

// What the formats share to check their text.
namespace dross {

// Hides a declaration from the library's exported symbol table, as
// deadline.h does.
#if defined(__GNUC__) || defined(__clang__)
#define DROSS_UTF8_HIDDEN __attribute__((visibility("hidden")))
#else
#define DROSS_UTF8_HIDDEN
#endif

// Well-formed UTF-8 as defined by Unicode Table 3-7: no overlong forms,
// no surrogates, nothing beyond U+10FFFF.
DROSS_UTF8_HIDDEN bool is_valid_utf8(std::string_view text);

#undef DROSS_UTF8_HIDDEN

}  // namespace dross
