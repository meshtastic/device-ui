#pragma once

#include "lvgl.h"
#include <stdint.h>

/**
 * Colour roles of the UI. One list drives the palette struct, the code accessors (colors::ground()) and
 * the XML consts (#ground). Roles follow the design tokens of the Meshtastic web client
 * (client.meshtastic.org, --mt-* CSS variables).
 */
#define MUI_COLOR_ROLES(X)                                                                                                       \
    X(ground)         /* app background */                                                                                       \
    X(surface)        /* bars, panels */                                                                                         \
    X(raised)         /* cards, tiles, list rows */                                                                              \
    X(selected)       /* pressed / selected item */                                                                              \
    X(inset)          /* input fields, wells */                                                                                  \
    X(border)         /* subtle separators */                                                                                    \
    X(border_strong)  /* control outlines */                                                                                     \
    X(text)           /* primary text */                                                                                         \
    X(text_secondary) /* secondary text */                                                                                       \
    X(text_muted)     /* hints, inactive */                                                                                      \
    X(clock_digits)   /* digital clock: strongest contrast of the palette */                                                     \
    X(accent)         /* brand green, active icons */                                                                            \
    X(accent_hover)   /* lighter/darker accent for highlights */                                                                 \
    X(on_accent)      /* text on accent */                                                                                       \
    X(accent_tint)    /* subtle accent background */                                                                             \
    X(focus)          /* keyboard/encoder focus ring */                                                                          \
    X(signal_good)                                                                                                               \
    X(signal_fair)                                                                                                               \
    X(signal_bad)                                                                                                                \
    X(signal_none)                                                                                                               \
    X(bubble_sent)    /* own message */                                                                                          \
    X(bubble_pending) /* own message, not acknowledged yet */                                                                    \
    X(bubble_failed)  /* own message, delivery failed */                                                                         \
    X(on_bubble)      /* text on message bubbles */                                                                              \
    X(warning)                                                                                                                   \
    X(danger)                                                                                                                    \
    X(online)                                                                                                                    \
    X(offline)

struct ColorPalette {
#define MUI_COLOR_FIELD(name) uint32_t name;
    MUI_COLOR_ROLES(MUI_COLOR_FIELD)
#undef MUI_COLOR_FIELD
};

namespace colors
{
// values equal meshtastic_Theme, which persists the choice in the UI config
enum class Scheme : uint8_t { Dark = 0, Light = 1, Red = 2 };

const ColorPalette &palette(void);
const ColorPalette &palette(Scheme scheme);
Scheme scheme(void);
// switch the active palette; the caller re-applies it to the UI (LayoutProvider::applyPalette)
void select(Scheme scheme);
bool isDark(void);

// visit every role with its XML/const name, e.g. for registering consts
void forEachRole(void (*fn)(const char *name, uint32_t rgb, void *user), void *user);

// current colour of a role: lv_obj_set_style_bg_color(obj, colors::raised(), 0)
#define MUI_COLOR_ACCESSOR(name)                                                                                                 \
    inline lv_color_t name(void)                                                                                                 \
    {                                                                                                                            \
        return lv_color_hex(palette().name);                                                                                     \
    }
MUI_COLOR_ROLES(MUI_COLOR_ACCESSOR)
#undef MUI_COLOR_ACCESSOR
} // namespace colors
