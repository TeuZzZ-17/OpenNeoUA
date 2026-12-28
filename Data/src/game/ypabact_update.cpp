// Per-frame unit update and rendering.
#include "game/ypabact_internal.h"
#include "world/horizon.h"
#include "system/gametime.h"
#include "game/ypabact_parts.h"

bool ypabact_IsMainVPBase(NC_STACK_ypabact *bact, NC_STACK_base *base)
{
    if ( bact->_bact_type == BACT_TYPES_MISSLE )
        return base == bact->_vp_normal || base == bact->_vp_fire || base == bact->_vp_wait;

    return base == bact->_vp_normal || base == bact->_vp_fire || base == bact->_vp_wait || base == bact->_vp_genesis ||
           (bact->_spawn_visual.vp && base == bact->_spawn_visual.vp->Bas);
}

bool ypabact_IsTintableVisualBase(NC_STACK_ypabact *bact, NC_STACK_base *base)
{
    return base == bact->_vp_normal || base == bact->_vp_fire || base == bact->_vp_wait ||
           base == bact->_vp_dead || base == bact->_vp_megadeth || base == bact->_vp_genesis ||
           (bact->_spawn_visual.vp && base == bact->_spawn_visual.vp->Bas);
}

mat3x3 NC_STACK_ypabact::GetGroundVisualRotation() const
{
    if ( !_groundVisualPoseActive )
        return _rotation;

    vec3d vaxis = _rotation.AxisY() * _groundVisualUp;
    const float len = vaxis.length();
    if ( len > 1e-6f )
    {
        const float angle = clp_acos(_groundVisualUp.dot(_rotation.AxisY()));
        if ( angle > 1e-5f )
            return _rotation * mat3x3::AxisAngle(vaxis / len, angle);
    }
    return _rotation;
}

bool NC_STACK_ypabact::IsUnitBodyMotionActive() const
{
    // Waiting is the wait model, or IDLE once on the ground. A unit turns IDLE
    // before it touches down, so it keeps moving all the way there.
    const bool waiting = _vp_active == 6 ||
        (_status == BACT_STATUS_IDLE && (_status_flg & BACT_STFLAG_LAND));

    return (_status == BACT_STATUS_NORMAL || _status == BACT_STATUS_IDLE) && !waiting &&
           !_isUnitGunChild && !_isDummy &&
           _bact_type != BACT_TYPES_ROBO && _bact_type != BACT_TYPES_MISSLE &&
           _bact_type != BACT_TYPES_GUN;
}

// World -> local rotation with the given up axis and no heading of its own.
static mat3x3 ypabact_TiltOnly(const vec3d &up)
{
    if ( up.y < -0.999999 )
        return mat3x3(1.0, 0.0, 0.0, 0.0, -1.0, 0.0, 0.0, 0.0, -1.0);

    const double k = 1.0 / (1.0 + up.y);
    return mat3x3(1.0 - up.x * up.x * k, -up.x, -up.x * up.z * k,
                  up.x, up.y, up.z,
                  -up.x * up.z * k, -up.z, 1.0 - up.z * up.z * k);
}

static double ypabact_Heading(const mat3x3 &rotation)
{
    const mat3x3 yaw = rotation * ypabact_TiltOnly(rotation.AxisY()).Transpose();
    return std::atan2(yaw.m02, yaw.m00);
}

void NC_STACK_ypabact::UpdateUnitBodyMotion(int frameTime)
{
    // A wreck tumbles with its vanilla rotation: carry the pose over as an offset.
    if ( _status == BACT_STATUS_DEAD && _unitTwistMode == BodyTwist::HEADING )
    {
        _unitBodyTwist -= ypabact_Heading(_rotation);
        _unitTwistMode = BodyTwist::OFFSET;
    }

    // A save written while this unit was being squashed still holds the bad
    // matrix: stand it up again, keeping its heading if it is still readable.
    // The negated test also catches NaN.
    const auto damaged = [](const vec3d &axis) { return !(std::fabs(axis.square() - 1.0) <= 0.01); };
    if ( _unitTwistStrength > 0.0f &&
         (damaged(_rotation.AxisX()) || damaged(_rotation.AxisY()) || damaged(_rotation.AxisZ())) )
    {
        const double heading = std::atan2(-_rotation.m20, _rotation.m22);
        _rotation = mat3x3::RotateY(std::isfinite(heading) ? heading : 0.0);
    }

    // Stopping only freezes the pose: angle and bob phase are never cleared here,
    // so the body neither snaps back nor jumps when it moves again.
    if ( frameTime <= 0 || !IsUnitBodyMotionActive() )
        return;

    if ( _unitTwistStrength > 0.0f && std::isfinite(_maxrot) && _maxrot > 0.0f )
    {
        if ( _unitTwistMode != BodyTwist::HEADING )
        {
            // Start from the pose on screen, then stop following the heading.
            _unitBodyTwist += ypabact_Heading(_rotation);
            _unitTwistMode = BodyTwist::HEADING;
        }
        _unitBodyTwist = std::fmod(_unitBodyTwist +
            _maxrot * static_cast<double>(_unitTwistStrength) * (frameTime * 0.001), C_2PI);
    }

    if ( _unitFluxStrength > 0.0f )
        _unitFluxPhase = (_unitFluxPhase + frameTime % 6000) % 6000;
}

float NC_STACK_ypabact::GetUnitBodyFluxOffset() const
{
    if ( _unitFluxStrength <= 0.0f )
        return 0.0f;

    // Game Y increases downwards. The body only rises above the pose it is driven from.
    return -12.5f * _unitFluxStrength * (1.0f - std::cos(_unitFluxPhase * C_PI / 3000.0));
}

mat3x3 NC_STACK_ypabact::ApplyBodyTwist(const mat3x3 &basis) const
{
    if ( _unitTwistMode == BodyTwist::HEADING )
        return mat3x3::RotateY(_unitBodyTwist) * ypabact_TiltOnly(basis.AxisY());
    if ( _unitTwistMode == BodyTwist::OFFSET )
        return mat3x3::RotateY(_unitBodyTwist) * basis;
    return basis;
}

mat3x3 NC_STACK_ypabact::GetBodyRotation() const
{
    return ApplyBodyTwist(_rotation);
}

double NC_STACK_ypabact::GetUnitBodyHeading() const
{
    return ypabact_Heading(GetBodyRotation());
}

void NC_STACK_ypabact::Update(update_msg *arg)
{
    // Use an actor-local copy. Squad members must still receive world time;
    // their own update decides whether they belong to the player's action.
    update_msg *worldUpdate=arg;
    update_msg actorUpdate;
    TInputState actorInput;
    const int frameTime=GetDebugFrameTime(arg->frameTime);
    if(frameTime!=arg->frameTime)
    {
        _debugVisualTimeOffset+=frameTime-arg->frameTime;
        actorUpdate=*arg;actorUpdate.frameTime=frameTime;
        actorUpdate.gTime=_clock+frameTime;
        if(arg->inpt)
        {
            actorInput=*arg->inpt;actorInput.Period=frameTime;
            actorUpdate.inpt=&actorInput;
        }
        arg=&actorUpdate;
    }
    const bool debugRealtime=UsesDebugRealtime();
    for(auto *carrier:{&_soundcarrier,&_mgun_soundcarrier,&_laser_soundcarrier,
        &_laser_launch_soundcarrier,&_laser_hit_soundcarrier,
        &_mimic_soundcarrier,&_debuff_soundcarrier,
        &_player_launch_shake_carrier,&_mgun_recoil_shake_carrier})
        carrier->DebugRealtime=debugRealtime;
    ClearPlayerSprintPitchExtra();

    if ( _kidRef.IsListType(World::BLIST_CACHE) ) // Do not update units in dead list
        return;

    // Drop existing enemy locks before any class-specific AI can fire.
    // Projectiles already in flight and direct player control keep their behavior.
    if ( !(_oflags & BACT_OFLAG_USERINPT) && _bact_type != BACT_TYPES_MISSLE )
    {
        for ( int priority = 0; priority < 2; ++priority )
        {
            const int type = priority == 0 ? _primTtype : _secndTtype;
            NC_STACK_ypabact *target = priority == 0 ? _primT.pbact : _secndT.pbact;
            if ( type == BACT_TGT_TYPE_UNIT && target && target->_owner != _owner &&
                 target->IsIgnoredByAI() )
            {
                setTarget_msg clearTarget;
                clearTarget.tgt_type = BACT_TGT_TYPE_NONE;
                clearTarget.priority = priority;
                SetTarget(&clearTarget);
            }
        }
    }

    // Alternative View is transient player state. Any loss of its real runtime
    // prerequisites clears it immediately rather than leaving a dangling view.
    if ( _alternativeViewActive && !IsAlternativeViewAvailable() )
        ResetAlternativeView();

    // DEATH1 is permanent for this instance. A lethal event can occur while a
    // class-specific NORMAL/IDLE update is already on the stack; never let the
    // remainder of that old branch keep the logical corpse in a live status.
    if ( _status_flg & BACT_STFLAG_DEATH1 )
        _status = BACT_STATUS_DEAD;

    CrashDiag::ScopedActiveBact diagnosticBact(this, _gid, _bact_type, _owner,
                                                _status, _status_flg, _energy, _vehicleID,
                                                _position.x, _position.y, _position.z);

    static TF::TForm3D bact_cam;
    TF::Engine.SetViewPoint(&bact_cam);

    yw_130arg sect_info;
    sect_info.pos_x = _position.x;
    sect_info.pos_z = _position.z;

    if ( !_world->GetSectorInfo(&sect_info) )
    {
        FixBeyondTheWorld();

        sect_info.pos_x = _position.x;
        sect_info.pos_z = _position.z;

        _world->GetSectorInfo(&sect_info);
    }

    cellArea *oldcell = _pSector;

    _cellId = sect_info.CellId;


    _pSector = sect_info.pcell;

    if ( IsInvulnerableToDamage() && _energy <= 0 )
        _energy = _energy_max > 0 ? _energy_max : 1;

    if ( oldcell != sect_info.pcell ) // If cell changed
    {
        _cellRef.Detach();  //Remove unit from old cell
        _cellRef = _pSector->unitsList.push_back(this);  // Add unit to new cell
    }

    // Test if bact fall through sector
    if ( _pSector->height + 1000.0 < _position.y )
        FixSectorFall();

    NC_STACK_ypabact *roboHost = _world->getYW_userHostStation();

    if ( _pSector->PurposeType == cellArea::PT_GATEOPENED && _bact_type == BACT_TYPES_ROBO && this == roboHost )
        (static_cast<NC_STACK_yparobo *>(roboHost))->ypabact_func65__sub0();

    if ( !(_status_flg & BACT_STFLAG_DEATH1) && _energy <= 0 && _bact_type != BACT_TYPES_MISSLE )
    {
        Die();

        if ( !IsDestroyed() )
        {
            setState_msg v38;
            v38.setFlags = 0;
            v38.unsetFlags = 0;
            v38.newStatus = BACT_STATUS_IDLE;

            SetState(&v38);
        }

        _status = BACT_STATUS_DEAD;
        _status_flg &= ~BACT_STFLAG_LAND;
    }

    _clock += arg->frameTime;
    ypabact_UpdateSpawnAtDeathProtection(this);

    // Keep vanilla heli landing physics exact, but gently consume the visual
    // difference left by its final ground-position correction.
    if ( (_isUnitGunChild || _isDummy) && _parent && _parent != this )
    {
        _heliLandingVisualOffsetY = _parent->_heliLandingVisualOffsetY;
        if ( _parent->IsGroundUnit() )
            _groundVisualOffsetY = _parent->_groundVisualOffsetY;
    }
    else if ( _bact_type == BACT_TYPES_BACT && _heliLandingVisualOffsetY != 0.0f )
    {
        _heliLandingVisualOffsetY *= expf(-arg->frameTime / 60.0f);

        if ( fabs(_heliLandingVisualOffsetY) < 0.05f )
            _heliLandingVisualOffsetY = 0.0f;
    }

    const vec3d genesisStartPosition = _position;
    if ( _status == BACT_STATUS_CREATE )
        ResolveShapeMovement(_position, _rotation);
    const vec3d shapeOldPosition = _position;
    const mat3x3 shapeOldRotation = _rotation;
    UpdateActiveDebuff(arg);
    UpdateActiveBuff(arg);
    UpdateDamageFX(arg);
    UpdateParticleFX(arg);
    UpdateCarrierSpawn(arg);
    UpdateRadialShot(arg);
    UpdateOrbiters(arg);
    UpdateArtilleryShell(arg);
    ResolveGenesisCompoundOverlap(arg->frameTime);
    UpdateKamikaze(arg);
    AI_layer1(arg);
    UpdateProgressiveWeaponFireRate(arg);

    // Collision damage or a Host Station death cascade may call Die() from
    // inside AI_layer1. Some legacy vehicle paths then write NORMAL/IDLE before
    // returning, so restore the death invariant before the shared update ends.
    if ( _status_flg & BACT_STFLAG_DEATH1 )
        _status = BACT_STATUS_DEAD;

    UpdateEnergyStatusFX(arg);
    UpdateLaser(arg); // OpenNeoUA custom: process this frame's laser fire request (must run after AI_layer1 firing)
    UpdateConfiguredPush(arg);
    UpdateRecoilPush(arg);
    UpdateUnitBodyMotion(arg->frameTime);
    SyncActiveCollisionShape();
    ResolveShapeMovement(shapeOldPosition, shapeOldRotation, arg->frameTime);
    if (_status == BACT_STATUS_CREATE &&
        (!_genesisGroundChecked || _position != genesisStartPosition))
        PlaceGenesisAboveTerrain();
    UpdateKamikaze(arg, &shapeOldPosition);
    UpdateUnitGuns(arg);
    UpdateAutoOvereof(arg->frameTime);
    UpdateGenesisHostExit();

    for( NC_STACK_ypamissile *misl : Utils::IterateListCopy<NC_STACK_ypamissile *>(_missiles_list))
        misl->Update(worldUpdate);

    sub_481F94(this);

    UpdateGroundVisualPose(arg->frameTime * 0.001f);

    if ( _oflags & BACT_OFLAG_VIEWER )
    {
        if ( IsCockpitCameraActive() )
            bact_cam.Pos = GetCockpitCameraViewPosition();
        else if ( _oflags & BACT_OFLAG_EXTRAVIEW )
            bact_cam.Pos = _position + _rotation.Transpose().Transform(_viewer_position);
        else
            bact_cam.Pos = _position;

        if ( _bact_type == BACT_TYPES_BACT )
            bact_cam.Pos.y += _heliLandingVisualOffsetY;

        if ( IsAlternativeViewActive() )
            bact_cam.SclRot = GetAlternativeViewRotation();
        else if ( _oflags & BACT_OFLAG_EXTRAVIEW )
            bact_cam.SclRot = _viewer_rotation;
        else
            bact_cam.SclRot = _rotation;

        GFX::Engine.matrixAspectCorrection(bact_cam.SclRot, false);
    }

    _tForm.Pos = GetBodyPosition();
    // Carrier Genesis: a mounted gun collides on its real mount point but is drawn
    // on the carrier's scaled one, so it grows together with the carrier.
    if ( _isUnitGunChild && _parent && _parent != this &&
         _parent->_status == BACT_STATUS_CREATE && (_status_flg & BACT_STFLAG_SCALE) )
        _tForm.Pos = _parent->_position + (_tForm.Pos - _parent->_position) * _scale.x;
    if ( _heliLandingVisualOffsetY != 0.0f )
        _tForm.Pos.y += _heliLandingVisualOffsetY;
    if ( _groundVisualOffsetY != 0.0f )
        _tForm.Pos.y += _groundVisualOffsetY;

    const mat3x3 renderRot = (IsGroundUnit() && _groundVisualPoseActive)
        ? GetGroundVisualRotation() : GetConfiguredAirPushVisualRotation();
    _tForm.SclRot = ApplyBodyTwist(renderRot).Transpose();
    if ( _status_flg & BACT_STFLAG_SCALE )
        _tForm.SclRot *= mat3x3::Scale( _scale );

    int numbid = arg->units_count;

    arg->units_count = 0;

    /**
     * Because missiles can cause 'ModifyEnergy' and 'Die' methods of upper bact
     * in hierarchy Update->Update - it can remove all bacts from list in
     * iteration. So we just needs to get safe copy of list for modify without
     * worry of lists modify.
     **/
    for ( NC_STACK_ypabact *bnod : _world->SnapshotBacts(_kidList) )
    {
        bnod->Update(worldUpdate);

        arg->units_count++;
    }

    arg->units_count = numbid;

    _soundcarrier.Position = _position;

    if ( _oflags & BACT_OFLAG_VIEWER )
        _soundcarrier.Position += _rotation.AxisY() * 400.0;

    _soundcarrier.Vector = _fly_dir * _fly_dir_length;

    ypabact_ApplyDamagedSoundPitch(this);
    if ( _world && !_soundcarrier.Sounds.empty() && _soundcarrier.Sounds[0].PSample )
    {
        const float sprintPitchScale = _world->GetPlayerSprintPitchScale(this);
        if ( sprintPitchScale > 0.0f )
        {
            TSoundSource &sound = _soundcarrier.Sounds[0];
            const int sampleRate = sound.PSample->SampleRate;
            const int vanillaPitch = sound.Pitch;
            const int vanillaRate = sampleRate + vanillaPitch;
            const int legacyMaxRate = sampleRate > 44100 ? 192000 : 44100;
            const int audibleVanillaRate = std::max(2000, std::min(vanillaRate, legacyMaxRate));

            // Preserve the existing curve for loops that are naturally below
            // the legacy playback ceiling. Loops already saturated at 44.1 kHz
            // receive only sampleRate * sprintScale of extra headroom. This
            // prevents Fox/Wasp-style loops from jumping to an excessively high
            // pitch while keeping the smooth Weasel/Hornet response unchanged.
            const float desiredRate = audibleVanillaRate * (1.0f + sprintPitchScale);
            const float sprintRateCeiling = legacyMaxRate + sampleRate * sprintPitchScale;
            const int sprintRate = (int)floorf(std::min(desiredRate, sprintRateCeiling) + 0.5f);

            sound.Pitch = sprintRate - sampleRate;
            _playerSprintPitchExtra = sound.Pitch - vanillaPitch;
            sound.AllowExtendedRate = sprintRate > legacyMaxRate;
        }
    }
    UpdateSpawnStateSound();
    UpdateSpawnStateParticles();
    BeforeSoundCarrierUpdate();

    // OpenNeoUA invisible: a still-cloaked stealth unit emits no loop/idle/engine/ambient
    // or status sounds. Keep the carrier hard-stopped instead of updating it; once the
    // unit reveals (after its first attack) the normal sound update resumes.
    if ( IsInvisibleUnrevealed() )
    {
        SFXEngine::SFXe.StopCarrier(&_soundcarrier);
        SFXEngine::SFXe.StopCarrier(&_mgun_soundcarrier);
    }
    else
    {
        SFXEngine::SFXe.UpdateSoundCarrier(&_soundcarrier);
        if ( !_mgun_soundcarrier.Sounds.empty() )
        {
            _mgun_soundcarrier.Position = _soundcarrier.Position;
            _mgun_soundcarrier.Vector = _soundcarrier.Vector;
            SFXEngine::SFXe.UpdateSoundCarrier(&_mgun_soundcarrier);
        }
        if ( _vehicle_fire_vp_end_time > 0 && _clock >= _vehicle_fire_vp_end_time &&
             !(_status_flg & BACT_STFLAG_FIRE) && _vp_active == 7 &&
             (_status == BACT_STATUS_NORMAL || _status == BACT_STATUS_IDLE) )
        {
            // IDLE starts the landing procedure before an air vehicle is
            // physically on the ground.  When a timed Vehicle fire VP expires in
            // that window, keep the animated NORMAL pose until LAND is real;
            // otherwise helicopters can descend with their WAIT rotor stopped.
            const bool useWaitVP =
                _status == BACT_STATUS_IDLE &&
                (!ypabact_IsAirVehicle(this) ||
                 !getBACT_landingOnWait() ||
                 (_status_flg & BACT_STFLAG_LAND));

            _vp_active = useWaitVP ? 6 : 1;
            SetVP(useWaitVP ? _vp_wait : _vp_normal);
            _vehicle_fire_vp_end_time = 0;
        }
        ypabact_UpdateStatusSoundCarrier(this, &_debuff_soundcarrier);
        ypabact_UpdateStatusSoundCarrier(this, &_player_launch_shake_carrier);
        ypabact_UpdateStatusSoundCarrier(this, &_mgun_recoil_shake_carrier);
        ypabact_UpdateStatusSoundCarrier(this, &_laser_launch_soundcarrier);
    }

    ypabact_UpdateMimicSoundCarrier(this);
}

bool ypabact_GetRandomFXSpawnCount(int configuredMin, int configuredMax, int &spawnCount)
{
    int countMin = std::max(0, std::min(configuredMin, 32));
    int countMax = std::max(0, std::min(configuredMax, 32));

    if ( countMin <= 0 || countMax <= 0 )
        return false;

    if ( countMax < countMin )
        std::swap(countMin, countMax);

    spawnCount = World::RandomIntRangeInclusive(countMin, countMax);
    return spawnCount > 0;
}

static void ypabact_ApplyMountedParentVisualPose(NC_STACK_ypabact *bact, TF::TForm3D &tform)
{
    if ( !bact || (!bact->_isUnitGunChild && !bact->_isDummy) ||
         !bact->_parent || bact->_parent == bact )
        return;

    NC_STACK_ypabact *parent = bact->_parent;
    const float selfOffsetY = bact->_heliLandingVisualOffsetY + bact->_groundVisualOffsetY;
    vec3d unoffsetPos = tform.Pos;
    unoffsetPos.y -= selfOffsetY;

    vec3d parentVisualShift(0.0, parent->_heliLandingVisualOffsetY + parent->_groundVisualOffsetY, 0.0);
    if ( ypabact_ShouldRenderRecoilVisualOffset(parent) )
    {
        vec3d parentRecoilOffset;
        ypabact_EvaluateRecoilVisual(parent, &parentRecoilOffset, nullptr);
        parentVisualShift += parentRecoilOffset;
    }

    const bool hasGroundRot = parent->IsGroundUnit() && parent->_groundVisualPoseActive;
    const float parentRecoilPitch = ypabact_GetRecoilVisualPitch(parent);
    const bool hasParentRotBasis =
        parent->_rotation.AxisX().length() > 1e-6 &&
        parent->_rotation.AxisY().length() > 1e-6 &&
        parent->_rotation.AxisZ().length() > 1e-6;

    if ( !hasParentRotBasis || (!hasGroundRot && parentRecoilPitch == 0.0f) )
    {
        tform.Pos = unoffsetPos + parentVisualShift;
        return;
    }

    // The mount already sits on the twisted body: only the drawn-only poses remain.
    mat3x3 parentVisRotT = parent->ApplyBodyTwist(hasGroundRot ? parent->GetGroundVisualRotation()
                                                              : parent->_rotation).Transpose();
    if ( parentRecoilPitch != 0.0f )
        parentVisRotT *= mat3x3::RotateX(parentRecoilPitch);

    mat3x3 parentDelta = parentVisRotT;
    parentDelta *= parent->GetBodyRotation();

    const vec3d parentPivot = parent->GetBodyPosition();
    tform.Pos = parentPivot + parentVisualShift + parentDelta.Transform(unoffsetPos - parentPivot);

    mat3x3 combined = parentDelta;
    combined *= tform.SclRot;
    tform.SclRot = combined;
}

void NC_STACK_ypabact::Render(baseRender_msg *arg)
{
    // OpenNeoUA invisible: a still-cloaked stealth unit is never drawn in the 3D world.
    // Physics/control/collision keep running elsewhere; only the visual body is skipped.
    if ( IsInvisibleUnrevealed() )
        return;

    // Nothing is drawn beyond the visible horizon or outside the camera frustum
    // (performance): gameplay/combat/AI/physics keep running elsewhere, only the visual
    // body is skipped (except sun-shadow casters within gfx.shadow_distance).
    bool frustumShadowOnly = false;
    if ( _world )
    {
        TF::TForm3D *view = TF::Engine.GetViewPoint();
        if ( view )
        {
            const vec3d relative = _position - view->CalcPos;
            const vec3d viewPos = view->CalcSclRot.Transform(relative);
            const float distance = (float)viewPos.length();
            const bool horizon = (arg->flags & GFX::RFLAGS_ALPHA_FOG) != 0;
            if ( !horizon && distance - _radius > _world->GetEffectDrawDistance() )
                return;

            if ( this != _world->_viewerBact && !(_oflags & BACT_OFLAG_VIEWER) )
            {
                const float maxScale = (float)std::max(1.0, std::max(_vp_scale.x, std::max(_vp_scale.y, _vp_scale.z)));
                float cullRadius = std::max(std::max(_radius, 1.0f) * maxScale * 1.6f, 120.0f);
                if ( _bact_type == BACT_TYPES_ROBO )
                    cullRadius = std::max(cullRadius, 450.0f);
                // The model itself can reach far beyond the collision radius.
                auto *shown = (_spawn_visual.vp && HasSpawningChild()) ? _spawn_visual.vp.get() : _current_vp.get();
                if ( shown && shown->Bas )
                    cullRadius = std::max(cullRadius, shown->Bas->GetVisualReach() * maxScale);
                if ( horizon && World::HorizonDistance(relative, distance, arg->flags) - cullRadius > _world->GetEffectDrawDistance() )
                    return;
                if ( !GFX::Engine.IsViewSphereVisible(viewPos, cullRadius) )
                {
                    const float shadowDist = (float)System::IniConf::GfxShadowDistance.Get<int32_t>();
                    if ( shadowDist <= 0.0f || World::HorizonDistance(relative, distance, arg->flags) - cullRadius > shadowDist )
                        return;
                    frustumShadowOnly = true;
                }
            }
        }
    }

    auto *worldRender=arg;
    auto actorRender=*arg;
    actorRender.debugPlayerParticles=IsPlayerTimeOwner();
    actorRender.globTime+=_debugVisualTimeOffset;
    if(UsesDebugRealtime())
    {
        actorRender.frameTime=GetDebugFrameTime(arg->frameTime);
    }
    arg=&actorRender;

    // OpenNeoUA Black Sect unit tint: owner-5 combat units use the configured render-only
    // tint. It deliberately overrides per-prototype vp_tint without mutating actor or
    // prototype state. Host Stations and projectiles remain untouched.
    World::TVisualTint effectiveTint =
        World::BlackSectTint::IsTintedUnit(this) ? World::BlackSectTint::Tint() : _vp_tint;

    // OpenNeoUA debuff target tint: RGB is an absolute target hue, so an active
    // debuff deliberately overrides any previous authored/Black-Sect hue instead of
    // multiplying into it. Alpha still composes multiplicatively. Prototype and
    // _vp_tint state remain untouched, so expiration restores the exact prior look.
    if ( _active_debuff.active )
        effectiveTint.ApplyTarget(_active_debuff.target_tint);

    // OpenNeoUA Orbiter fade-in (render-only, 1 = unchanged for every other unit).
    effectiveTint.a *= GetRenderFadeAlpha();

    auto shouldApplyVPScale = [this](NC_STACK_base *base)
    {
        if ( _vp_scale.x == 1.0 && _vp_scale.y == 1.0 && _vp_scale.z == 1.0 )
            return false;

        return ypabact_IsTintableVisualBase(this, base);
    };

    // OpenNeoUA custom visual tint: all authored visual-state bodies are eligible
    // (normal/fire/wait/dead/megadeth/genesis/spawn), independently from scale/spin rules.
    // RGB is rendered as a target hue while preserving source intensity; alpha remains
    // multiplicative. effectiveTint already includes Black Sect/mimic/debuff composition.
    auto shouldApplyVPTint = [this, &effectiveTint](NC_STACK_base *base)
    {
        if ( effectiveTint.IsNeutral() )
            return false;

        return ypabact_IsTintableVisualBase(this, base);
    };

    auto tintToGL = [](const World::TVisualTint &tint) -> GFX::TColorF
    {
        return GFX::TColorF(tint.r, tint.g, tint.b, tint.a);
    };

    auto applyRenderControls = [&](NC_STACK_base *base)
    {
        const bool mainBase = ypabact_IsMainVPBase(this, base);
        const bool tintBase = ypabact_IsTintableVisualBase(this, base);
        const bool applyTint = shouldApplyVPTint(base);
        const bool missileMain = _bact_type == BACT_TYPES_MISSLE && mainBase;

        if ( applyTint )
            arg->tint = tintToGL(effectiveTint);
        else
            arg->tint = GFX::TColorF(1.0, 1.0, 1.0, 1.0);
        arg->colorizeTint = applyTint && effectiveTint.ColorizesRGB();

        // Render-only Buff glow.
        // It brightens the existing model tint without adding world lights or
        // mutating authored materials. Zero intensity preserves the old path.
        auto applyGlow = [&](float intensity, const World::TVisualTint &tint,
                             float pulseSeconds)
        {
            if ( intensity <= 0.0f )
                return;

            float pulse = 1.0f;
            if ( pulseSeconds > 0.0f )
            {
                const double periodMs = (double)pulseSeconds * 1000.0;
                const double phase = fmod((double)std::max(_clock, 0), periodMs) / periodMs;
                pulse = (float)(0.5 - 0.5 * cos(phase * C_2PI));
            }

            const float strength = intensity * pulse * tint.a;
            arg->tint.r *= 1.0f + strength * tint.r;
            arg->tint.g *= 1.0f + strength * tint.g;
            arg->tint.b *= 1.0f + strength * tint.b;
        };

        if ( tintBase && _energy > 0 )
        {
            // The first working Buff with a glow lights the unit.
            for ( const TActiveBuffState &buffEntry : _buff_list )
            {
                if ( buffEntry.config.glow_intensity > 0.0f && IsBuffEntryActive(buffEntry) )
                {
                    applyGlow(buffEntry.config.glow_intensity, buffEntry.config.glow_tint,
                              buffEntry.config.glow_pulse_seconds);
                    break;
                }
            }
        }

        if ( missileMain )
        {
            arg->particleTint = tintToGL(_vp_trail_tint);
            arg->particleColorizeTint = _vp_trail_tint.ColorizesRGB();
            // Trail X/Y keep scaling each flat particle. Z is deliberately
            // repurposed as a lifetime multiplier so values below 1.0 shorten
            // the visible trail while 1.0 (or an absent key) stays vanilla.
            arg->particleScale = vec3d(_vp_trail_scale.x, _vp_trail_scale.y, 1.0f);
            arg->particleSpin = _vp_trail_spin_strength;
            arg->particleLifetimeScale = _vp_trail_scale.z;
        }
        else if ( tintBase )
        {
            // Particles emitted by any tinted visual state inherit the same target hue.
            arg->particleTint = arg->tint;
            arg->particleColorizeTint = arg->colorizeTint;
            arg->particleScale = shouldApplyVPScale(base) ? _vp_scale : vec3d(1.0, 1.0, 1.0);
            arg->particleSpin = mainBase && ypabact_ShouldApplyVPSpin(this, base) ? _vp_spin_strength : vec3d(0.0, 0.0, 0.0);
            arg->particleLifetimeScale = 1.0f;
        }
        else
        {
            arg->particleTint = GFX::TColorF(1.0, 1.0, 1.0, 1.0);
            arg->particleColorizeTint = false;
            arg->particleScale = vec3d(1.0, 1.0, 1.0);
            arg->particleSpin = vec3d(0.0, 0.0, 0.0);
            arg->particleLifetimeScale = 1.0f;
        }
    };

    auto *body = _current_vp.get();
    if ( _spawn_visual.vp && HasSpawningChild() )
        body = _spawn_visual.vp.get();

    if ( body )
    {
        if ( !(_status_flg & BACT_STFLAG_NORENDER) )
        {
            const bool showBody = !frustumShadowOnly &&
                (!(_oflags & BACT_OFLAG_VIEWER) || (_oflags & BACT_OFLAG_ALWAYSREND) || IsCockpitCameraActive());
            const bool shadowOnlyBody = frustumShadowOnly || (!showBody && System::IniConf::GfxShadowDistance.Get<int32_t>() > 0);
            if ( showBody || shadowOnlyBody )
            {
                body->Bas->TForm().Pos = _tForm.Pos;
                if ( ypabact_IsMainVPBase(this, body->Bas) &&
                     ypabact_ShouldRenderRecoilVisualOffset(this) )
                {
                    vec3d recoilVisualOffset;
                    ypabact_EvaluateRecoilVisual(this, &recoilVisualOffset, nullptr);
                    body->Bas->TForm().Pos += recoilVisualOffset;
                }
                body->Bas->TForm().SclRot = _tForm.SclRot;

                bool scaled = shouldApplyVPScale(body->Bas);
                if ( ypabact_ShouldApplyVPRotation(this, body->Bas) )
                    body->Bas->TForm().SclRot *= ypabact_BuildVPRotationMatrix(_vp_rotation);

                const float visualRecoilPitch = ypabact_GetRecoilVisualPitch(this);
                if ( visualRecoilPitch != 0.0f && ypabact_IsMainVPBase(this, body->Bas) )
                    body->Bas->TForm().SclRot *= mat3x3::RotateX(visualRecoilPitch);

                ypabact_ApplyMountedParentVisualPose(this, body->Bas->TForm());

                ypabact_ApplyProjectileVisualMotion(this, body->Bas);

                if ( ypabact_ShouldApplyVPSpin(this, body->Bas) )
                    body->Bas->TForm().SclRot *= World::Spin::BuildMatrix(_vp_spin_strength, _clock);

                if ( scaled )
                    body->Bas->TForm().SclRot *= mat3x3::Scale(_vp_scale);

                GFX::TColorF oldTint = arg->tint;
                GFX::TColorF oldParticleTint = arg->particleTint;
                bool oldColorizeTint = arg->colorizeTint;
                bool oldParticleColorizeTint = arg->particleColorizeTint;
                vec3d oldParticleScale = arg->particleScale;
                vec3d oldParticleSpin = arg->particleSpin;
                float oldParticleLifetimeScale = arg->particleLifetimeScale;
                applyRenderControls(body->Bas);

                // A BASE may be shared by Genesis and ordinary body states.
                // In that case only actual Genesis or beam playback receives plasma tint.
                const bool genesisShared = _vp_genesis == _vp_normal || _vp_genesis == _vp_fire ||
                    _vp_genesis == _vp_wait || _vp_genesis == _vp_dead || _vp_genesis == _vp_megadeth;
                const bool genesisState = (_status == BACT_STATUS_CREATE && !DisableCreationGenesis()) ||
                    _status == BACT_STATUS_BEAM;
                if ( body == _current_vp.get() && body->Bas == _vp_genesis &&
                     (!genesisShared || genesisState) )
                {
                    ypabact_ApplyGenesisPlasmaTint(this, &arg->tint, &arg->particleTint,
                                                   &arg->colorizeTint, &arg->particleColorizeTint);
                }

                uint32_t oldFlags = arg->flags;
                if ( shadowOnlyBody )
                    arg->flags |= GFX::RFLAGS_SHADOW_ONLY;

                body->Bas->Render(arg, body);
                arg->flags = oldFlags;
                arg->tint = oldTint;
                arg->particleTint = oldParticleTint;
                arg->colorizeTint = oldColorizeTint;
                arg->particleColorizeTint = oldParticleColorizeTint;
                arg->particleScale = oldParticleScale;
                arg->particleSpin = oldParticleSpin;
                arg->particleLifetimeScale = oldParticleLifetimeScale;
            }
        }
    }

    if ( !frustumShadowOnly )
    for (int i = 0; i < 3; i++)
    {
        extra_vproto *bd = &_vp_extra[i];

        if ( bd->vp )
        {
            if ( bd->flags & EVPROTO_FLAG_ACTIVE )
            {
                bd->vp->Bas->TForm().Pos = bd->pos + (GetBodyPosition() - _position);
                if ( _bact_type == BACT_TYPES_BACT )
                    bd->vp->Bas->TForm().Pos.y += _heliLandingVisualOffsetY;

                if ( bd->flags & EVPROTO_FLAG_SCALE )
                    bd->vp->Bas->TForm().SclRot = bd->rotate.Transpose() * mat3x3::Scale( vec3d(bd->scale, bd->scale, bd->scale) );
                else
                    bd->vp->Bas->TForm().SclRot = bd->rotate.Transpose();

                bool scaled = shouldApplyVPScale(bd->vp->Bas);
                if ( ypabact_ShouldApplyVPRotation(this, bd->vp->Bas) )
                    bd->vp->Bas->TForm().SclRot *= ypabact_BuildVPRotationMatrix(_vp_rotation);

                ypabact_ApplyProjectileVisualMotion(this, bd->vp->Bas);

                if ( ypabact_ShouldApplyVPSpin(this, bd->vp->Bas) )
                    bd->vp->Bas->TForm().SclRot *= World::Spin::BuildMatrix(_vp_spin_strength, _clock);

                if ( scaled )
                    bd->vp->Bas->TForm().SclRot *= mat3x3::Scale(_vp_scale);

                GFX::TColorF oldTint = arg->tint;
                GFX::TColorF oldParticleTint = arg->particleTint;
                bool oldColorizeTint = arg->colorizeTint;
                bool oldParticleColorizeTint = arg->particleColorizeTint;
                vec3d oldParticleScale = arg->particleScale;
                vec3d oldParticleSpin = arg->particleSpin;
                float oldParticleLifetimeScale = arg->particleLifetimeScale;
                applyRenderControls(bd->vp->Bas);

                // Apply the same faction tint to every extra instance that
                // reuses the genesis VP. No status/slot-specific plasma path is
                // needed because the VP identity itself is the single condition.
                if ( bd->vp->Bas == _vp_genesis )
                {
                    ypabact_ApplyGenesisPlasmaTint(this, &arg->tint, &arg->particleTint,
                                                   &arg->colorizeTint, &arg->particleColorizeTint);
                }

                bd->vp->Bas->Render(arg, bd->vp.get());
                arg->tint = oldTint;
                arg->particleTint = oldParticleTint;
                arg->colorizeTint = oldColorizeTint;
                arg->particleColorizeTint = oldParticleColorizeTint;
                arg->particleScale = oldParticleScale;
                arg->particleSpin = oldParticleSpin;
                arg->particleLifetimeScale = oldParticleLifetimeScale;
            }
        }
    }

    worldRender->adeCount=arg->adeCount;
}
