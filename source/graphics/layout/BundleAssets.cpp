#include "graphics/layout/AssetSource.h"
#include "graphics/layout/LayoutConfig.h"

#if defined(MUI_XML_LAYOUT)
#include <string.h>

bool assetPathEndsWith(const char *s, const char *suffix);

extern "C" {
struct ui_bundle_entry_t {
    const char *path;
    const char *data;
    unsigned int size;
};
// tools/gen_ui_bundle.py output (generated/ui_<view>/ui_bundle.c)
extern const ui_bundle_entry_t ui_bundle[];
extern const unsigned int ui_bundle_count;
}

const char *BundleAssets::read(const char *path, size_t *size)
{
    for (unsigned i = 0; i < ui_bundle_count; i++) {
        if (strcmp(ui_bundle[i].path, path) == 0) {
            if (size)
                *size = ui_bundle[i].size;
            return ui_bundle[i].data;
        }
    }
    return nullptr;
}

void BundleAssets::list(const char *dir, const char *suffix, const std::function<void(const char *path)> &fn)
{
    size_t dirLen = strlen(dir);
    for (unsigned i = 0; i < ui_bundle_count; i++) {
        const char *p = ui_bundle[i].path;
        if (strncmp(p, dir, dirLen) == 0 && p[dirLen] == '/' && !strchr(p + dirLen + 1, '/') && assetPathEndsWith(p, suffix))
            fn(p);
    }
}

#endif
