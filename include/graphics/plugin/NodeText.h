#pragma once

#include "graphics/common/NodeColors.h"
#include "graphics/layout/ColorPalette.h"
#include "graphics/model/NodeListQuery.h"
#include "lv_i18n.h"
#include <stdarg.h>
#include <stdio.h>
#include <string>
#include <tuple>

// how plugins show a node
namespace nodetext
{
inline std::string format(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
inline std::string format(const char *fmt, ...)
{
    char buf[128];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    return buf;
}

inline std::string nodeIdText(uint32_t num)
{
    return format("!%08x", (unsigned)num);
}

inline std::string shortNameOf(const NodeSummary &n)
{
    return n.shortName[0] ? std::string(n.shortName) : format("%04x", (unsigned)(n.num & 0xffff));
}

inline std::string nameOf(const NodeSummary &n)
{
    return n.displayName()[0] ? std::string(n.displayName()) : nodeIdText(n.num);
}

inline std::string ageText(uint32_t lastHeard, uint32_t now)
{
    if (lastHeard < 1000000)
        return _("never heard");
    uint32_t age = now > lastHeard ? now - lastHeard : 0;
    if (age < 60)
        return _("Now");
    if (age < 3600)
        return format(_("%u min ago"), (unsigned)(age / 60));
    if (age < 86400)
        return format(_("%u h ago"), (unsigned)(age / 3600));
    return format(_("%u d ago"), (unsigned)(age / 86400));
}

inline std::string lengthText(float meters, bool metric)
{
    if (metric)
        return meters < 1000 ? format("%d m", (int)meters) : format("%.1f km", meters / 1000);
    return meters < 304.8f ? format("%d ft", (int)(meters * 3.28084f)) : format("%.1f mi", meters / 1609.344f);
}

// empty unless both positions are known
inline std::string distanceText(const NodeSummary *from, const NodeSummary &to, bool metric)
{
    if (!from || from->num == to.num || !from->hasPosition() || !to.hasPosition())
        return "";
    return lengthText(nodeDistance(from->latitude, from->longitude, to.latitude, to.longitude), metric);
}

// node colours as in the chats; the night vision scheme keeps the palette's colours
inline void tintChip(lv_obj_t *chip, uint32_t num)
{
    if (!chip)
        return;
    if (colors::scheme() == colors::Scheme::Red) {
        lv_obj_remove_local_style_prop(chip, LV_STYLE_BG_COLOR, 0);
        lv_obj_remove_local_style_prop(chip, LV_STYLE_TEXT_COLOR, 0);
        return;
    }
    uint32_t bg, fg;
    std::tie(bg, fg) = NodeListRowPresentation::nodeColors(num);
    lv_obj_set_style_bg_color(chip, lv_color_hex(bg), 0);
    lv_obj_set_style_text_color(chip, lv_color_hex(fg), 0);
}
} // namespace nodetext
