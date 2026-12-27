#pragma once

#include "system/gfx.h"

namespace World
{
inline float HorizonDistance(const vec3d &relative, float viewDistance, uint32_t flags)
{
    // RenderGame sets ALPHA_FOG when the sky depth mask is active, even
    // with atmospheric fog disabled. Keep 3D distance for sorting and LOD.
    return (flags & GFX::RFLAGS_ALPHA_FOG) ? (float)relative.XZ().length() : viewDistance;
}
}
