#pragma once

#include <stdint.h>

// HardwareModel enum name ("THINKNODE_M5"), nullptr for values newer than the table
const char *hardwareModelName(uint32_t model);
