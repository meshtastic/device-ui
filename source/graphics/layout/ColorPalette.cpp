#include "graphics/layout/ColorPalette.h"

// Dark and Light are the --mt-* design tokens of client.meshtastic.org; Red is a night-vision variant
// that keeps every role in the red channel.
static const ColorPalette palettes[] = {
    // Dark
    {
        .ground = 0x0b1220,
        .surface = 0x0a1120,
        .raised = 0x1e293b,
        .selected = 0x1a2740,
        .inset = 0x172036,
        .border = 0x1a2438,
        .border_strong = 0x243049,
        .text = 0xe2e8f0,
        .text_secondary = 0xcbd5e1,
        .text_muted = 0x94a3b8,
        .clock_digits = 0xffffff,
        .accent = 0x67ea94,
        .accent_hover = 0xa7f3c4,
        .on_accent = 0x052e16,
        .accent_tint = 0x13301f,
        .focus = 0x67ea94,
        .signal_good = 0x3fb86d,
        .signal_fair = 0xe8a33e,
        .signal_bad = 0xe07000,
        .signal_none = 0xe05252,
        .bubble_sent = 0x1b4332,
        .bubble_pending = 0x18352a,
        .bubble_failed = 0x3a1d22,
        .on_bubble = 0xecfdf5,
        .warning = 0xfde68a,
        .danger = 0xf87171,
        .online = 0x67ea94,
        .offline = 0x64748b,
    },
    // Light
    {
        .ground = 0xf1f5f9,
        .surface = 0xffffff,
        .raised = 0xe2e8f0,
        .selected = 0xe3ebf7,
        .inset = 0xeef2f7,
        .border = 0xe2e8f0,
        .border_strong = 0xcbd5e1,
        .text = 0x0f172a,
        .text_secondary = 0x334155,
        .text_muted = 0x475569,
        .clock_digits = 0x000000,
        .accent = 0x11743a,
        .accent_hover = 0x0b5a2c,
        .on_accent = 0xffffff,
        .accent_tint = 0xdcf5e5,
        .focus = 0x11743a,
        .signal_good = 0x3fb86d,
        .signal_fair = 0xe8a33e,
        .signal_bad = 0xff8800,
        .signal_none = 0xe05252,
        .bubble_sent = 0xcdeed9,
        .bubble_pending = 0xe3f4e9,
        .bubble_failed = 0xfde2e4,
        .on_bubble = 0x052e16,
        .warning = 0x854d0e,
        .danger = 0xc81e1e,
        .online = 0x15803d,
        .offline = 0x64748b,
    },
    // Red (night vision)
    {
        .ground = 0x000000,
        .surface = 0x0a0000,
        .raised = 0x1c0303,
        .selected = 0x2e0606,
        .inset = 0x140202,
        .border = 0x220404,
        .border_strong = 0x3a0808,
        .text = 0xe04040,
        .text_secondary = 0xb83030,
        .text_muted = 0x7a1f1f,
        .clock_digits = 0xff3030,
        .accent = 0xff3030,
        .accent_hover = 0xff6060,
        .on_accent = 0x000000,
        .accent_tint = 0x2a0505,
        .focus = 0xff3030,
        .signal_good = 0xd03030,
        .signal_fair = 0x902020,
        .signal_bad = 0x601010,
        .signal_none = 0x400a0a,
        .bubble_sent = 0x2a0505,
        .bubble_pending = 0x1c0303,
        .bubble_failed = 0x400808,
        .on_bubble = 0xe04040,
        .warning = 0xff6060,
        .danger = 0xff3030,
        .online = 0xe04040,
        .offline = 0x5a1414,
    },
};

static colors::Scheme current = colors::Scheme::Dark;

namespace colors
{
const ColorPalette &palette(Scheme s)
{
    uint8_t i = static_cast<uint8_t>(s);
    return palettes[i < sizeof(palettes) / sizeof(palettes[0]) ? i : 0];
}

const ColorPalette &palette(void)
{
    return palette(current);
}

Scheme scheme(void)
{
    return current;
}

void select(Scheme s)
{
    current = static_cast<uint8_t>(s) < sizeof(palettes) / sizeof(palettes[0]) ? s : Scheme::Dark;
}

bool isDark(void)
{
    return current != Scheme::Light;
}

void forEachRole(void (*fn)(const char *name, uint32_t rgb, void *user), void *user)
{
    const ColorPalette &p = palette();
#define MUI_COLOR_VISIT(name) fn(#name, p.name, user);
    MUI_COLOR_ROLES(MUI_COLOR_VISIT)
#undef MUI_COLOR_VISIT
}
} // namespace colors
