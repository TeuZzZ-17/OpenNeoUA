// Tank fire AI, ground support profile and terrain alignment.
#include <inttypes.h>
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include <math.h>
#include <algorithm>
#include <string>
#include "game/yw.h"
#include "game/ypatank.h"
#include "game/yparobo.h"
#include "game/yw_impl.h"
#include "common/log.h"
#include "system/inivals.h"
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

static float ypatank_FixedTickGroundPoseRotMult()
{
    static bool parsed = false;
    static float mult = YPATANK_FIXED_TICK_GROUND_POSE_ROT_MULT_DEFAULT;

    if ( parsed )
        return mult;

    parsed = true;

    std::string value = System::IniConf::GameFixedTickTankGroundPoseMult.Get<std::string>();
    if ( value.empty() || value.find(',') != std::string::npos )
        return mult;

    try
    {
        size_t pos = 0;
        float parsedMult = std::stof(value, &pos);
        if ( value.find_first_not_of(" \t\r\n", pos) != std::string::npos )
            return mult;

        if ( parsedMult < 2.0f )
            parsedMult = 2.0f;
        else if ( parsedMult > 30.0f )
            parsedMult = 30.0f;

        mult = parsedMult;
    }
    catch (...)
    {
    }

    return mult;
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

    arg149.stPos = _position;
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
    if ( v22 && CheckAIFireTriggerArea(*v22, arg, &triggerAreaFire) )
        return triggerAreaFire;

    // Only the primary Weapon uses this window. Keep the existing MGUN
    // fallback and independent AI minigun firing conditions unchanged.
    if ( v22 && !IsPrimaryWeaponElevationAllowed(v34) )
        return 0;

    if ( !_tankExpectTgt && !(v22 && v22->IsArcGrenade()) )
        return 0;

    if ( v22 && v22->IsArcGrenade() )
    {
        const vec3d launchPos = arg->has_launch_pos
                                    ? arg->launch_pos
                                    : _position + _rotation.Transpose().Transform(_fire_pos);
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
            return 0;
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
            return 0;
        if ( fabs(_pSector->height    - arg130.pcell->height) >= 500.0 && fabs(arg130_Pcell->height -   tgt->_pSector->height) >= 500.0 )
            return 0;
        if ( fabs(_pSector->height    - arg130_Pcell->height) >= 500.0 && fabs(_pSector->height    - arg130.pcell->height) >= 500.0 )
            return 0;
        if ( fabs(arg130_Pcell->height -   tgt->_pSector->height) >= 500.0 && fabs(arg130.pcell->height -   tgt->_pSector->height) >= 500.0 )
            return 0;
    }
    return 1;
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
    for (const vec3d &p : points)
    {
        if ( p.y < middle )
            continue;
        front = std::max(front, (float)p.z);
        rear = std::min(rear, (float)p.z);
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

    _groundSupportFrontZ = front;
    _groundSupportRearZ = rear;
    _groundSupportFrontRise = bottom - frontLow;
    _groundSupportRearRise = bottom - rearLow;
    _groundSupportValid = true;
    return true;
}

// Ground under both hull ends. The hull bottom lies on the overeof line, so an
// end sits `rise` above it; only walkable ground counts, walls stay with the
// vanilla collision code. The search starts at most half a hull above the end,
// so a nearby roof can never lift the tank.
bool NC_STACK_ypatank::ProbeGroundSupport(float overeof, GroundSupportProbe *front, GroundSupportProbe *rear)
{
    *front = GroundSupportProbe();
    *rear = GroundSupportProbe();

    if ( !UpdateGroundSupportProfile() )
        return false;

    const float up = std::max(overeof, 0.5f * (_groundSupportFrontZ - _groundSupportRearZ));
    const float down = up + overeof + 100.0f;

    auto probe = [&](float z, float rise, GroundSupportProbe *out)
    {
        const vec3d end = _position + _rotation.AxisY() * (overeof - rise) + _rotation.AxisZ() * z;

        ypaworld_arg136 arg;
        arg.stPos = end - vec3d::OY(up);
        arg.vect = vec3d::OY(up + down);
        arg.flags = 0;

        TraceWorldCollision(&arg);

        if ( !arg.isect || !arg.skel )
            return;

        const vec3d normal = arg.skel->polygons[ arg.polyID ].Normal();
        if ( normal.y < 0.6 )
            return;

        out->hit = true;
        out->point = arg.isectPos;
        out->normal = normal;
    };

    probe(_groundSupportFrontZ, _groundSupportFrontRise, front);
    probe(_groundSupportRearZ, _groundSupportRearRise, rear);
    return front->hit || rear->hit;
}

// Raise needed so that neither hull end is under the ground plane it was
// probed on. Zero on flat ground and on any single plane.
float NC_STACK_ypatank::GroundSupportLift(float overeof, const GroundSupportProbe &front, const GroundSupportProbe &rear) const
{
    float lift = 0.0f;

    auto check = [&](const GroundSupportProbe &probe, float z, float rise)
    {
        if ( !probe.hit || probe.normal.y < 0.6 )
            return;

        const vec3d end = _position + _rotation.AxisY() * (overeof - rise) + _rotation.AxisZ() * z;
        const float groundY = probe.point.y -
                              (probe.normal.x * (end.x - probe.point.x) +
                               probe.normal.z * (end.z - probe.point.z)) / probe.normal.y;

        if ( std::isfinite(groundY) )
            lift = std::max(lift, (float)end.y - groundY);
    };

    check(front, _groundSupportFrontZ, _groundSupportFrontRise);
    check(rear, _groundSupportRearZ, _groundSupportRearRise);

    // Never more than the centre ground ray can still find next frame.
    const float limit = std::min(std::max(overeof, 0.5f * (_groundSupportFrontZ - _groundSupportRearZ)),
                                 overeof + 50.0f);
    return std::min(lift, limit);
}

// Pitch the hull along the chord between the ground under both ends, keeping
// the roll of the centre polygon: the tank starts to tilt when its nose meets a
// slope instead of when its centre does. Same normal on any single plane.
vec3d NC_STACK_ypatank::GroundSupportNormal(const vec3d &normal, const GroundSupportProbe &front, const GroundSupportProbe &rear) const
{
    if ( !front.hit || !rear.hit )
        return normal;

    vec3d chord = front.point - rear.point;
    const float chordLength = chord.length();
    if ( !(chordLength > 1.0f) )
        return normal;
    chord /= chordLength;

    vec3d support = normal - chord * normal.dot(chord);
    const float supportLength = support.length();
    if ( !(supportLength > 0.0001f) )
        return normal;
    support /= supportLength;

    if ( support.y < 0.6 )
        return normal;

    return support;
}

int NC_STACK_ypatank::AlignVehicleAI(float dtime, vec3d *pNormal)
{
    float v5;

    if ( getBACT_viewer() )
        v5 = _viewer_overeof;
    else
        v5 = _overeof;

    ypaworld_arg136 arg136;
    arg136.stPos = _rotation.AxisY() * v5 + _position - vec3d::OY(50.0);
    arg136.vect = vec3d::OY( _overeof + 110.0 );
    arg136.flags = 0;

    TraceWorldCollision(&arg136);

    if ( !arg136.isect )
        return ALIGN_NONE;

    vec3d normal = arg136.skel->polygons[ arg136.polyID ].Normal();

    if ( normal.y < 0.6 )
    {
        if (pNormal)
            *pNormal = normal;
        return ALIGN_NORMAL;
    }

    bool fixedTickGroundPose = ypatank_UseFixedTickGroundPose();

    GroundSupportProbe supportFront, supportRear;
    ProbeGroundSupport(v5, &supportFront, &supportRear);
    normal = GroundSupportNormal(normal, supportFront, supportRear);

    if ( !fixedTickGroundPose && (_tankFlags & FLAG_TANK_TIP) )
        normal = TankTip(normal);

    vec3d vaxis = _rotation.AxisY() * normal;

    float v46 = vaxis.length();

    if ( v46 > 0.0 )
    {
        float v57 = clp_acos( normal.dot( _rotation.AxisY() ) );

        float poseRotMult = fixedTickGroundPose ? ypatank_FixedTickGroundPoseRotMult() : 2.0f;
        float v47 = _maxrot * poseRotMult * dtime;

        if ( v57 > v47 )
            v57 = v47;

        if ( !fixedTickGroundPose )
        {
            if ( fabs(v57) < 0.01 )
                v57 = 0.0;
        }

        vaxis /= v46;

        _rotation *= mat3x3::AxisAngle(vaxis, v57);
    }

    _position = arg136.isectPos - _rotation.AxisY() * v5;
    _position.y -= GroundSupportLift(v5, supportFront, supportRear);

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
        vec3d v48 = arg136.skel->polygons[ arg136.polyID ].Normal();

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
                    _position = _old_pos;
                    return 2;
                }

                _position.x = _old_pos.x - v48.x * 10.0;
                _position.z = _old_pos.z - v48.z * 10.0;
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
        vec3d v54 = arg136_1.skel->polygons[ arg136_1.polyID ].Normal();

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
                    _position = _old_pos;

                    return 1;
                }

                _position.x = _old_pos.x - v54.x * 10.0;
                _position.z = _old_pos.z - v54.z * 10.0;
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
        if ( fabs(arg136_2.skel->polygons[arg136_2.polyID].B) < 0.6 )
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
                if ( arg136_3.skel->polygons[ arg136_3.polyID ].B < 0.6 )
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

            if ( !arg136_4.isect || (arg136_4.isect && arg136_4.skel->polygons[ arg136_4.polyID ].B < 0.6) )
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

        // The three probes sit inside vwr_radius: a longer hull still needs
        // its ends kept above the ground.
        GroundSupportProbe supportFront, supportRear;
        if ( ProbeGroundSupport(v5, &supportFront, &supportRear) )
            _position.y -= GroundSupportLift(v5, supportFront, supportRear);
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
