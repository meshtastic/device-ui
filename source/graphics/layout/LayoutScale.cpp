#include "graphics/layout/LayoutScale.h"
#include <algorithm>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

namespace
{
constexpr int32_t radiusCircle = 0x7fff; // LV_RADIUS_CIRCLE

bool endsWith(const std::string &s, const char *suffix)
{
    size_t len = strlen(suffix);
    return s.size() >= len && s.compare(s.size() - len, len, suffix) == 0;
}

// attributes of widgets ("style_pad_top") and of <style> definitions ("pad_top") that hold pixels
bool isPixelAttribute(std::string name)
{
    if (name.rfind("style_", 0) == 0)
        name.erase(0, strlen("style_"));
    if (name.rfind("pad_", 0) == 0 || name.rfind("margin_", 0) == 0)
        return true;
    static const char *const names[] = {
        "x",          "y",      "width",       "height",      "size",          "min_width",    "max_width",   "min_height",
        "max_height", "radius", "translate_x", "translate_y", "outline_width", "border_width", "outline_pad", "shadow_width"};
    return std::any_of(std::begin(names), std::end(names), [&name](const char *n) { return name == n; });
}
} // namespace

namespace layoutScale
{
int32_t permille(int32_t width, int32_t height)
{
    return std::min({width * 1000 / designWidth, height * 1000 / designHeight, (int32_t)1000});
}

int32_t apply(int32_t px, int32_t permille)
{
    if (px == 0 || px >= radiusCircle || permille >= 1000)
        return px;
    int32_t scaled = px * permille / 1000;
    return scaled ? scaled : (px > 0 ? 1 : -1);
}

std::string applyToXml(const char *xml, int32_t permille)
{
    std::string out;
    const char *copied = xml;
    bool sizeProp = false; // inside <prop name="..._width|_height">, whose default is a size too
    for (const char *eq = strstr(xml, "=\""); eq; eq = strstr(eq, "=\"")) {
        const char *name = eq;
        while (name > xml && (isalnum((unsigned char)name[-1]) || name[-1] == '_' || name[-1] == '-'))
            name--;
        const char *value = eq + 2;
        const char *end = strchr(value, '"');
        if (!end)
            break;
        std::string attribute(name, eq);
        if (attribute == "name") {
            std::string prop(value, end);
            sizeProp = endsWith(prop, "_width") || endsWith(prop, "_height");
        } else if (isPixelAttribute(attribute) || (sizeProp && attribute == "default")) {
            char *parsed = nullptr;
            long px = strtol(value, &parsed, 10);
            if (parsed == end && parsed != value) {
                out.append(copied, value);
                out += std::to_string(apply((int32_t)px, permille));
                copied = end;
            }
        }
        eq = end + 1;
    }
    out.append(copied);
    return out;
}
} // namespace layoutScale
