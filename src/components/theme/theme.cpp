#include "theme.h"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <sstream>
#include <string>

namespace scheduler::components {
namespace {

// The light colors then the dark ones, each in the order of ThemeColors' fields.
constexpr std::size_t kColorsPerScheme = 7;
using SystemColors = std::array<slint::Color, 2 * kColorsPerScheme>;

// Reads exactly that many 32-bit ARGB values, in hex and separated by spaces.
bool parse_colors(const char* text, SystemColors& colors) {
    std::istringstream in(text);
    for (auto& color : colors) {
        std::uint32_t argb = 0;
        if (!(in >> std::hex >> argb)) {
            return false;
        }
        color = slint::Color::from_argb_encoded(argb);
    }
    std::string rest;
    return !(in >> rest);
}

ThemeColors scheme_at(const SystemColors& colors, std::size_t first) {
    ThemeColors scheme;
    scheme.background = colors[first];
    scheme.card_background = colors[first + 1];
    scheme.card_hover = colors[first + 2];
    scheme.border = colors[first + 3];
    scheme.foreground = colors[first + 4];
    scheme.muted_foreground = colors[first + 5];
    scheme.accent = colors[first + 6];
    return scheme;
}

}

void apply_system_colors(const slint::ComponentHandle<AppWindow>& ui) {
    const char* text = std::getenv("SCHEDULER_SYSTEM_COLORS");
    SystemColors colors;
    if (!text || !parse_colors(text, colors)) {
        return;
    }
    const auto& theme = ui->global<Theme>();
    theme.set_light_colors(scheme_at(colors, 0));
    theme.set_dark_colors(scheme_at(colors, kColorsPerScheme));
    theme.set_has_system_colors(true);
}

}
