#include "graphics/common/HardwareModelNames.h"

namespace
{
struct Entry {
    uint16_t model;
    const char *name;
};

const Entry names[] = {
#include "HardwareModelNames.inc"
};
} // namespace

const char *hardwareModelName(uint32_t model)
{
    for (const Entry &e : names) {
        if (e.model == model)
            return e.name;
    }
    return nullptr;
}
