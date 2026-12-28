// Automatic overeof: when a script authors none, the ground height comes from the
// collisions of the hull and of every living Unit Gun / module, as one body.
#include "ypabact.h"
#include "../world/collision_shape.h"

#include <algorithm>
#include <cmath>

namespace
{
// Downward reach of a unit's own collisions in its rest pose (y points down).
bool RestDownExtent(NC_STACK_ypabact &unit, float *out)
{
    const auto &shape = unit._collisionShapeWait ? unit._collisionShapeWait : unit._collisionShapeNormal;
    if ( shape && shape->impl )
    {
        *out = (float)Collision::DownExtent(*shape, mat3x3::Ident());
        return true;
    }

    bool found = false;
    float extent = 0.0f;
    if ( const World::rbcolls *colls = unit.getBACT_collNodes() )
    {
        for ( const World::TRoboColl &sphere : colls->roboColls )
        {
            if ( sphere.robo_coll_radius <= 0.01f )
                continue;
            const float down = (float)sphere.coll_pos.y + sphere.robo_coll_radius;
            extent = found ? std::max(extent, down) : down;
            found = true;
        }
    }
    // Vanilla units only have the radius sphere around their origin.
    if ( !found && unit._radius > 0.01f )
    {
        extent = unit._radius;
        found = true;
    }
    *out = extent;
    return found;
}

// One frame of the glide from the old height to the new one.
float OvereofStep(float current, float target, int frameTime)
{
    // TODO(human): choose how the unit glides to its new height. The line below
    // is a working default: constant speed, 60 units per second.
    const float maxStep = 60.0f * frameTime / 1000.0f;
    return current + std::max(-maxStep, std::min(maxStep, target - current));
}
}

float NC_STACK_ypabact::ComputeAutoOvereof()
{
    float height = _overeofBase;
    float hull = 0.0f;
    if ( RestDownExtent(*this, &hull) )
        height = hull;

    for ( const World::TRoboGun &gun : _unitGuns )
    {
        NC_STACK_ypabact *gunObj = gun.gun_obj;
        if ( !gunObj || gunObj->IsDestroyed() || (gunObj->_status_flg & BACT_STFLAG_DEATH1) )
            continue;

        float reach = 0.0f;
        RestDownExtent(*gunObj, &reach);
        height = std::max(height, (float)gun.pos.y + reach);
    }

    return std::max(0.0f, height);
}

void NC_STACK_ypabact::EnableAutoOvereof(float base)
{
    _overeofAuto = true;
    _overeofBase = base;
    _overeof = _overeofTarget = ComputeAutoOvereof();
    _overeofDirty = _overeofSnap = true;
}

void NC_STACK_ypabact::UpdateAutoOvereof(int frameTime)
{
    if ( !_overeofAuto || _isUnitGunChild )
        return;

    if ( _overeofDirty )
    {
        _overeofDirty = false;
        _overeofTarget = ComputeAutoOvereof();
    }

    const float next = _overeofSnap ? _overeofTarget : OvereofStep(_overeof, _overeofTarget, frameTime);
    _overeofSnap = false;
    if ( next == _overeof )
        return;

    // A unit resting on the ground moves with its height; a flying one only
    // shows it at the next landing.
    if ( IsGroundUnit() || _bact_type == BACT_TYPES_GUN || (_status_flg & BACT_STFLAG_LAND) )
        _position.y -= next - _overeof;
    _overeof = next;
}
