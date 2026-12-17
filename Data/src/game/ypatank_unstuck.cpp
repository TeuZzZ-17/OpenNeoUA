// NC_STACK_ypatank: smooth unstuck maneuver for ground vehicles (tank and car).
// Never teleports or snaps rotation; drives through normal traction and _maxrot.
#include <algorithm>
#include <cmath>
#include "game/yw.h"
#include "game/ypatank.h"

namespace
{
// Progress check window before triggering unstuck when genuinely blocked.
constexpr int32_t GROUND_STUCK_DETECT_MS = 4000;
// Grace window without obstacle block before resetting the stuck timer.
constexpr int32_t GROUND_STUCK_GRACE_MS = 1000;
// Minimum cooldown after finishing an unstuck maneuver before it can re-trigger.
constexpr int32_t GROUND_STUCK_COOLDOWN_MS = 4000;
// Repeat stuck within this window flips turn side and escalates maneuver duration.
constexpr int32_t GROUND_STUCK_ESCALATE_MS = 15000;
constexpr int GROUND_STUCK_MAX_LEVEL = 3;

// Minimum XZ progress expected inside GROUND_STUCK_DETECT_MS.
constexpr float GROUND_STUCK_MIN_PROGRESS = 24.0f;
constexpr float GROUND_STUCK_RADIUS_MULT = 0.50f;

// Phase 1: short smooth reverse + slight steer to pull hull corners clear.
constexpr int32_t REVERSE_BASE_MS = 650;
constexpr int32_t REVERSE_PER_LEVEL_MS = 200;
constexpr int32_t REVERSE_BLOCKED_EARLY_MS = 450;
constexpr float REVERSE_MIN_PROGRESS = 3.0f;
constexpr float REVERSE_THRUST_FRAC = 0.65f;

// Phase 2: smooth turn toward open escape heading (tangential creep if wedged).
constexpr int32_t TURN_BASE_MS = 800;
constexpr int32_t TURN_PER_LEVEL_MS = 250;
constexpr float TURN_BASE_DEG = 85.0f;
constexpr float TURN_PER_LEVEL_DEG = 25.0f;
constexpr float TURN_CREEP_THRUST = 0.25f;

// Phase 3: smooth forward drive along the escape heading to clear the obstacle.
constexpr int32_t DRIVE_BASE_MS = 1400;
constexpr int32_t DRIVE_PER_LEVEL_MS = 400;
constexpr float DRIVE_CLEAR_DISTANCE = 190.0f;

float ClampRotStep(float delta, float maxStep)
{
    if ( delta > maxStep )
        return maxStep;
    if ( delta < -maxStep )
        return -maxStep;
    return delta;
}
} // namespace

void NC_STACK_ypatank::ResetGroundUnstuck()
{
    _groundUnstuckPhase = GROUND_UNSTUCK_NONE;
    _groundUnstuckTimerOn = false;
    _groundUnstuckStuckMs = 0;
    _groundUnstuckGraceMs = 0;
    _groundUnstuckPhaseMs = 0;
    _groundUnstuckPhaseEndMs = 0;
    _groundUnstuckLevel = 0;
    _groundUnstuckEndTime = -10000;
}

float NC_STACK_ypatank::ChooseGroundUnstuckSide() const
{
    vec2d fwdXZ = _rotation.AxisZ().XZ();
    if ( fwdXZ.normalise() < 1e-4 )
        fwdXZ = vec2d(0.0, 1.0);
    // In UA's rotation convention, RotateY(+angle) turns local +Z toward -X/left or +X/right:
    // keep sign consistent with _rotation.AxisZ().XZ().cross(target) > 0 => positive RotateY.
    vec2d leftXZ(-fwdXZ.y, fwdXZ.x);
    vec2d rightXZ(fwdXZ.y, -fwdXZ.x);

    const float broadRadius = std::max(_radius,
        const_cast<NC_STACK_ypatank *>(this)->GetCollisionBroadRadius());
    const float probeDist = std::max(140.0f, broadRadius * 3.0f);
    auto sideScore = [&](const vec2d &dirXZ) -> float
    {
        float score = 1.0f;
        if ( _world )
        {
            ypaworld_arg136 ray;
            ray.stPos = _position;
            ray.vect = vec3d(dirXZ.x * probeDist, 0.0, dirXZ.y * probeDist);
            ray.flags = 1;
            const_cast<NC_STACK_ypatank *>(this)->TraceWorldCollision(&ray);
            if ( ray.isect && ray.skel && ray.polyID >= 0 &&
                 (size_t)ray.polyID < ray.skel->polygons.size() )
            {
                const vec3d n = ray.skel->GroundNormal(ray.polyID);
                if ( n.y < 0.6 )
                    score *= ray.tVal;
            }

            if ( _pSector )
            {
                for (int dy = -1; dy <= 1; ++dy)
                {
                    for (int dx = -1; dx <= 1; ++dx)
                    {
                        const Common::Point cell = _cellId + Common::Point(dx, dy);
                        if ( !_world->IsGamePlaySector(cell) )
                            continue;
                        for (NC_STACK_ypabact *other : _world->SectorAt(cell).unitsList)
                        {
                            if ( !other || other == this || other->_bact_type == BACT_TYPES_MISSLE ||
                                 other->IsDestroyed() )
                                continue;
                            const vec2d diff = other->_position.XZ() - _position.XZ();
                            const float d = diff.length();
                            if ( d > 1e-3f && d < probeDist && diff.dot(dirXZ) > 0.25 * d )
                                score *= std::max(0.15f, d / probeDist);
                        }
                    }
                }
            }
        }
        return score;
    };

    const float leftScore = sideScore(leftXZ);
    const float rightScore = sideScore(rightXZ);
    if ( std::fabs(leftScore - rightScore) > 0.08f )
        return leftScore > rightScore ? 1.0f : -1.0f;

    if ( _tankCollisionFlag & (COLL_WALL_L | COLL_HILL_L) )
        return -1.0f;
    if ( _tankCollisionFlag & (COLL_WALL_R | COLL_HILL_R) )
        return 1.0f;
    return (_gid & 1) ? 1.0f : -1.0f;
}

bool NC_STACK_ypatank::UpdateGroundUnstuck(int frameTime, bool canTrigger)
{
    if ( frameTime <= 0 )
        return _groundUnstuckPhase != GROUND_UNSTUCK_NONE;

    if ( _groundUnstuckPhase != GROUND_UNSTUCK_NONE )
    {
        _groundUnstuckPhaseMs += frameTime;
        const vec2d posXZ = _position.XZ();
        const float movedFromAnchor = (posXZ - _groundUnstuckAnchor).length();

        if ( _groundUnstuckPhase == GROUND_UNSTUCK_REVERSE )
        {
            const float backedDist = (posXZ - _groundUnstuckPhaseStartPos).length();
            const bool rearBlocked = _groundUnstuckPhaseMs >= REVERSE_BLOCKED_EARLY_MS &&
                                     backedDist < REVERSE_MIN_PROGRESS;
            if ( _groundUnstuckPhaseMs >= _groundUnstuckPhaseEndMs || rearBlocked )
            {
                _groundUnstuckPhase = GROUND_UNSTUCK_TURN;
                _groundUnstuckPhaseMs = 0;
                int32_t turnMs = TURN_BASE_MS + TURN_PER_LEVEL_MS * (_groundUnstuckLevel - 1);
                vec2d fwdXZ = _rotation.AxisZ().XZ();
                if ( fwdXZ.normalise() > 1e-4 && _maxrot > 0.05f && _maxrot < 0.8f )
                {
                    const float dot = std::max(-1.0f, std::min(1.0f, (float)fwdXZ.dot(_groundUnstuckEscapeDir)));
                    const float remAngle = clp_acos(dot);
                    const int32_t neededMs = (int32_t)std::ceil((remAngle / _maxrot) * 1000.0f) + 300;
                    turnMs = std::max(turnMs, std::min(neededMs, 4500));
                }
                _groundUnstuckPhaseEndMs = turnMs;
                _groundUnstuckPhaseStartPos = posXZ;
            }
            return true;
        }

        if ( _groundUnstuckPhase == GROUND_UNSTUCK_TURN )
        {
            vec2d fwdXZ = _rotation.AxisZ().XZ();
            const bool aligned = fwdXZ.normalise() > 1e-4 &&
                                 fwdXZ.dot(_groundUnstuckEscapeDir) > 0.94;
            if ( _groundUnstuckPhaseMs >= _groundUnstuckPhaseEndMs ||
                 (aligned && _groundUnstuckPhaseMs >= 250) )
            {
                _groundUnstuckPhase = GROUND_UNSTUCK_DRIVE;
                _groundUnstuckPhaseMs = 0;
                _groundUnstuckPhaseEndMs = DRIVE_BASE_MS + DRIVE_PER_LEVEL_MS * (_groundUnstuckLevel - 1);
                _groundUnstuckPhaseStartPos = posXZ;
            }
            return true;
        }

        // GROUND_UNSTUCK_DRIVE
        if ( _groundUnstuckPhaseMs >= _groundUnstuckPhaseEndMs ||
             movedFromAnchor >= DRIVE_CLEAR_DISTANCE )
        {
            _groundUnstuckPhase = GROUND_UNSTUCK_NONE;
            _groundUnstuckTimerOn = false;
            _groundUnstuckStuckMs = 0;
            _groundUnstuckGraceMs = 0;
            _groundUnstuckEndTime = _clock;
            return false;
        }
        return true;
    }

    if ( !canTrigger || (_clock - _groundUnstuckEndTime) < GROUND_STUCK_COOLDOWN_MS )
    {
        if ( _groundUnstuckTimerOn )
        {
            _groundUnstuckGraceMs += frameTime;
            if ( _groundUnstuckGraceMs >= GROUND_STUCK_GRACE_MS )
            {
                _groundUnstuckTimerOn = false;
                _groundUnstuckStuckMs = 0;
                _groundUnstuckGraceMs = 0;
            }
        }
        return false;
    }

    _groundUnstuckGraceMs = 0;
    const float broadRadius = std::max(_radius, GetCollisionBroadRadius());
    const float minProgress = std::max(GROUND_STUCK_MIN_PROGRESS, broadRadius * GROUND_STUCK_RADIUS_MULT);
    const vec2d posXZ = _position.XZ();

    if ( !_groundUnstuckTimerOn || (posXZ - _groundUnstuckAnchor).length() >= minProgress )
    {
        _groundUnstuckTimerOn = true;
        _groundUnstuckAnchor = posXZ;
        _groundUnstuckStuckMs = 0;
        return false;
    }

    _groundUnstuckStuckMs += frameTime;
    if ( _groundUnstuckStuckMs < GROUND_STUCK_DETECT_MS )
        return false;

    // Trigger smooth 3-phase unstuck maneuver.
    const bool repeated = _groundUnstuckLevel > 0 &&
                          (_clock - _groundUnstuckEndTime) <= GROUND_STUCK_ESCALATE_MS;
    if ( repeated )
    {
        _groundUnstuckLevel = std::min(_groundUnstuckLevel + 1, GROUND_STUCK_MAX_LEVEL);
        _groundUnstuckSide = -_groundUnstuckSide;
    }
    else
    {
        _groundUnstuckLevel = 1;
        _groundUnstuckSide = ChooseGroundUnstuckSide();
    }

    vec2d fwdXZ = _rotation.AxisZ().XZ();
    if ( fwdXZ.normalise() < 1e-4 )
        fwdXZ = vec2d(0.0, 1.0);
    const float angleRad = _groundUnstuckSide *
        (TURN_BASE_DEG + TURN_PER_LEVEL_DEG * (_groundUnstuckLevel - 1)) * (float)(M_PI / 180.0);
    const float c = cosf(angleRad);
    const float s = sinf(angleRad);
    _groundUnstuckEscapeDir = vec2d(fwdXZ.x * c - fwdXZ.y * s, fwdXZ.x * s + fwdXZ.y * c);
    if ( _groundUnstuckEscapeDir.normalise() < 1e-4 )
        _groundUnstuckEscapeDir = -fwdXZ;

    // Clear any latched vanilla avoidance flags that caused spinning/pinning.
    _tankCollisionFlag = 0;
    _tankCollisionAngle = 0.0f;
    _tankCollisionWay = 0.0f;
    _waitCol_time = 0;
    // Release forward push immediately so reverse traction ramps smoothly from <= 0.
    _thraction = std::min(_thraction, 0.0f);
    _groundUnstuckStuckMs = 0;
    _groundUnstuckPhase = GROUND_UNSTUCK_REVERSE;
    _groundUnstuckPhaseMs = 0;
    _groundUnstuckPhaseEndMs = REVERSE_BASE_MS + REVERSE_PER_LEVEL_MS * (_groundUnstuckLevel - 1);
    _groundUnstuckPhaseStartPos = posXZ;
    return true;
}

void NC_STACK_ypatank::StepGroundUnstuck(float dt)
{
    if ( _groundUnstuckPhase == GROUND_UNSTUCK_NONE || dt <= 0.0f )
        return;

    const float maxTurn = _maxrot * dt;
    const mat3x3 preTurnRot = _rotation;

    if ( _groundUnstuckPhase == GROUND_UNSTUCK_REVERSE )
    {
        // Gently ramp traction backward so there is never an instantaneous velocity snap.
        const float targetTraction = -_force * REVERSE_THRUST_FRAC;
        _thraction = std::max(targetTraction, _thraction - _force * dt * 2.5f);
        _rotation = mat3x3::RotateY(_groundUnstuckSide * maxTurn * 0.35f) * _rotation;
        _status_flg |= BACT_STFLAG_MOVE;
    }
    else if ( _groundUnstuckPhase == GROUND_UNSTUCK_TURN )
    {
        // Smoothly steer toward the chosen open escape direction.
        vec2d fwdXZ = _rotation.AxisZ().XZ();
        float yawDelta = 0.0f;
        if ( fwdXZ.normalise() > 1e-4 )
        {
            const float dot = std::max(-1.0f, std::min(1.0f, (float)fwdXZ.dot(_groundUnstuckEscapeDir)));
            yawDelta = clp_acos(dot);
            if ( fwdXZ.cross(_groundUnstuckEscapeDir) < 0.0 )
                yawDelta = -yawDelta;
        }
        const float rotStep = ClampRotStep(yawDelta, maxTurn);
        if ( std::fabs(rotStep) > 1e-4f )
            _rotation = mat3x3::RotateY(rotStep) * _rotation;

        // Ease residual reverse speed into a gentle forward creep once turning away.
        const float targetTraction = (std::fabs(yawDelta) < 0.8f) ? (_force * TURN_CREEP_THRUST) : 0.0f;
        if ( _thraction < targetTraction )
            _thraction = std::min(targetTraction, _thraction + _force * dt * 1.4f);
        else if ( _thraction > targetTraction )
            _thraction = std::max(targetTraction, _thraction - _force * dt * 1.4f);

        if ( std::fabs(_fly_dir_length) > 0.1f || targetTraction > 0.0f )
            _status_flg |= BACT_STFLAG_MOVE;
        else
            _status_flg &= ~BACT_STFLAG_MOVE;
    }
    else // GROUND_UNSTUCK_DRIVE
    {
        vec2d fwdXZ = _rotation.AxisZ().XZ();
        if ( fwdXZ.normalise() > 1e-4 )
        {
            const float dot = std::max(-1.0f, std::min(1.0f, (float)fwdXZ.dot(_groundUnstuckEscapeDir)));
            float yawDelta = clp_acos(dot);
            if ( fwdXZ.cross(_groundUnstuckEscapeDir) < 0.0 )
                yawDelta = -yawDelta;
            const float rotStep = ClampRotStep(yawDelta, maxTurn);
            if ( std::fabs(rotStep) > 0.02f )
                _rotation = mat3x3::RotateY(rotStep) * _rotation;
        }
        _thraction = std::min(_force, _thraction + _force * dt * 0.9f);
        _status_flg |= BACT_STFLAG_MOVE;
    }

    // Sweep the rotation change before Move() so turning in a tight corner cannot
    // penetrate side walls and trigger a sudden depenetration jump.
    ResolveShapeMovement(_position, preTurnRot);

    _old_pos = _position;
    if ( (_status_flg & BACT_STFLAG_MOVE) || std::fabs(_fly_dir_length) > 0.05f )
    {
        move_msg arg74;
        arg74.flag = 0;
        arg74.field_0 = dt;
        Move(&arg74);
    }

    // Keep ground support alignment active during unstuck, backing off cleanly if a steep slope is met.
    vec3d alignNorm;
    const int alignRes = AlignVehicleAI(dt, &alignNorm);
    if ( alignRes == ALIGN_NONE )
    {
        _status_flg &= ~BACT_STFLAG_LAND;
    }
    else if ( alignRes == ALIGN_NORMAL )
    {
        // Reverse and turning phases can also carry the hull over a roof edge.
        _position = _old_pos;
        _fly_dir_length = 0.0f;
        _thraction = 0.0f;
        _status_flg &= ~BACT_STFLAG_MOVE;
        // Abort forward drive against a cliff and end this leg so the next cycle can flip sides.
        _groundUnstuckPhaseEndMs = _groundUnstuckPhaseMs;
    }
}
