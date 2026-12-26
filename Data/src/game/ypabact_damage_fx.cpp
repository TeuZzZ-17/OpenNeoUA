// Destruction FX, chain FX triggers and dead-time update.
#include "game/ypabact_internal.h"
#include <algorithm>
#include "game/ypabact_damage_parts.h"

bool ypabact_GetCompoundFXGeometry(NC_STACK_ypabact *bact,
                                           vec3d *center,
                                           float *radius)
{
    if ( !bact || !bact->HasManualCompoundCollision() || bact->UsesLegacyRadiusCollision() )
        return false;

    World::rbcolls *colls = bact->getBACT_collNodes();
    if ( !colls )
        return false;

    vec3d weightedCenter(0.0, 0.0, 0.0);
    double totalWeight = 0.0;

    for (const World::TRoboColl &sphere : colls->roboColls)
    {
        if ( sphere.robo_coll_radius <= 0.01f )
            continue;

        double sphereRadius = sphere.robo_coll_radius;
        double weight = sphereRadius * sphereRadius * sphereRadius;
        weightedCenter += sphere.coll_pos * weight;
        totalWeight += weight;
    }

    if ( totalWeight <= 0.0 )
        return false;

    weightedCenter /= totalWeight;

    if ( center )
        *center = weightedCenter;

    if ( radius )
    {
        float broadRadius = 0.0f;
        float padding = bact->getBACT_collPadding();

        for (const World::TRoboColl &sphere : colls->roboColls)
        {
            if ( sphere.robo_coll_radius <= 0.01f )
                continue;

            float extent = (sphere.coll_pos - weightedCenter).length() +
                           sphere.robo_coll_radius + padding;
            if ( extent > broadRadius )
                broadRadius = extent;
        }

        *radius = broadRadius;
    }

    return true;
}

void NC_STACK_ypabact::StartDestFX(const World::DestFX &fx,
                                  const vec3d *impactPos, const mat3x3 *impactRot,
                                  bool randomRotation, const World::TChainFXConfig &chain)
{
    ypaworld_arg146 arg146;

    vec3d compoundCenter;
    float compoundRadius = 0.0f;
    const bool hasCompoundFXGeometry =
        !impactPos && ypabact_GetCompoundFXGeometry(this, &compoundCenter, &compoundRadius);

    arg146.pos = impactPos ? *impactPos : GetBodyOrigin();
    float effectRadius = _radius;

    if ( hasCompoundFXGeometry )
    {
        arg146.pos += GetBodyRotation().Transpose().Transform(compoundCenter);
        effectRadius = compoundRadius;
    }

    arg146.vehicle_id = fx.ModelID;

    if ( impactPos && impactRot )
        arg146.pos += impactRot->Transform(fx.Pos);
    else if ( (hasCompoundFXGeometry && effectRadius > 0.01f) ||
         (!hasCompoundFXGeometry && _radius > 31.0) )
    {
        float len = fx.Pos.length();

        if ( len > 0.1 )
        {
            vec3d pos = fx.Pos / len * effectRadius;

            arg146.pos += GetBodyRotation().Transform(pos);
        }
    }

    BruchEmission emission;
    emission.rotation = impactRot ? *impactRot : GetBodyRotation();
    emission.position = (impactPos ? *impactPos : GetBodyOrigin()) + emission.rotation.Transform(fx.Pos);
    emission.visualPosition = impactPos ? *impactPos : GetBodyOrigin();
    emission.visualRotation = emission.rotation;
    if ( hasCompoundFXGeometry )
        emission.visualPosition += GetBodyRotation().Transpose().Transform(compoundCenter);
    vec3d visualOffset;
    mat3x3 visualRotationDelta;
    if ( !impactPos && GetProjectileVisualMotionDelta(&visualOffset, &visualRotationDelta) )
    {
        emission.visualPosition += visualOffset;
        emission.visualRotation = (GetBodyRotation().Transpose() * visualRotationDelta).Transpose();
    }
    emission.visualPosition += emission.visualRotation.Transform(fx.Pos);
    if ( chain.has_launch )
        emission.launch = World::RandomVec3RangeInclusive(chain.launch_min, chain.launch_max);
    else if ( chain.mode != World::TChainFXConfig::MODE_BRUCH )
        emission.launch = fx.Pos;
    emission.owner = _owner;
    emission.wreck = this;
    NC_STACK_ypabact *bah = _world->SpawnBruchEffect(&arg146, emission, chain);

    if ( bah && !bah->_inlinePhysicalFX )
    {
        if ( randomRotation )
            bah->_rotation = World::RandomFXRotation(bah->_rotation, true);

        _world->ypaworld_func134(bah);

        setState_msg v18;
        v18.newStatus = BACT_STATUS_DEAD;
        v18.setFlags = 0;
        v18.unsetFlags = 0;

        bah->SetStateInternal(&v18);

        bah->_fly_dir = emission.rotation.Transform(chain.has_launch ? emission.launch : fx.Pos);

        if ( fx.Accel )
            bah->_fly_dir += _fly_dir * _fly_dir_length;

        float len = bah->_fly_dir.length();

        if ( len > 0.001 )
        {
            bah->_fly_dir /= len;
            bah->_fly_dir_length = len;
        }

    }
}

void NC_STACK_ypabact::StartDestFXByType(uint8_t type)
{
    if ( _world->ypaworld_func145(this) )
    {
        size_t a4 = _world->getYW_destroyFX();

        if (a4 > _destroyFX.size())
            a4 = _destroyFX.size();

        for (size_t i = 0; i < a4; i++)
        {
            if ( _destroyFX[i].ModelID )
            {
                const World::DestFX &fx = _destroyFX[i];

                if ( fx.Type == type )
                    StartDestFX(fx);
            }
        }

        for (const World::DestFX &x : _extDestroyFX)
        {
            if (x.ModelID != 0 && x.Type == type)
                StartDestFX(x);
        }
    }
}

bool NC_STACK_ypabact::StartChainFXByTrigger(
    uint8_t trigger, const ypaworld_arg136 *worldHit,
    const std::vector<World::TChainFXConfig> *fxOverride,
    const vec3d *impactPos, const mat3x3 *impactRot, const vec3d *visualContact)
{
    const std::vector<World::TChainFXConfig> &chainFX = fxOverride ? *fxOverride : _chainFX;
    if ( !_world || chainFX.empty() )
        return false;

    bool hasGroundDecal = false;
    for (const World::TChainFXConfig &fx : chainFX)
    {
        if ( fx.trigger == trigger && fx.mode == World::TChainFXConfig::MODE_GROUND_DECAL )
        {
            hasGroundDecal = true;
            break;
        }
    }

    // Persistent terrain decals are generated even when the source is outside
    // the normal FX visibility range. Existing visual/physical Chain FX keep
    // their historical visibility gate.
    const bool sourceVisible = impactPos || worldHit || _world->ypaworld_func145(this);
    if ( !worldHit && !hasGroundDecal && !sourceVisible )
        return false;

    bool spawned = false;
    for (const World::TChainFXConfig &fx : chainFX)
    {
        if ( fx.trigger != trigger )
            continue;

        if ( fx.mode == World::TChainFXConfig::MODE_GROUND_DECAL )
        {
            if ( worldHit && trigger == World::TChainFXConfig::TRIGGER_IMPACT_WORLD )
            {
                if ( _world->SpawnGroundDecal(fx, *worldHit) )
                    spawned = true;
            }
            else if ( !worldHit &&
                      trigger == World::TChainFXConfig::TRIGGER_DESTROYED )
            {
                if ( _kamikaze_ground_decals_handled || !ypabact_HasGroundDecalSupport(this) )
                    continue;

                // Vehicle crash decals are anchored to the real terrain below
                // the vehicle. Reacquire the hit for each decal because decal
                // geometry preparation can reuse temporary collision data.
                ypaworld_arg136 projectedGroundHit;
                projectedGroundHit.stPos = vec3d(_position.x, -30000.0, _position.z);
                projectedGroundHit.vect = vec3d(0.0, 50000.0, 0.0);
                projectedGroundHit.flags = 0;
                _world->ypaworld_func136(&projectedGroundHit);

                if ( projectedGroundHit.isect &&
                     _world->SpawnGroundDecal(fx, projectedGroundHit) )
                    spawned = true;
            }

            continue;
        }

        // A mounted gun dies once, on its mount: the ground-impact FX set
        // belongs to building guns and other wrecks that really fall.
        if ( trigger == World::TChainFXConfig::TRIGGER_DESTROYED && ypabact_IsMountedUnitGun(this) )
            continue;

        // A real world collision is supplied in an immediate first pass so the
        // temporary collision skeleton can be copied safely. Existing visual
        // and physical Chain FX remain on their normal SetState pass and keep
        // the normal visibility check.
        if ( (worldHit && !impactPos) || !sourceVisible )
            continue;

        if ( fx.mode == World::TChainFXConfig::MODE_VISUAL )
        {
            const vec3d *visualOrigin = visualContact ? visualContact : impactPos;
            vec3d visualPos = visualOrigin ? *visualOrigin : GetBodyOrigin();
            mat3x3 visualRot = impactRot ? *impactRot : GetBodyRotation();
            vec3d compoundCenter;
            if ( !visualOrigin && ypabact_GetCompoundFXGeometry(this, &compoundCenter, nullptr) )
                visualPos += GetBodyRotation().Transpose().Transform(compoundCenter);

            vec3d visualOffset;
            mat3x3 visualRotationDelta;
            if ( !visualOrigin && GetProjectileVisualMotionDelta(&visualOffset, &visualRotationDelta) )
            {
                visualPos += visualOffset;
                visualRot = (GetBodyRotation().Transpose() * visualRotationDelta).Transpose();
            }

            const int count = World::RandomIntRangeInclusive(fx.count_min, fx.count_max);
            for (int i = 0; i < count; ++i)
                _world->SpawnChainFX(fx, visualPos, visualRot);
        }
        else if ( fx.mode == World::TChainFXConfig::MODE_BRUCH )
        {
            const int count = World::RandomIntRangeInclusive(fx.count_min, fx.count_max);
            for (int i = 0; i < count; ++i)
            {
                World::DestFX emission;
                emission.ModelID = fx.bruch_id;
                emission.Pos = World::RandomVec3RangeInclusive(fx.offset_min, fx.offset_max);
                StartDestFX(emission, impactPos, impactRot, fx.random_rotation, fx);
            }
        }


        spawned = true;
    }

    return spawned;
}

void NC_STACK_ypabact::ChangeSectorEnergy(yw_arg129 *arg)
{
    if ( _world && _world->IsSpectatorBact(this) )
        return;

    // Sector/building damage bypasses ModifyEnergy, so reuse the same attacker-side
    // damage helper used by units, missiles, lasers, MGUN and blast.
    if ( arg->field_10 > 0 && arg->unit )
        arg->field_10 = arg->unit->GetEffectiveOutgoingEnergy(arg->field_10);

    arg->OwnerID = World::OWNER_RECALC;

    _world->ypaworld_func129(arg);

    yw_130arg arg130;
    arg130.pos_x = arg->pos.x;
    arg130.pos_z = arg->pos.z;

    int v5;

    if ( _world->GetSectorInfo(&arg130) )
        v5 = arg130.pcell->owner;
    else
        v5 = 0;

    if ( _world->_isNetGame )
    {
        uamessage_sectorEnergy seMsg;
        seMsg.msgID = UAMSG_SECTORENERGY;
        seMsg.owner = _owner;
        seMsg.pos = arg->pos;
        seMsg.energy = arg->field_10;
        seMsg.sectOwner = v5;

        if ( arg->unit )
            seMsg.whoHit = arg->unit->_gid;
        else
            seMsg.whoHit = 0;

        _world->NetBroadcastMessage(&seMsg, sizeof(seMsg), true);
    }
}

void sb_0x4874c4(NC_STACK_ypabact *bact, int a2, int a3, float a4)
{
    if (a2 == 0)
        a2 = 1;

    bact->_vp_extra[0].scale = sqrt( (float)bact->_scale_time / (float)a2 ) * a4;

    if ( bact->_vp_extra[0].scale < 0.0 )
        bact->_vp_extra[0].scale = 0;

    bact->_vp_extra[0].rotate = mat3x3::RotateY(bact->_maxrot * 2.0 * (float)a3 * 0.001) * bact->_vp_extra[0].rotate;
}

// OpenNeoUA follow_carcass: mirrors the falling wreck's trajectory onto its
// fragment. The render transform is copied too, so the fragment stays in sync
// even when unit update order puts the wreck last in the frame.
void ypabact_CopyCarcassTransform(NC_STACK_ypabact *dst, NC_STACK_ypabact *src)
{
    dst->_old_pos = dst->_position;
    // The pose on screen: unit_does_twist / unit_does_flux included.
    dst->_position = src->GetBodyOrigin();
    dst->_rotation = src->GetBodyRotation();
    dst->_fly_dir = src->_fly_dir;
    dst->_fly_dir_length = src->_fly_dir_length;

    dst->_tForm.Pos = dst->GetBodyPosition();
    if ( dst->_status_flg & BACT_STFLAG_SCALE )
        dst->_tForm.SclRot = dst->_rotation.Transpose() * mat3x3::Scale(dst->_scale);
    else
        dst->_tForm.SclRot = dst->_rotation.Transpose();
}

void NC_STACK_ypabact::ClearCarcassLink()
{
    if ( _carcassWreck )
    {
        std::vector<NC_STACK_ypabact *> &siblings = _carcassWreck->_carcassFragments;
        siblings.erase(std::remove(siblings.begin(), siblings.end(), this), siblings.end());
        _carcassWreck = nullptr;
    }

    for ( NC_STACK_ypabact *fragment : _carcassFragments )
        fragment->_carcassWreck = nullptr;
    _carcassFragments.clear();
}

void NC_STACK_ypabact::DeadTimeUpdate(update_msg *arg)
{
    // OpenNeoUA follow_carcass: this fragment only mirrors its wreck's fall. When
    // the wreck lands or disappears the link ends and the fragment continues with
    // its own physics from the position and direction it inherited.
    if ( _carcassWreck )
    {
        if ( !(_carcassWreck->_status_flg & (BACT_STFLAG_LAND | BACT_STFLAG_DEATH2 | BACT_STFLAG_NORENDER)) )
        {
            ypabact_CopyCarcassTransform(this, _carcassWreck);
            return;
        }

        ClearCarcassLink();
    }

    const int deadLifetimeMs = _inlinePhysicalFX ?
        (_inlinePhysicalLifetimeMs > 0 ? _inlinePhysicalLifetimeMs : 30000) : 5000;

    const bool airDead = (_air_dead && ypabact_IsAirVehicle(this)) ||
                         ypabact_IsMountedUnitGun(this);
    if ( airDead || _status_flg & BACT_STFLAG_LAND ||
         (_clock - _dead_time > deadLifetimeMs && _status_flg & BACT_STFLAG_DEATH1 ) )
    {
        if ( !(_status_flg & BACT_STFLAG_DEATH2) )
        {
            setState_msg arg78;
            arg78.newStatus = BACT_STATUS_NOPE;
            arg78.unsetFlags = 0;
            arg78.setFlags = BACT_STFLAG_DEATH2;

            SetState(&arg78);
        }

        _status_flg |= BACT_STFLAG_LAND;

        // disable_genesis (1 or at_death): the wreck falls as usual but leaves no death plasma.
        if ( _owner && _bact_type != BACT_TYPES_MISSLE && _vp_genesis && !DisableDeathGenesis() )
        {
            int a2 = GetPlasmaDurationMs();

            if ( _vp_extra[0].flags & EVPROTO_FLAG_ACTIVE )
            {
                UpdateDeathPlasmaMagnet(arg->frameTime);
                _scale_time -= arg->frameTime;

                if ( _scale_time <= 0 )
                {
                    _vp_extra[0].SetVP(nullptr);

                    if ( _yls_time <= 0 )
                    {

                        if ( _oflags & BACT_OFLAG_USERINPT )
                            _status_flg |= BACT_STFLAG_NORENDER;
                        else
                            Release();

                    }
                }
                else
                {
                    sb_0x4874c4(this, a2, arg->frameTime, 0.75);

                    if ( _yls_time <= 0 )
                        _status_flg |= BACT_STFLAG_NORENDER;
                }
            }
            else
            {
                _scale_time = a2;
                _vp_extra[0].scale = 0.75;
                _vp_extra[0].pos = _position;
                _vp_extra[0].rotate = GetBodyRotation();
                _vp_extra[0].SetVP(_vp_genesis);
                _vp_extra[0].flags |= (EVPROTO_FLAG_ACTIVE | EVPROTO_FLAG_SCALE);

                if ( _world->_isNetGame )
                {
                    uamessage_startPlasma splMsg;
                    splMsg.msgID = UAMSG_STARTPLASMA;
                    splMsg.owner = _owner;
                    splMsg.scale = 0.75;
                    splMsg.time = a2;
                    splMsg.id = _gid;
                    splMsg.pos = _position;
                    splMsg.dir = GetBodyRotation();

                    _world->NetBroadcastMessage(&splMsg, sizeof(splMsg), true);
                }
            }
        }
        else if ( _yls_time <= 0 )
        {
            if ( _oflags & BACT_OFLAG_USERINPT )
                _status_flg |= BACT_STFLAG_NORENDER;
            else
                Release();
        }
    }
    else
    {
        if ( _inlinePhysicalFX && _maxrot > 0.0f )
            _rotation = mat3x3::RotateY(_maxrot * arg->frameTime * 0.001f) * _rotation;

        bact_arg86 arg86;
        arg86.field_one = 3;
        arg86.field_two = arg->frameTime;

        CrashOrLand(&arg86);
    }
}

// OpenNeoUA Buff: permanently reveal a buff_invisible unit when it makes a
// real attack. Attached unit-gun children fire on behalf of their carrier, so a
// child attack reveals the carrier (which in turn reveals all its attached children).
// No-op for units without active Buff invisibility or units already revealed.
void NC_STACK_ypabact::RevealInvisibleOnAttack()
{
    // Attached unit-guns/modules: redirect the reveal to the carrying unit.
    if ( (_isUnitGunChild || _isDummy) && _parent && _parent != this )
    {
        _parent->RevealInvisibleOnAttack();
        return;
    }

    if ( !_invisibleUnrevealed )
        return;

    _invisibleUnrevealed = false;

    if ( _buff_invisible_reveal_vp > 0 || !_buff_invisible_reveal_3ds.empty() ||
         !_buff_invisible_reveal_base.empty() )
    {
        NC_STACK_ypaworld *world = getBACT_pWorld();
        if ( world )
            world->SpawnTransientVisual(_buff_invisible_reveal_vp,
                                        _buff_invisible_reveal_3ds,
                                        _buff_invisible_reveal_base,
                                        GetBodyOrigin(), GetBodyRotation(), 1000);
    }

    // Reveal attached unit-guns/modules together with their carrier so the whole unit
    // becomes visible/targettable in the same frame.
    for ( World::TRoboGun &gun : _unitGuns )
    {
        if ( gun.gun_obj )
            gun.gun_obj->_invisibleUnrevealed = false;
    }

}
