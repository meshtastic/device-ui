#pragma once

#include <cstdint>

// Factory-relative screen rotation mapping (pure function, unit-testable).
//
// LovyanGFX encodes a board's factory mounting orientation in the panel config: logical
// rotation 0 displays upright in the intended orientation, and an odd offset_rotation
// swaps width/height at r=0. This maps a semantic orientation request to the logical
// rotation yielding the requested aspect: 0 = factory orientation, 1 = +90 degrees.
// Mirror rotations (4..7) are never produced — touch offsets cannot always undo them.
//
// Returns UINT8_MAX when the panel cannot represent both aspects (zero or square dims).
inline constexpr uint8_t screenRotationFor(bool wantLandscape, uint16_t panelWidth, uint16_t panelHeight,
                                           uint8_t offsetRotation)
{
    if (panelWidth == 0 || panelHeight == 0 || panelWidth == panelHeight)
        return UINT8_MAX;
    const bool swapAt0 = (offsetRotation & 1) != 0;
    const bool defaultLandscape = swapAt0 ? (panelHeight > panelWidth) : (panelWidth > panelHeight);
    return (wantLandscape != defaultLandscape) ? 1 : 0;
}