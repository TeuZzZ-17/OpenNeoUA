// Tank fire AI, ground support profile and terrain alignment.
#include <cinttypes>
#include <cstdio>
#include <cstddef>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <string>
#include "game/yw.h"
#include "world/horizon.h"
#include "game/ypatank.h"
#include "game/yparobo.h"
#include "game/yw_impl.h"
#include "common/log.h"
#include "system/gfx.h"
#include "system/inivals.h"
#include "system/tform.h"
#include "game/yw_net.h"
#include "game/ypatank_parts.h"

static bool ypatank_ShouldPlayCrashlandSound(const NC_STACK_ypatank *tank, float speed, float minSpeed)
{
    // The crash-land sample belongs to the vehicle prototype, not to the
    // optional modern fall-damage percentage mode. AI tanks therefore make the
    // same hard-landing sound as a player-controlled tank whenever the impact
    // is strong enough. Pure viewer/spectator actors remain excluded.
    if ( !tank || fabs(speed) <= minSpeed )
        return false;

    if ( tank->getBACT_inputting() )
        return true;

    return !(tank->_oflags & BACT_OFLAG_VIEWER);
}

static const float YPATANK_FIXED_TICK_GROUND_POSE_ROT_MULT_DEFAULT = 5.5f;

static bool ypatank_UseFixedTickGroundPose()
{
    return true;
}

static float ypatank_ReadSlopeResponse(Common::Ini::Key &key)
{
    const float fallback = YPATANK_FIXED_TICK_GROUND_POSE_ROT_MULT_DEFAULT;
    const std::string value = key.Get<std::string>();
    if ( value.empty() || value.find(',') != std::string::npos )
        return fallback;

    try
    {
        size_t pos = 0;
        float parsedMult = std::stof(value, &pos);
        if ( std::isfinite(parsedMult) && value.find_first_not_of(" \t\r\n", pos) == std::string::npos )
            return std::clamp(parsedMult, 2.0f, 30.0f);
    }
    catch (...)
    {
    }

    return fallback;
}

static float ypatank_FixedTickGroundPoseRotMult()
{
    static const float mult = ypatank_ReadSlopeResponse(System::IniConf::GameFixedTickTankGroundPoseMult);
    return mult;
}

// Critically damped return of `offset` to zero: no overshoot, and the speed
// changes gradually instead of jumping. A steadily moving target is followed
// 2 / rate seconds late.
template<typename T>
static void ypatank_SpringStep(T &offset, T &speed, float rate, float dt)
{
    const float decay = expf(-rate * dt);
    const T change = (speed + offset * rate) * dt;
    offset = (offset + change) * decay;
    speed = (speed - change * rate) * decay;
}

size_t NC_STACK_ypatank::CheckFireAI(bact_arg101 *arg)
{
    vec3d v34 = arg->pos - _position;

    float v37 = v34.length();

    if ( v37 == 0.0 )
        return 0;

    v34 /= v37;

    _tankExpectTgt = true;

    ypaworld_arg136 arg149;

    const bool checkUnitPath = arg->unkn == 2 && ypabact_IsNewAiEnabled();
    arg149.stPos = checkUnitPath && arg->has_launch_pos ? arg->launch_pos : _position;
    arg149.vect = arg->pos - arg149.stPos;
    arg149.flags = 0;

    _world->ypaworld_func149(&arg149);

    if ( arg149.isect )
    {
        if ( arg->unkn == 2 )
        {
            NC_STACK_ypabact *v15;

            if ( _secndTtype == BACT_TGT_TYPE_UNIT )
                v15 = _secndT.pbact;
            else
                v15 = _primT.pbact;

            if ( v15 )
            {
                if ( v15->_bact_type == BACT_TYPES_TANK || v15->_bact_type == BACT_TYPES_CAR || v15->_bact_type == BACT_TYPES_GUN )
                    _tankExpectTgt = false;
            }
        }
        else
        {
            yw_130arg arg130;
            yw_130arg arg130_1;

            arg130.pos_x = arg->pos.x;
            arg130.pos_z = arg->pos.z;

            arg130_1.pos_x = arg149.isectPos.x;
            arg130_1.pos_z = arg149.isectPos.z;

            if ( _world->GetSectorInfo(&arg130) )
            {
                if ( _world->GetSectorInfo(&arg130_1) )
                {
                    if ( arg130.pcell != arg130_1.pcell )
                    {
                        _tankExpectTgt = false;
                    }
                    else
                    {
                        if ( arg130.pcell->SectorType != 1 )
                        {
                            int v17 = (arg130.pos_x + -150.0) / 300.0;
                            int v18 = (arg130.pos_z + 150.0) / 300.0;

                            int v19 = (arg130_1.pos_x + -150.0) / 300.0;
                            int v20 = (arg130_1.pos_z + 150.0) / 300.0;

                            if ( v17 != v19 || v20 != v18 )
                            {
                                _tankExpectTgt = false;
                            }
                        }
                    }
                }
            }
        }
    }

    int v43 = 0;
    int fireWeapon = arg->weapon >= 0 ? arg->weapon : GetCurrentWeaponId();

    World::TWeapProto *v22 = _world->FindWeaponProto(fireWeapon);
    if ( v22 )
    {
        if ( (v22->_weaponFlags & World::TWeapProto::WEAPON_FLAG_PROJECTILE) &&
             !v22->IsKamikaze() )
            v43 = v22->GetFireControlFlags();
        else
            v22 = nullptr;
    }

    if ( !v22 )
    {
        if ( !HasMinigun() )
            return 0;
        v43 = 2;
    }

    // A fire trigger area replaces the downward bomb/vertical-laser test; its own
    // candidates already respect the primary weapon elevation window.
    size_t triggerAreaFire = 0;
    // A forward cone can acquire through a ridge. Check the actual muzzle
    // and selected unit before the trigger-area fast return.
    const bool usesArea = v22 && CheckAIFireTriggerArea(*v22, arg, &triggerAreaFire);
    if ( checkUnitPath && v22 &&
         !v22->IsArcGrenade() && !v22->IsBombLike() )
    {
        if ( usesArea && arg->fire_trigger_area_target )
        {
            // The stepped world trace converts stPos to local tile space.
            arg149.stPos = arg->has_launch_pos ? arg->launch_pos : _position;
            arg149.vect = arg->fire_trigger_area_target->_position - arg149.stPos;
            _world->ypaworld_func149(&arg149);
        }
        _tankExpectTgt = !arg149.isect;
        if ( !_tankExpectTgt )
            return 0;
    }
    if ( usesArea )
        return triggerAreaFire;

    // Only the primary Weapon uses this window and anti-air unit filter. Keep the
    // existing MGUN fallback and independent AI minigun firing conditions unchanged.
    if ( v22 && ((arg->unkn == 2 && !ypabact_CanWeaponTargetUnit(*v22, arg->target)) ||
                 !IsPrimaryWeaponElevationAllowed(v34, false)) )
        return 0;

    if ( !_tankExpectTgt && !(v22 && v22->IsArcGrenade()) )
        return 0;

    if ( v22 && v22->IsArcGrenade() )
    {
        const vec3d launchPos = arg->has_launch_pos
                                    ? arg->launch_pos
                                    : GetBodyOrigin() + GetBodyRotation().Transpose().Transform(_fire_pos);
        vec3d launchDirection;
        if ( !ypabact_TrySolveArcGrenadeDirection(
                 launchPos, arg->pos, *v22, &launchDirection) )
        {
            return 0;
        }
    }

    float v38 = 0.0;

    if ( v34.XZ() != vec2d(0.0, 0.0) )
    {
        float tmpsq = v34.XZ().length();

        if (isnormal(tmpsq))  // Not nullptr, NAN, INF
            v38 = v34.XZ().dot( _rotation.AxisZ().XZ() ) / tmpsq;

        tmpsq = _rotation.AxisZ().XZ().length();

        if (isnormal(tmpsq))  // Not nullptr, NAN, INF
            v38 /= tmpsq;
        else
            v38 = 0.0;
    }
    else
    {
        v38 = 0.0;
    }

    const float maxFireRange = ComputeAIEffectiveFireRange(v22);

    if ( arg->unkn == 2 )
    {
        if ( v43 )
        {
            if ( v37 < maxFireRange && v38 > 0.93 )
            {
                if ( (v22 && v22->IsArcGrenade()) ||
                     (v34.y > -0.85 && v34.y < 0.2) )
                    return 1;
            }
        }
        else if ( v34.y > 0.98 )
        {
            return 1;
        }
    }
    else if ( v22 )
    {
        if ( v43 )
        {
            if ( v37 < maxFireRange && v38 > 0.91 )
            {
                if ( (v22 && v22->IsArcGrenade()) ||
                     (v34.y > -0.4 && v34.y < 0.3) )
                    return 1;
            }
        }
        else if ( v34.y > 0.92 )
        {
            return 1;
        }
    }
    return 0;
}

bool NC_STACK_ypatank::TestTargetSector(const NC_STACK_ypabact * tgt) const
{
    if ( tgt->_cellId.x == _cellId.x || tgt->_cellId.y == _cellId.y )
    {
        if ( fabs(_pSector->height - tgt->_pSector->height) >= 500.0 )
            return false;
    }
    else
    {
        yw_130arg arg130;
        arg130.pos_x = _position.x;
        arg130.pos_z = tgt->_position.z;

        _world->GetSectorInfo(&arg130);

        cellArea *arg130_Pcell = arg130.pcell;
        arg130.pos_x = tgt->_position.x;
        arg130.pos_z = _position.z;

        _world->GetSectorInfo(&arg130);

        if ( fabs(_pSector->height    - arg130_Pcell->height) >= 500.0 && fabs(arg130.pcell->height -   tgt->_pSector->height) >= 500.0 )
            return false;
        if ( fabs(_pSector->height    - arg130.pcell->height) >= 500.0 && fabs(arg130_Pcell->height -   tgt->_pSector->height) >= 500.0 )
            return false;
        if ( fabs(_pSector->height    - arg130_Pcell->height) >= 500.0 && fabs(_pSector->height    - arg130.pcell->height) >= 500.0 )
            return false;
        if ( fabs(arg130_Pcell->height -   tgt->_pSector->height) >= 500.0 && fabs(arg130.pcell->height -   tgt->_pSector->height) >= 500.0 )
            return false;
    }
    return true;
}

void NC_STACK_ypatank::CorrectPositionOnLand()
{
    if (CollisionsDisabled()) return;
    NC_STACK_ypabact::CorrectPositionOnLand();

    if ( _status_flg & BACT_STFLAG_LAND )
    {
        float v6;

        if ( getBACT_viewer() )
            v6 = _viewer_overeof;
        else
            v6 = _overeof;

        ypaworld_arg136 arg136;
        arg136.stPos = _position;
        arg136.vect = vec3d::OY( v6 * 2.0 );
        arg136.flags = 0;

        TraceWorldCollision(&arg136);

        if ( arg136.isect )
            _position.y = arg136.isectPos.y - v6;
        else
            _status_flg &= ~BACT_STFLAG_LAND;
    }
}

vec3d NC_STACK_ypatank::TankTip(vec3d v)
{
    float force = _thraction - _airconst * _fly_dir_length;

    if ( fabs(force) > 3.0 )
    {
        float angle = 0.2 * (force / _force);

        v = mat3x3::AxisAngle(_rotation.AxisX(), -angle).Transform(v);
    }
    return v;
}

// Lowest hull points near the front and rear ends. A centre-only ground ray
// lets long hulls dig their nose into concave slope changes (flat -> climb,
// descent -> flat) while the rate-limited pose is still turning.
bool NC_STACK_ypatank::UpdateGroundSupportProfile()
{
    const bool fromProfile = _collisionShape && !_collisionShape->parts.empty();
    const void *source = fromProfile ? static_cast<const void *>(_collisionShape.get())
                                     : static_cast<const void *>(_vp_normal);
    if ( source == _groundSupportSource )
        return _groundSupportValid;

    _groundSupportSource = source;
    _groundSupportValid = false;
    if ( !source )
        return false;

    std::vector<vec3d> points;
    if ( fromProfile )
    {
        for (const Collision::Part &part : _collisionShape->parts)
            points.insert(points.end(), part.vertices.begin(), part.vertices.end());
    }
    else
    {
        std::vector<yw_AttachedFXTriangle> triangles;
        mat3x3 transform = yw_BuildVPRotationMatrix(_vp_rotation);
        transform *= mat3x3::Scale(yw_SafeVPScale(_vp_scale));
        yw_CollectAttachedFXTriangles(_vp_normal, transform, vec3d(0.0, 0.0, 0.0), &triangles);
        for (const yw_AttachedFXTriangle &triangle : triangles)
            points.insert(points.end(), triangle.begin(), triangle.end());
    }
    if ( points.empty() )
        return false;

    float top = points[0].y, bottom = points[0].y;
    for (const vec3d &p : points)
    {
        top = std::min(top, (float)p.y);
        bottom = std::max(bottom, (float)p.y);
    }

    // Lower half only (y points down): barrels, antennas and turret
    // overhangs never touch the ground.
    const float middle = (top + bottom) * 0.5f;
    float front = -1e30f, rear = 1e30f;
    float minX = 1e30f, maxX = -1e30f;
    for (const vec3d &p : points)
    {
        if ( p.y < middle )
            continue;
        front = std::max(front, (float)p.z);
        rear = std::min(rear, (float)p.z);
        minX = std::min(minX, (float)p.x);
        maxX = std::max(maxX, (float)p.x);
    }

    const float length = front - rear;
    if ( !std::isfinite(length) || length <= 1.0f )
        return false;

    // Lowest point of each end within its last 12% of length.
    const float band = length * 0.12f;
    float frontLow = middle, rearLow = middle;
    for (const vec3d &p : points)
    {
        if ( p.y < middle )
            continue;
        if ( p.z >= front - band )
            frontLow = std::max(frontLow, (float)p.y);
        if ( p.z <= rear + band )
            rearLow = std::max(rearLow, (float)p.y);
    }

    // Pull probes slightly inward so they sit under tracks/wheels rather than overhanging tips.
    _groundSupportFrontZ = front * 0.85f;
    _groundSupportRearZ = rear * 0.85f;
    _groundSupportHalfWidth = std::max(1.0f, 0.5f * (maxX - minX) * 0.75f);
    _groundSupportFrontRise = bottom - frontLow;
    _groundSupportRearRise = bottom - rearLow;
    // Use the track contact span if both ends have identifiable treads.
    // The hull overhang is not a wheelbase.
    float nose = -1e30f, tail = 1e30f, noseRise = 0, tailRise = 0;
    for (const vec3d &p : points)
        if (p.y >= bottom - 1.0f)
        {
            if (p.z > nose) { nose = p.z; noseRise = bottom - p.y; }
            if (p.z < tail) { tail = p.z; tailRise = bottom - p.y; }
        }
    if (nose - tail >= length * 0.5f)
    {
        _groundSupportFrontZ = nose;
        _groundSupportRearZ = tail;
        _groundSupportFrontRise = noseRise;
        _groundSupportRearRise = tailRise;
    }
    _groundSupportValid = true;
    return true;
}

void NC_STACK_ypatank::GetGroundSupportFootprint(float *frontZ, float *rearZ, float *halfWidth, float *frontRise, float *rearRise)
{
    if ( UpdateGroundSupportProfile() )
    {
        *frontZ = _groundSupportFrontZ;
        *rearZ = _groundSupportRearZ;
        *halfWidth = _groundSupportHalfWidth;
        *frontRise = _groundSupportFrontRise;
        *rearRise = _groundSupportRearRise;
        return;
    }

    const float halfLen = std::max(10.0f, _radius * 0.75f);
    *frontZ = halfLen;
    *rearZ = -halfLen;
    *halfWidth = std::max(8.0f, _radius * 0.6f);
    *frontRise = 0.0f;
    *rearRise = 0.0f;
}

// 5-point ground support sample under the hull footprint (centre + 4 corners).
bool NC_STACK_ypatank::SampleGroundSupport(float overeof, GroundSupportSample *out,
                                         const ypaworld_arg136 *support, const vec3d &ahead)
{
    *out = GroundSupportSample();

    float frontZ = 0.0f, rearZ = 0.0f, halfWidth = 0.0f, frontRise = 0.0f, rearRise = 0.0f;
    GetGroundSupportFootprint(&frontZ, &rearZ, &halfWidth, &frontRise, &rearRise);

    // Physics must never depend on camera visibility or visual interpolation.
    const mat3x3 previous = (support ? _rotation : GetGroundVisualRotation()).Transpose();

    // A slope ahead can rise or drop as far as it is away.
    const float reach = ahead.XZ().length();
    const float up = std::max(60.0f, overeof + 50.0f) + reach;
    const float down = std::max(140.0f, overeof + 110.0f) + reach;

    ypaworld_arg136 centerArg;
    centerArg.stPos = vec3d(_position.x, _position.y + overeof - up, _position.z) + ahead;
    centerArg.vect = vec3d::OY(up + down);
    centerArg.flags = 0;

    if ( support )
        centerArg = *support;
    else
        TraceWorldCollision(&centerArg);

    vec3d centerNormal = vec3d::OY(1.0);
    if ( centerArg.isect && centerArg.skel &&
         centerArg.polyID >= 0 && (size_t)centerArg.polyID < centerArg.skel->polygons.size() )
    {
        out->centerHit = true;
        out->centerPoint = centerArg.isectPos;
        centerNormal = centerArg.skel->GroundNormal(centerArg.polyID);
        if ( centerNormal.y < 0.0 )
            centerNormal = -centerNormal;
    }

    const float cornerX[4] = { -halfWidth, halfWidth, -halfWidth, halfWidth };
    const float cornerZ[4] = { frontZ, frontZ, rearZ, rearZ };
    const float halfLen = std::max(10.0f, 0.5f * (frontZ - rearZ));
    const float maxStepUp = halfLen * 1.15f + 25.0f;

    vec3d cornerNormalSum(0.0, 0.0, 0.0);
    int cornerNormalCount = 0;

    for (int i = 0; i < 4; ++i)
    {
        const vec3d probeXZ = _position + ahead + previous.Transform(
            vec3d(cornerX[i], overeof - (i < 2 ? frontRise : rearRise), cornerZ[i]));
        ypaworld_arg136 arg;
        arg.stPos = vec3d(probeXZ.x, _position.y + ahead.y + overeof - up, probeXZ.z);
        arg.vect = vec3d::OY(up + down);
        arg.flags = 0;

        TraceWorldCollision(&arg);

        // A terrain transition is handled by the normal slope controller.
        if ( support && arg.hitCollisionType != support->hitCollisionType )
            return false;

        if ( !arg.isect || !arg.skel ||
             arg.polyID < 0 || (size_t)arg.polyID >= arg.skel->polygons.size() )
            continue;

        vec3d polyNormal = arg.skel->GroundNormal(arg.polyID);
        if ( polyNormal.y < 0.45 )
            continue;

        if ( out->centerHit &&
             (arg.isectPos.y < out->centerPoint.y - maxStepUp ||
              arg.isectPos.y > out->centerPoint.y + maxStepUp) )
            continue;

        out->cornerValid[i] = true;
        out->cornerPoint[i] = arg.isectPos;
        out->cornerNormal[i] = polyNormal;
        out->cornerHits++;
        if ( i < 2 )
            out->hasFrontHit = true;
        else
            out->hasRearHit = true;

        cornerNormalSum += polyNormal;
        cornerNormalCount++;
    }

    if ( !out->centerHit && !(out->hasFrontHit && out->hasRearHit) )
        return false;

    auto avgPair = [&](int a, int b, vec3d *avgOut) -> bool
    {
        if ( out->cornerValid[a] && out->cornerValid[b] )
        {
            *avgOut = (out->cornerPoint[a] + out->cornerPoint[b]) * 0.5;
            return true;
        }
        if ( out->cornerValid[a] )
        {
            *avgOut = out->cornerPoint[a];
            return true;
        }
        if ( out->cornerValid[b] )
        {
            *avgOut = out->cornerPoint[b];
            return true;
        }
        return false;
    };

    vec3d frontAvg, rearAvg, leftAvg, rightAvg;
    const bool hasFront = avgPair(0, 1, &frontAvg);
    const bool hasRear = avgPair(2, 3, &rearAvg);
    const bool hasLeft = avgPair(0, 2, &leftAvg);
    const bool hasRight = avgPair(1, 3, &rightAvg);

    vec3d fitted = vec3d::OY(1.0);
    bool haveFitted = false;

    if ( hasFront && hasRear && hasLeft && hasRight )
    {
        const vec3d pitch = frontAvg - rearAvg;
        const vec3d roll = rightAvg - leftAvg;
        vec3d crossN = roll * pitch;
        if ( crossN.y < 0.0 )
            crossN = -crossN;
        if ( crossN.normalise() > 1e-4 )
        {
            fitted = crossN;
            haveFitted = true;
        }
    }

    if ( !haveFitted && hasFront && hasRear && out->centerHit )
    {
        vec3d chord = frontAvg - rearAvg;
        if ( chord.normalise() > 1e-4 )
        {
            vec3d support = centerNormal - chord * centerNormal.dot(chord);
            if ( support.y < 0.0 )
                support = -support;
            if ( support.normalise() > 1e-4 )
            {
                fitted = support;
                haveFitted = true;
            }
        }
    }

    if ( !haveFitted )
    {
        if ( out->centerHit )
            fitted = centerNormal;
        else if ( cornerNormalCount > 0 && cornerNormalSum.normalise() > 1e-4 )
            fitted = cornerNormalSum;
    }

    out->normal = fitted;
    out->valid = true;
    return true;
}

float NC_STACK_ypatank::ComputeGroundSupportTargetY(float overeof, const GroundSupportSample &sample, const mat3x3 &visualRot)
{
    double baseGroundY = 0.0;
    if ( sample.centerHit )
    {
        baseGroundY = sample.centerPoint.y;
    }
    else
    {
        double sumY = 0.0;
        int count = 0;
        for (int i = 0; i < 4; ++i)
        {
            if ( sample.cornerValid[i] )
            {
                sumY += sample.cornerPoint[i].y;
                count++;
            }
        }
        baseGroundY = count > 0 ? (sumY / count) : (_position.y + overeof);
    }

    const float baseChassisY = (float)(baseGroundY - overeof);
    // The authored ground clearance is measured along the hull's local Y.
    // On a slope its vertical equivalent is larger than on level ground.
    const mat3x3 toWorld = visualRot.Transpose();
    float targetY = (float)(baseGroundY - overeof / std::max(0.6, visualRot.AxisY().y));

    float frontZ = _groundSupportFrontZ, rearZ = _groundSupportRearZ;
    float halfWidth = _groundSupportHalfWidth;
    float frontRise = _groundSupportFrontRise, rearRise = _groundSupportRearRise;
    if ( !_groundSupportValid )
    {
        const float halfLen = std::max(10.0f, _radius * 0.75f);
        frontZ = halfLen;
        rearZ = -halfLen;
        halfWidth = std::max(8.0f, _radius * 0.6f);
        frontRise = 0.0f;
        rearRise = 0.0f;
    }

    const float cornerX[4] = { -halfWidth, halfWidth, -halfWidth, halfWidth };
    const float cornerZ[4] = { frontZ, frontZ, rearZ, rearZ };
    const float cornerRise[4] = { frontRise, frontRise, rearRise, rearRise };

    vec3d contact[4];
    auto heightAt = [&](int i, const vec3d &offset) {
        const vec3d &n = sample.cornerNormal[i];
        return _position.y + n.dot(sample.cornerPoint[i] - _position - offset) / n.y;
    };
    for (int i = 0; i < 4; ++i)
    {
        if ( !sample.cornerValid[i] ) continue;
        contact[i] = toWorld.Transform(vec3d(cornerX[i], overeof - cornerRise[i], cornerZ[i]));
        targetY = std::min(targetY, (float)heightAt(i, contact[i]));
    }

    // A track may rest on a crest between the front and rear probes.
    // Intersect the two measured planes along the track, only when they
    // also explain the measured centre height (no extrapolation over pits).
    for (int i = 0; i < 2; ++i)
    {
        const int rear = i + 2;
        if (!sample.centerHit || !sample.cornerValid[i] || !sample.cornerValid[rear]) continue;
        const double a = heightAt(i,contact[i]), b = heightAt(rear,contact[rear]);
        const double frontGap = a - heightAt(rear,contact[i]);
        const double backGap = b - heightAt(i,contact[rear]);
        // At the foot of a ramp the nose or tail can touch before the
        // tracks do. Only test hull overhang on a confirmed concave fold.
        if (frontGap < -0.5 && backGap < -0.5 && _collisionShape &&
            fabs(std::min(heightAt(i,vec3d()),heightAt(rear,vec3d())) - baseGroundY) <= 0.5)
        {
            double predicted = targetY;
            vec3d tip;
            for (const auto &part : _collisionShape->parts)
                for (const vec3d &vertex : part.vertices)
                {
                    if (vertex.y < 0) continue;
                    const vec3d offset = toWorld.Transform(vertex);
                    const double y = std::min(heightAt(i,offset),heightAt(rear,offset));
                    if (y < predicted) { predicted = y; tip = offset; }
                }
            // A short crater facet does not extend to the far end of a
            // long hull. Confirm the limiting vertex before lifting it.
            if (predicted < targetY)
            {
                ypaworld_arg136 hit;
                if (TraceGroundSupport(_position + tip.X0Z(), overeof, hit))
                    targetY = std::min(targetY, float(std::max(predicted, hit.isectPos.y - tip.y)));
            }
            break;
        }
        if (frontGap <= 0.001 || backGap <= 0.001) continue;
        const double centre = std::max(heightAt(i,vec3d()),heightAt(rear,vec3d()));
        if (fabs(centre - baseGroundY) > 0.5) continue;
        const double t = frontGap / (frontGap + backGap);
        targetY = std::min(targetY, (float)(a + (b - backGap - a) * t));
    }

    const float maxLift = std::min(overeof + 22.0f, 32.0f);
    targetY = std::max(targetY, baseChassisY - maxLift);
    return targetY;
}

void NC_STACK_ypatank::UpdateGroundVisualPose(float dtime)
{
    const float dt = (dtime > 0.0f && std::isfinite(dtime)) ? std::min(dtime, 0.1f) : 0.0f;
    // Keep impact travel out of the five-point suspension's feedback loop.
    const double previousY = _groundVisualLastPos.y + _groundVisualOffsetY;
    _groundVisualOffsetY -= _landingTravel;
    UpdateGroundSuspension(dt);

    if ( dt == 0 || (_status != BACT_STATUS_NORMAL && _status != BACT_STATUS_IDLE) ||
         getBACT_viewer() || (_world && _world->_viewerBact && _world->_viewerBact->_parent == this) ||
         CollisionsDisabled() )
    {
        _landingSpeed = _landingTravel = _landingVelocity = 0.0f;
        return;
    }
    if ( !(_status_flg & BACT_STFLAG_LAND) )
    {
        _landingSpeed = std::max(0.0f, float(_fly_dir.y * _fly_dir_length * 6.0));
        _landingTravel = _landingVelocity = 0.0f;
        return;
    }

    // Carry a fraction of downward speed through the first contact. The
    // critically damped return has one compression, even on a concave floor.
    if ( _landingSpeed > 0.0f )
    {
        const float step = float(_position.y + _groundVisualOffsetY - previousY);
        const float stroke = std::min(4.0f, _overeof * 0.12f);
        if ( stroke > 0 && fabs(step) < 180.0f )
        {
            _landingTravel = -std::min(stroke, std::max(0.0f, step * 0.5f));
            _landingVelocity = std::min(stroke * 15.0f, _landingSpeed * 0.35f);
        }
        _landingSpeed = 0.0f;
    }
    else if ( _landingTravel != 0 || _landingVelocity != 0 )
    {
        ypatank_SpringStep(_landingTravel, _landingVelocity, 24.0f, dt);
        if ( fabs(_landingTravel) < 0.01f && fabs(_landingVelocity) < 0.2f )
            _landingTravel = _landingVelocity = 0.0f;
    }
    _groundVisualOffsetY += _landingTravel;
}

void NC_STACK_ypatank::UpdateGroundSuspension(float dt)
{
    // Only an uninterrupted ground pose carries its tilt speed to the next tick.
    vec3d tiltSpeed = _groundTiltSpeed;
    _groundTiltSpeed = vec3d();

    auto slerpUnitVec = [](const vec3d &from, const vec3d &to, float t) -> vec3d
    {
        if ( t >= 1.0f )
            return to;
        if ( t <= 0.0f )
            return from;
        const float dot = std::max(-1.0f, std::min(1.0f, (float)from.dot(to)));
        const float theta = clp_acos(dot);
        if ( theta < 1e-5f )
            return to;
        const float sinTheta = sinf(theta);
        if ( sinTheta < 1e-5f )
            return to;
        vec3d res = from * (sinf((1.0f - t) * theta) / sinTheta) + to * (sinf(t * theta) / sinTheta);
        res.normalise();
        return res;
    };

    // The viewed vehicle (cockpit / first person, including mounted unit_gun turrets)
    // keeps the original fixed camera and body pose: the render-only suspension is
    // never applied to it.
    const bool viewerOnThisOrChild =
        (_oflags & BACT_OFLAG_VIEWER) ||
        (_world && _world->_viewerBact && _world->_viewerBact->_parent == this);
    // Applying a second, delayed suspension to an already fitted hull
    // would separate the visible tracks from the collision body.
    if ( viewerOnThisOrChild || (_groundHullAligned && (_status_flg & BACT_STFLAG_LAND) &&
                                 !getBACT_inputting() && !CollisionsDisabled()) )
    {
        // Keep the last fitted pose as the starting point when the next
        // tick hands a partial footprint back to the visual suspension.
        const double delta = _groundVisualLastPhysY + _groundVisualOffsetY - _position.y;
        const double limit = std::max(105.0 * dt, (_position - _groundVisualLastPos).XZ().length());
        const bool blend = !viewerOnThisOrChild && _groundVisualPoseActive && dt > 0 &&
                           fabs(delta) < 35.0;
        _groundVisualPoseActive = !viewerOnThisOrChild;
        _groundVisualOffsetY = blend ? delta - std::max(-limit, std::min(limit, delta)) : 0;
        _groundVisualUp = _rotation.AxisY();
        _groundVisualLastPos = _position;
        _groundVisualLastPhysY = _position.y;
        return;
    }

    if ( !(_status_flg & BACT_STFLAG_LAND) ||
         _status == BACT_STATUS_DEAD ||
         _status == BACT_STATUS_CREATE ||
         _status == BACT_STATUS_BEAM ||
         CollisionsDisabled() )
    {
        if ( _groundVisualPoseActive )
        {
            if ( dt > 0.0f )
            {
                const float alpha = 1.0f - expf(-dt / 0.06f);
                _groundVisualOffsetY *= (1.0f - alpha);
                _groundVisualUp = slerpUnitVec(_groundVisualUp, _rotation.AxisY(), alpha);
            }
            else
            {
                _groundVisualOffsetY = 0.0f;
                _groundVisualUp = _rotation.AxisY();
            }

            if ( fabs(_groundVisualOffsetY) < 0.05f && _groundVisualUp.dot(_rotation.AxisY()) > 0.9999 )
            {
                _groundVisualOffsetY = 0.0f;
                _groundVisualUp = _rotation.AxisY();
                _groundVisualPoseActive = false;
            }
        }
        if ( !_groundVisualPoseActive )
        {
            _groundVisualLastPhysY = _position.y;
            _groundVisualLastPos = _position;
            _groundVisualUp = _rotation.AxisY();
        }
        return;
    }

    // Purely visual 5-raycast suspension: skip for tanks well outside the
    // camera view or beyond draw distance so physics stays untouched while
    // saving CPU on large battles.
    if ( _world )
    {
        if ( TF::TForm3D *view = TF::Engine.GetViewPoint() )
        {
            const vec3d viewPos = view->CalcSclRot.Transform(_position - view->CalcPos);
            const float visualMargin = std::max(_radius * 4.0f, 400.0f);
            const auto flags = _world->_skyRender && _world->_skyObject ? GFX::RFLAGS_ALPHA_FOG : 0;
            if ( World::HorizonDistance(_position - view->CalcPos, viewPos.length(), flags) - visualMargin > _world->GetEffectDrawDistance() ||
                 !GFX::Engine.IsViewSphereVisible(viewPos, visualMargin) )
            {
                _groundVisualPoseActive = false;
                _groundVisualOffsetY = 0.0f;
                _groundVisualUp = _rotation.AxisY();
                _groundVisualLastPhysY = _position.y;
                _groundVisualLastPos = _position;
                return;
            }
        }
    }

    const float v5 = getBACT_viewer() ? _viewer_overeof : _overeof;

    const bool teleported = (_position - _groundVisualLastPos).length() > 180.0;
    const bool continuous = _groundVisualPoseActive && !teleported;
    _groundVisualPoseActive = true;
    if ( teleported )
    {
        _groundVisualOffsetY = 0.0f;
        _groundVisualLastPhysY = _position.y;
        _groundVisualLastPos = _position;
        _groundVisualUp = _rotation.AxisY();
    }

    GroundSupportSample sample;
    const bool haveSample = SampleGroundSupport(v5, &sample);
    vec3d targetUp = (haveSample && sample.normal.y >= 0.45) ? sample.normal : _rotation.AxisY();

    if ( dt > 0.0f )
    {
        static const float poseMult = ypatank_ReadSlopeResponse(System::IniConf::GameTankVisualSlopeResponse);
        const float lag = 0.60f / poseMult;

        // The spring answers late, so it aims at the ground the hull will rest
        // on by then: the tilt starts gently and still matches the slope.
        vec3d ahead = continuous ? (_position - _groundVisualLastPos).X0Z() * (lag / dt) : vec3d();
        ahead.y = -targetUp.dot(ahead) / std::max(0.45, (double)targetUp.y);
        GroundSupportSample next;
        if ( haveSample && ahead.length() > 0.5 && SampleGroundSupport(v5, &next, nullptr, ahead) &&
             next.cornerHits == 4 && next.normal.y >= 0.6 )
            targetUp = next.normal;

        if ( !continuous )
            tiltSpeed = vec3d();
        vec3d tilt = _groundVisualUp - targetUp;
        ypatank_SpringStep(tilt, tiltSpeed, 2.0f / lag, dt);
        _groundVisualUp = targetUp + tilt;
        _groundVisualUp.normalise();
        _groundTiltSpeed = tiltSpeed;
    }
    else
    {
        _groundVisualUp = targetUp;
    }

    const mat3x3 visualRot = GetGroundVisualRotation();
    const vec3d travel = (_position - _groundVisualLastPos).X0Z();
    float targetWorldY = (float)_position.y;
    if ( haveSample && sample.valid )
    {
        const float contactY = ComputeGroundSupportTargetY(v5, sample, visualRot);
        // A continuous slope can carry the visible hull through a small
        // upward physics correction. Keep the lift-only rule at grade breaks.
        const bool planarSupport = sample.centerHit && sample.cornerHits == 4 && sample.normal.y >= 0.6 &&
            std::all_of(std::begin(sample.cornerNormal), std::end(sample.cornerNormal),
                        [&](const vec3d &normal) { return normal.dot(sample.normal) > 0.999; });
        const float allowedDrop = planarSupport && sample.normal.dot(travel) < -0.02 * travel.length()
            ? 8.0f : 0.0f;
        targetWorldY = std::min(targetWorldY + allowedDrop, contactY);
    }

    // Carry the previous support height along the fitted plane. Damping
    // absolute world Y would lift fast vehicles on descents and bury them
    // on climbs. Only changes relative to the plane need suspension travel.
    double currentWorldY = _groundVisualLastPhysY + _groundVisualOffsetY;
    if ( haveSample && sample.valid && sample.normal.y >= 0.6 )
    {
        currentWorldY -= sample.normal.dot(travel) / sample.normal.y;
    }
    const double planeY = currentWorldY;
    if ( dt > 0.0f )
    {
        const float tauY = (targetWorldY < currentWorldY) ? 0.035f : 0.095f;
        currentWorldY += (targetWorldY - currentWorldY) * (1.0 - exp(-dt / tauY));
    }
    else
    {
        currentWorldY = targetWorldY;
    }

    if (haveSample && sample.valid && sample.normal.y >= 0.6)
    {
        currentWorldY = std::max(targetWorldY - 0.5, std::min(targetWorldY + 0.5, currentWorldY));
        // A probe crossing a triangle seam can abruptly change the target.
        // Limit only the correction relative to travel along the slope.
        if (continuous && dt > 0)
        {
            const double stroke = std::max(75.0 * dt, (_position - _groundVisualLastPos).XZ().length());
            currentWorldY = std::max(planeY - stroke, std::min(planeY + stroke, currentWorldY));
        }
    }
    _groundVisualOffsetY = std::max(-35.0f, std::min(14.0f, (float)(currentWorldY - _position.y)));
    _groundVisualLastPhysY = _position.y;
    _groundVisualLastPos = _position;
}

bool NC_STACK_ypatank::TraceGroundSupport(const vec3d &position, float clearance, ypaworld_arg136 &hit)
{
    hit.stPos = position + vec3d::OY(clearance - 50.0);
    hit.vect = vec3d::OY(_overeof + 110.0);
    hit.flags = 0;
    TraceWorldCollision(&hit);
    return hit.isect && hit.skel && hit.polyID >= 0 &&
           (size_t)hit.polyID < hit.skel->polygons.size();
}

int NC_STACK_ypatank::AlignVehicleAI(float dtime, vec3d *pNormal)
{
    constexpr double roofHeight = 50.0;
    const bool offEdge = _settlingOffEdge;
    _settlingOffEdge = false;
    const bool wasAligned = _groundHullAligned && (_status_flg & BACT_STFLAG_LAND);
    const bool settling = wasAligned && _rotation.AxisY().y < 0.99999;
    _groundHullAligned = false;
    const float v5 = getBACT_viewer() ? _viewer_overeof : _overeof;

    ypaworld_arg136 arg136;
    const bool supported = TraceGroundSupport(_position, v5, arg136);

    // Both AI driving paths request a blocking normal for their rollback.
    // Only guard elevated LEGO surfaces, never ordinary terrain or player input.
    const vec3d step = _position - _old_pos;
    if ( pNormal && (_status_flg & BACT_STFLAG_LAND) && step.XZ().length() > 0.001 )
    {
        ypaworld_arg136 previous;
        if ( !supported )
            TraceGroundSupport(_old_pos, v5, previous);
        const auto &floor = supported ? arg136 : previous;
        if ( floor.isect && floor.hitCollisionType == 1 &&
             floor.hitSkelPos.y - floor.isectPos.y > roofHeight )
        {
            float front, rear, width, frontRise, rearRise;
            GetGroundSupportFootprint(&front, &rear, &width, &frontRise, &rearRise);
            for (float z : {front, rear})
            for (float x : {-width, width})
            {
                vec3d offset = _rotation.AxisX() * x + _rotation.AxisZ() * z;
                offset.y = 0;
                if ( offset.dot(step) <= 0.0 )
                    continue;
                ypaworld_arg136 track;
                const bool onSurface = TraceGroundSupport(_position + offset, v5, track);
                if ( !supported || !onSurface || track.isectPos.y - floor.isectPos.y > roofHeight )
                {
                    offset.normalise();
                    *pNormal = offset;
                    return ALIGN_NORMAL;
                }
            }
        }
    }
    if ( !supported )
        return ALIGN_NONE;

    vec3d normal = arg136.skel->GroundNormal(arg136.polyID);

    bool strandedStep = false;
    if ( normal.y < 0.6 )
    {
        // The collision scene can shove a parked tank sideways onto a face it
        // could never climb. Every spot on that face fails this test, so the
        // tank would turn in place forever. Let it leave by level or downhill
        // steps (Y grows downwards: a smaller floor Y is a climb).
        ypaworld_arg136 from;
        const bool stranded = pNormal && !_world->_isNetGame && step.XZ().length() > 0.001 &&
            TraceGroundSupport(_old_pos, v5, from) && from.skel->GroundNormal(from.polyID).y < 0.6;
        if ( !stranded || from.isectPos.y - arg136.isectPos.y > 0.25 * step.XZ().length() )
        {
            if ( pNormal )
                *pNormal = normal;
            return ALIGN_NORMAL;
        }
        strandedStep = true;
    }

    // A short bevel under the centre is not the slope under the whole hull.
    // Retain the centre trace for walls, ledges and missing support.
    GroundSupportSample footprint;
    const double rise = arg136.hitSkelPos.y - arg136.isectPos.y;
    const bool onStructure = !getBACT_inputting() && !_world->_isNetGame &&
        arg136.hitCollisionType == 1 && rise >= -0.1 && rise <= roofHeight &&
        (rise > 0.1 || wasAligned ||
         (_pSector && _pSector->type_id != 0));
    bool fitHull = onStructure && SampleGroundSupport(v5, &footprint, &arg136) &&
                   footprint.cornerHits == 4 && footprint.normal.y >= 0.6;
    if ( fitHull )
    {
        double highest = rise;
        for (const auto &corner : footprint.cornerPoint)
            highest = std::max(highest, arg136.hitSkelPos.y - corner.y);
        // Finish levelling before handing the pose back to visual suspension.
        fitHull = (highest > 0.1 || settling) && highest <= roofHeight;
    }
    if ( fitHull )
        normal = footprint.normal;

    const bool fixedTickGroundPose = ypatank_UseFixedTickGroundPose();
    if ( !fixedTickGroundPose && (_tankFlags & FLAG_TANK_TIP) )
        normal = TankTip(normal);

    vec3d vaxis = _rotation.AxisY() * normal;
    float v46 = vaxis.length();

    if ( v46 > 1e-6f )
    {
        float v57 = clp_acos(normal.dot(_rotation.AxisY()));

        if ( dtime > 0.0f )
        {
            const float poseRotMult = fixedTickGroundPose ? ypatank_FixedTickGroundPoseRotMult() : 2.0f;
            const float v47 = _maxrot * poseRotMult * dtime;
            if ( v57 > v47 )
                v57 = v47;

            if ( !fixedTickGroundPose && fabs(v57) < 0.01 )
                v57 = 0.0;
        }

        vaxis /= v46;
        _rotation *= mat3x3::AxisAngle(vaxis, v57);
    }

    // Update ONLY vertical Y so tilting never drifts X/Z into neighboring units.
    const double floorY = arg136.isectPos.y - v5;
    if ( fitHull || (onStructure && wasAligned && !offEdge) )
    {
        const double targetY = fitHull ? ComputeGroundSupportTargetY(v5, footprint, _rotation) : floorY;
        // A corner can gain or lose an entire facet in a single tick.
        // Keep both transitions continuous, including the last tick of support.
        if (dtime > 0 && (_status_flg & BACT_STFLAG_LAND))
        {
            const double settle = 55.0 * dtime;
            const double climb = std::max(settle, step.XZ().length());
            const double startY = pNormal ? _old_pos.y : _position.y;
            _position.y = startY + std::max(-climb, std::min(settle, targetY - startY));
        }
        else
            _position.y = targetY;
        _groundHullAligned = fitHull || fabs(_position.y - floorY) > 0.01;
    }
    else
    {
        // A track may land on the edge of a narrow structure while the
        // centre ray already sees the floor. Descend in collision-sized
        // steps so the side can slide clear instead of penetrating the wall.
        // A tank leaving a steep face it was shoved onto may hover above it:
        // a full drop there digs the hull into the face and the collision
        // scene shoves it sideways, so it settles the same way.
        if ( dtime > 0 && (_status_flg & BACT_STFLAG_LAND) && !_world->_isNetGame &&
             !getBACT_inputting() && (arg136.hitCollisionType == 1 || strandedStep || offEdge) &&
             (offEdge || floorY - _position.y > 5.0) )
        {
            _position.y = std::min(floorY, _position.y + 100.0 * dtime);
            _settlingOffEdge = _position.y < floorY;
            _groundHullAligned = true;
        }
        else
            _position.y = floorY;
    }

    return ALIGN_DONE;
}

int NC_STACK_ypatank::AlignVehicleUser(float dtime, const vec3d &oldDir)
{
    float v152 = 1.73;
    float v155 = 1.7;
    int v149 = 0;
    int v151 = 0;
    int v148 = 0;

    // The legacy three-probe support triangle changes shape when the signed
    // tank speed changes from forward to reverse. Its centroid is not the
    // vehicle centre, so averaging the three hit heights produces two
    // different vertical positions on the same planar slope. The custom
    // player coast brake makes that sign transition happen from a true stop,
    // exposing the difference as a visible one-frame "step". Keep vanilla
    // placement when the feature is disabled; with brake-time enabled, derive
    // the support height at the tank centre from the same three-hit plane.
    const bool useCenteredBrakeTimeGroundHeight = ypatank_PlayerTankBrakeTimeMs() > 0;
    // With a collision shape the hull sweep already stops the tank at walls.
    // The legacy probe nudges below would move it a second time (a visible
    // jump backwards), so they only apply to tanks without a shape.
    const bool legacyWallNudge = !HasCollisionShape();
    bool haveCenteredGroundHeight = false;
    float centeredGroundHeight = 0.0f;

    bool isViewer = getBACT_viewer();

    int v143 = getBACT_inputting();

    float v5;
    if ( isViewer )
        v5 = _viewer_overeof;
    else
        v5 = _overeof;

    vec3d v133;
    vec3d v123;
    vec3d v122;
    float v156;

    if ( _fly_dir_length < 0.0 )
    {
        v123 = _position + (-_rotation.AxisZ() - _rotation.AxisX()) * _viewer_radius * 0.7071;

        v133 = _position + (_rotation.AxisX() - _rotation.AxisZ()) * _viewer_radius * 0.7071;

        v122 = _position + _rotation.AxisZ() * _viewer_radius;

        v156 = -1.0;
    }
    else
    {
        v123 = _position + (_rotation.AxisZ() - _rotation.AxisX()) * _viewer_radius * 0.7071;

        v133 = _position + (_rotation.AxisZ() + _rotation.AxisX()) * _viewer_radius * 0.7071;

        v122 = _position - _rotation.AxisZ() * _viewer_radius;

        v156 = 1.0;
    }

    v122.y += _viewer_overeof;
    v123.y += _viewer_overeof;
    v133.y += _viewer_overeof;

    ypaworld_arg136 arg136;
    ypaworld_arg136 arg136_1;
    ypaworld_arg136 arg136_2;

    arg136.stPos = _position - vec3d::OY(v152 * _viewer_radius);
    arg136_1.stPos = _position - vec3d::OY(v152 * _viewer_radius);
    arg136_2.stPos = _position - vec3d::OY(v152 * _viewer_radius);

    arg136.vect = (v123 - arg136.stPos) * v155;

    arg136_1.vect = (v133 - arg136_1.stPos) * v155;

    arg136_2.vect = (v122 - arg136_2.stPos) * v155;

    if ( isViewer )
    {
        arg136.flags = 0;
        arg136_1.flags = 0;
        arg136_2.flags = 0;
    }
    else
    {
        arg136.flags = 1;
        arg136_1.flags = 1;
        arg136_2.flags = 1;
    }

    TraceWorldCollision(&arg136);

    if ( arg136.isect )
    {
        vec3d v48 = arg136.skel->GroundNormal(arg136.polyID);

        if ( fabs(v48.y) < 0.6 )
        {
            float v164 = v48.dot(_rotation.AxisZ()) * v156;

            if ( v164 <= 0.0 )
            {
                _thraction = 0;
            }
            else
            {

                if ( _fly_dir_length > 2.333333333333334 )
                {
                    bool playCrashlandSound = ypatank_ShouldPlayCrashlandSound(this, _fly_dir_length, 2.333333333333334f);
                    if ( playCrashlandSound )
                        ypatank_StartSoundOnce(this, 5);

                    if ( v143 )
                    {
                        yw_arg180 arg180;
                        arg180.field_4 = 1.0;
                        arg180.field_8 = arg136.isectPos.x;
                        arg180.field_C = arg136.isectPos.z;
                        arg180.effects_type = 5;

                        _world->ypaworld_func180(&arg180);
                    }
                }

                if ( v164 >= 0.82 )
                {
                    _thraction = 0;
                    _fly_dir_length = 0;
                    if ( legacyWallNudge )
                        _position = _old_pos;
                    return 2;
                }

                if ( legacyWallNudge )
                {
                    _position.x = _old_pos.x - v48.x * 10.0;
                    _position.z = _old_pos.z - v48.z * 10.0;
                }
            }
            return 2;
        }
    }
    else
    {
        if ( !v143 )
            return 2;

        arg136.isectPos = _position + arg136.vect - vec3d::OY(v152 * _viewer_radius);

        v149 = 1;
    }

    TraceWorldCollision(&arg136_1);

    if ( arg136_1.isect )
    {
        vec3d v54 = arg136_1.skel->GroundNormal(arg136_1.polyID);

        if ( fabs(v54.y) < 0.6 )
        {
            float v172 = v54.dot(_rotation.AxisZ()) * v156;

            if ( v172 <= 0.0 )
            {
                _thraction = 0;
            }
            else
            {
                if ( _fly_dir_length > 2.333333333333334 )
                {
                    bool playCrashlandSound = ypatank_ShouldPlayCrashlandSound(this, _fly_dir_length, 2.333333333333334f);
                    if ( playCrashlandSound )
                        ypatank_StartSoundOnce(this, 5);

                    if ( v143 )
                    {
                        yw_arg180 arg180_3;
                        arg180_3.field_8 = arg136_1.isectPos.x;
                        arg180_3.field_C = arg136_1.isectPos.z;
                        arg180_3.effects_type = 5;
                        arg180_3.field_4 = 1.0;

                        _world->ypaworld_func180(&arg180_3);
                    }
                }
                if ( v172 >= 0.82 )
                {
                    _thraction = 0;
                    _fly_dir_length = 0;
                    if ( legacyWallNudge )
                        _position = _old_pos;

                    return 1;
                }

                if ( legacyWallNudge )
                {
                    _position.x = _old_pos.x - v54.x * 10.0;
                    _position.z = _old_pos.z - v54.z * 10.0;
                }
            }
            return 1;
        }
    }
    else
    {
        if ( !v143 )
            return 1;

        arg136_1.isectPos = _position + arg136_1.vect - vec3d::OY(v152 * _viewer_radius);
        v151 = 1;
    }

    TraceWorldCollision(&arg136_2);

    if ( arg136_2.isect )
    {
        if ( fabs(arg136_2.skel->GroundNormal(arg136_2.polyID).y) < 0.6 )
        {
            _thraction = 0;

            if ( _fly_dir_length < -2.333333333333334 )
            {
                bool playCrashlandSound = ypatank_ShouldPlayCrashlandSound(this, _fly_dir_length, 2.333333333333334f);
                if ( playCrashlandSound )
                    ypatank_StartSoundOnce(this, 5);

                if ( v143 )
                {
                    yw_arg180 arg180_1;
                    arg180_1.field_4 = 1.0;
                    arg180_1.field_8 = arg136_2.isectPos.x;
                    arg180_1.field_C = arg136_2.isectPos.z;
                    arg180_1.effects_type = 5;

                    _world->ypaworld_func180(&arg180_1);
                }
            }

            if ( legacyWallNudge )
                _position += _fly_dir * (_fly_dir_length * dtime * 6.0);

            return 3;
        }
    }
    else
    {
        arg136_2.isectPos = _position + arg136_2.vect - vec3d::OY(v152 * _viewer_radius);

        v148 = 1;
    }

    if ( isViewer )
    {
        if ( v156 > 0.0 )
        {
            ypaworld_arg136 arg136_3;
            arg136_3.stPos = _position;
            arg136_3.vect = _rotation.AxisZ() * _viewer_radius;
            arg136_3.flags = 0;

            TraceWorldCollision(&arg136_3);

            if ( arg136_3.isect )
            {
                if ( arg136_3.skel->GroundNormal(arg136_3.polyID).y < 0.6 )
                {
                    if ( _fly_dir_length > 2.333333333333334 )
                    {
                        bool playCrashlandSound = ypatank_ShouldPlayCrashlandSound(this, _fly_dir_length, 2.333333333333334f);
                        if ( playCrashlandSound )
                            ypatank_StartSoundOnce(this, 5);

                        if ( v143 )
                        {
                            yw_arg180 arg180_2;
                            arg180_2.effects_type = 5;
                            arg180_2.field_4 = 1.0;
                            arg180_2.field_8 = arg136_3.isectPos.x;
                            arg180_2.field_C = arg136_3.isectPos.z;

                            _world->ypaworld_func180(&arg180_2);
                        }
                    }

                    _thraction = 0;
                    _fly_dir_length = 0;
                    if ( legacyWallNudge )
                        _position = _old_pos;
                }
            }
        }
    }

    if ( arg136_1.isect && arg136.isect && arg136_2.isect )
    {

        vec3d v124 = arg136_1.isectPos - arg136_2.isectPos;
        vec3d v127 = arg136.isectPos - arg136_2.isectPos;
        vec3d v170 = v127 * v124;

        float v171 = v170.length() * v156;

        if ( fabs(v171) <= 0.0001 )
            v170 = vec3d::OY(1.0);
        else
            v170 /= v171;

        if ( v170.y < -0.1 )
            v170 = -v170;

        if ( useCenteredBrakeTimeGroundHeight && fabs(v170.y) > 0.0001f )
        {
            // Solve the support plane at the tank centre X/Z instead of at
            // the direction-dependent probe triangle centroid. Forward and
            // reverse probe layouts then yield the same Y on a planar slope.
            centeredGroundHeight = arg136_2.isectPos.y -
                                   (v170.x * (_position.x - arg136_2.isectPos.x) +
                                    v170.z * (_position.z - arg136_2.isectPos.z)) / v170.y;
            haveCenteredGroundHeight = std::isfinite(centeredGroundHeight);
        }

        bool fixedTickGroundPose = ypatank_UseFixedTickGroundPose();

        if ( !fixedTickGroundPose && (_tankFlags & FLAG_TANK_TIP) )
            v170 = TankTip(v170);

        float v74 = fabs(_fly_dir_length);

        vec3d vaxis = _rotation.AxisY() * v170;;

        float v163;
        if ( v74 >= 5.0 )
            v163 = 0.007;
        else
            v163 = 0.01;

        float v147 = vaxis.length();
        if ( v147 > 0.0 )
        {
            vaxis /= v147;

            float v166 = clp_acos( v170.dot( _rotation.AxisY() ) );

            float poseRotMult = fixedTickGroundPose ? ypatank_FixedTickGroundPoseRotMult() : 2.0f;
            float maxPoseStep = _maxrot * poseRotMult * dtime;
            // The driver sees this pose directly: slow down on arrival, so
            // the hull settles on the slope instead of stopping dead.
            if ( fixedTickGroundPose )
                v166 *= 1.0f - expf(-4.0f * poseRotMult * dtime);
            if ( v166 > maxPoseStep )
                v166 = maxPoseStep;

            if ( fixedTickGroundPose || fabs(v166) > v163 )
                _rotation *= mat3x3::AxisAngle(vaxis, v166);
        }
    }

    if ( arg136.isect || arg136_1.isect || arg136_2.isect )
    {
        if ( v149 || v151 || v148 )
        {
            float v92 = _viewer_overeof * v155 * 0.8;

            ypaworld_arg136 arg136_4;
            arg136_4.stPos = _position - vec3d::OY(v92);
            arg136_4.vect = vec3d::OY( v92 * 2.0 );

            arg136_4.flags = isViewer == 0;

            TraceWorldCollision(&arg136_4);

            if ( !arg136_4.isect || (arg136_4.isect && arg136_4.skel->GroundNormal(arg136_4.polyID).y < 0.6) )
            {
                vec3d tmp(0.0, 0.0, 0.0);

                _status_flg &= ~BACT_STFLAG_LAND;

                if ( v149 )
                    tmp = _rotation.AxisZ() * v156 - _rotation.AxisX();

                if ( v151 )
                    tmp += _rotation.AxisZ() * v156 + _rotation.AxisX();

                if ( v148 )
                    tmp -= _rotation.AxisZ() * v156;

                _position += tmp * (dtime * 400.0);
                return 0;
            }
            _position.y = arg136_4.isectPos.y - v5;
        }
        else
        {
            if ( haveCenteredGroundHeight )
                _position.y = centeredGroundHeight - v5;
            else
                _position.y = (arg136.isectPos.y + arg136_1.isectPos.y + arg136_2.isectPos.y) * 0.33333334 - v5;
        }
    }
    else
    {
        _status_flg &= ~BACT_STFLAG_LAND;
    }
    return 0;
}

void NC_STACK_ypatank::setTANK_tip(int tip)
{
    if ( tip )
        _tankFlags |= FLAG_TANK_TIP;
    else
        _tankFlags &= ~FLAG_TANK_TIP;
}

int NC_STACK_ypatank::getTANK_tip()
{
    if (_tankFlags & FLAG_TANK_TIP)
        return 1;
    return 0;
}
