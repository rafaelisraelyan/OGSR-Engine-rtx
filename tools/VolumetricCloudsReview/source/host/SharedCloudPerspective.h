#pragma once

struct PerspectiveProjection
{
    Float4 right, up, forward;
    UINT mode, reserved[3]{};
};
static_assert(sizeof(PerspectiveProjection) == 64);

PerspectiveProjection FixedPerspective(UINT width, UINT height, UINT mode)
{
    if (width == 0 || height == 0 || UINT64(width)*height > 1600ull*900)
        Fail("Perspective extent outside qualification limits");
    const float vertical = float(std::tan(std::numbers::pi / 6));
    return {{1,0,0,vertical*float(width)/float(height)}, {0,1,0,vertical}, {0,0,1,0}, mode};
}
