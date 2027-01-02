#include "format/utf8.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace dross {

namespace {

// The length of a UTF-8 sequence, and the range its second byte is in; each
// byte after the second is in 0x80 to 0xBF.
struct utf8_sequence {
    std::size_t length;
    unsigned char low = 0x80;
    unsigned char high = 0xBF;
};

// The sequence a lead byte starts, as Unicode Table 3-7 defines it, or none.
std::optional<utf8_sequence> sequence_led_by(const unsigned char lead)
{
    if (lead <= 0x7F) {
        return utf8_sequence{ .length = 1 };
    }
    if ((lead >= 0xC2) && (lead <= 0xDF)) {
        return utf8_sequence{ .length = 2 };
    }
    if (lead == 0xE0) {
        return utf8_sequence{ .length = 3, .low = 0xA0 };
    }
    if (lead == 0xED) {
        return utf8_sequence{ .length = 3, .high = 0x9F };
    }
    if ((lead >= 0xE1) && (lead <= 0xEF)) {
        return utf8_sequence{ .length = 3 };
    }
    if (lead == 0xF0) {
        return utf8_sequence{ .length = 4, .low = 0x90 };
    }
    if (lead == 0xF4) {
        return utf8_sequence{ .length = 4, .high = 0x8F };
    }
    if ((lead >= 0xF1) && (lead <= 0xF3)) {
        return utf8_sequence{ .length = 4 };
    }
    return std::nullopt;
}

}  // namespace

bool is_valid_utf8(const std::string_view text)
{
    std::size_t i = 0;
    while (i < text.size()) {
        const auto sequence = sequence_led_by(static_cast<unsigned char>(text[i]));
        if (! sequence || ((text.size() - i) < sequence->length)) {
            return false;
        }
        unsigned char low = sequence->low;
        unsigned char high = sequence->high;
        for (std::size_t k = 1; k < sequence->length; ++k) {
            const auto byte = static_cast<unsigned char>(text[i + k]);
            if ((byte < low) || (byte > high)) {
                return false;
            }
            low = 0x80;
            high = 0xBF;
        }
        i += sequence->length;
    }
    return true;
}

void append_utf8(std::string& text, const char32_t code_point)
{
    if (code_point <= 0x7F) {
        text += static_cast<char>(code_point);
    } else if (code_point <= 0x7FF) {
        text += static_cast<char>(0xC0U | (code_point >> 6U));
        text += static_cast<char>(0x80U | (code_point & 0x3FU));
    } else if (code_point <= 0xFFFF) {
        text += static_cast<char>(0xE0U | (code_point >> 12U));
        text += static_cast<char>(0x80U | ((code_point >> 6U) & 0x3FU));
        text += static_cast<char>(0x80U | (code_point & 0x3FU));
    } else {
        text += static_cast<char>(0xF0U | (code_point >> 18U));
        text += static_cast<char>(0x80U | ((code_point >> 12U) & 0x3FU));
        text += static_cast<char>(0x80U | ((code_point >> 6U) & 0x3FU));
        text += static_cast<char>(0x80U | (code_point & 0x3FU));
    }
}

}  // namespace dross
