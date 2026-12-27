// Missile deflection and collision tests against units and weapons.
#include <cinttypes>
#include <cstdio>
#include <cstddef>
#include <cstring>
#include "game/yw.h"
#include "game/ypamissile.h"
#include "game/yparobo.h"
#include "game/yw_net.h"
#include "system/inivals.h"
#include "common/log.h"
#include <algorithm>
#include <cmath>
#include "game/ypamissile_internal.h"

void NC_STACK_ypamissile::DeflectFromUnitCollision(NC_STACK_ypabact *target,
                                                     const vec3d &targetCenter, float targetRadius,
                                                     const vec3d &oldWeaponCenter, const vec3d &newWeaponCenter,
                                                     float weaponRadius, const vec3d *surfaceNormal)
{
    vec3d sweep = newWeaponCenter - oldWeaponCenter;
    vec3d closest = newWeaponCenter;
    const float sweepLenSq = sweep.dot(sweep);
    if ( sweepLenSq > 0.000001f )
    {
        float t = (targetCenter - oldWeaponCenter).dot(sweep) / sweepLenSq;
        t = std::max(0.0f, std::min(t, 1.0f));
        closest = oldWeaponCenter + sweep * t;
    }

    vec3d outward = surfaceNormal ? *surfaceNormal : closest - targetCenter;
    if ( outward.normalise() <= 0.001f )
    {
        outward = -_fly_dir;
        if ( outward.normalise() <= 0.001f )
            outward = vec3d::OY(-1.0);
    }

    vec3d tangent = (fabs(outward.y) < 0.9f ? vec3d::OY(1.0) : vec3d::OX(1.0)) * outward;
    if ( tangent.normalise() <= 0.001f )
        tangent = vec3d::OZ(1.0) * outward;
    if ( tangent.normalise() <= 0.001f )
        tangent = vec3d::OX(1.0);

    vec3d bitangent = outward * tangent;
    if ( bitangent.normalise() <= 0.001f )
        bitangent = vec3d::OZ(1.0);

    const float cosTheta = (float)rand() / (float)RAND_MAX;
    const float sinTheta = sqrt(std::max(0.0f, 1.0f - cosTheta * cosTheta));
    const float phi = ((float)rand() / (float)RAND_MAX) * 2.0f * C_PI;

    vec3d newDir = outward * cosTheta +
                   tangent * (cos(phi) * sinTheta) +
                   bitangent * (sin(phi) * sinTheta);
    if ( newDir.normalise() <= 0.001f )
        newDir = outward;

    // Move the colliding projectile sphere just outside the armor before the
    // next frame. This prevents one physical impact from spending
    // several Buff charges.
    const float separation = std::max(0.0f, targetRadius) +
                             std::max(0.0f, weaponRadius) + 1.0f;
    const vec3d separatedWeaponCenter = targetCenter + outward * separation;
    _position += separatedWeaponCenter - newWeaponCenter;
    _old_pos = _position;

    const float speed = _fly_dir_length;
    _fly_dir = newDir;
    _fly_dir_length = speed;
    _target_vec = newDir;

    setTarget_msg directTarget = {};
    directTarget.tgt_type = BACT_TGT_TYPE_DRCT;
    directTarget.tgt_pos = newDir;
    directTarget.priority = 0;
    SetTarget(&directTarget);

    if ( _mislType == MISL_ARC_GRENADE )
        _arcGrenadeVelocity = newDir * speed;

    // Artillery normally follows a fixed parametric path. Once armor physically
    // deflects it, leave that path and continue as the same live projectile.
    if ( _isArtilleryShellProjectile )
    {
        _mislLifeTime = std::max(0, _mislLifeTime - _artilleryShellElapsed);
        _isArtilleryShellProjectile = false;
    }

    _rotation.SetZ(newDir);
    vec3d x = vec3d::OY(-1.0) * newDir;
    if ( x.normalise() > 0.001f )
    {
        _rotation.SetX(x);
        _rotation.SetY(newDir * x);
    }

    if ( target )
    {
        const vec3d impactPos = targetCenter + outward * std::max(0.0f, targetRadius);
        target->SpawnBuffDeflectVisual(impactPos, _rotation);
        ApplyDeflectExtras(target);
    }
}

// Deflect Buff extras, local games only (network games keep the plain bounce):
//  deflect_to_enemy = 1 aims the round at the shooter (even an ally), else the nearest
//  enemy, else the bounce direction;
//  deflect_weapon replaces the round with that Weapon's projectile, sent the same way.
//  Without deflect_weapon the deflected round itself now belongs to the deflecting unit.
//  The aim always wins over the bounce (no hit-surface test: grazing or overshooting
//  hits gave sideways normals). The round belongs to the deflecting unit, so it never hits it.
void NC_STACK_ypamissile::ApplyDeflectExtras(NC_STACK_ypabact *deflector)
{
    const World::TVehicleBuffConfig &buff = deflector->_buff;
    if ( (!buff.deflect_to_enemy && buff.deflect_weapon <= 0) || _world->_isNetGame )
        return;

    // Any living shooter is sent its round back, allies included (friendly fire):
    // only the nearest-enemy fallback is limited to enemies.
    const auto isLiveShooter = [deflector](NC_STACK_ypabact *unit)
    {
        return unit && unit != deflector && unit->_bact_type != BACT_TYPES_MISSLE &&
               unit->_status != BACT_STATUS_DEAD &&
               !(unit->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2));
    };

    NC_STACK_ypabact *aim = nullptr;
    if ( buff.deflect_to_enemy )
    {
        NC_STACK_ypabact *shooter = GetLauncherBact();
        aim = isLiveShooter(shooter) ? shooter : deflector->FindNearestEnemy(1500.0f);
    }

    vec3d dir = _fly_dir;
    if ( aim )
    {
        vec3d toAim = aim->_position - _position;
        if ( toAim.normalise() > 0.001 )
            dir = toAim;
    }

    const World::TWeapProto *deflectProto = buff.deflect_weapon > 0 ? _world->FindWeaponProto(buff.deflect_weapon) : nullptr;
    if ( deflectProto )
    {
        const World::TWeapProto &wproto = *deflectProto;
        if ( !wproto.IsLaser() && !wproto.IsKamikaze() && !wproto.IsOrbiter() && !wproto.IsArtilleryShell() )
        {
            ypaworld_arg146 spawn;
            spawn.vehicle_id = buff.deflect_weapon;
            spawn.pos = _position;
            NC_STACK_ypamissile *shot = _world->ypaworld_func147(&spawn);
            if ( shot )
            {
                shot->ConfigureSpawnedProjectileBase(deflector, deflector->_host_station, deflector->_owner, dir);
                shot->_fly_dir_length = wproto.start_speed;
                if ( !(wproto._weaponFlags & 0x12) )
                    shot->_fly_dir_length *= 0.2;
                shot->_rotation.SetZ(dir);
                shot->_rotation.SetX(_rotation.AxisX());
                shot->_rotation.SetY(shot->_rotation.AxisZ() * shot->_rotation.AxisX());
                shot->StartWeaponTracer();
                shot->_kidRef.Detach();
                shot->_parent = nullptr;
                deflector->_missiles_list.push_back(shot);

                setTarget_msg tgt = {};
                tgt.priority = 0;
                if ( aim && shot->GetMissileType() == MISL_TARGETED )
                {
                    tgt.tgt.pbact = aim;
                    tgt.tgt_type = BACT_TGT_TYPE_UNIT;
                    tgt.tgt_pos = aim->_position;
                }
                else
                {
                    tgt.tgt_type = BACT_TGT_TYPE_DRCT;
                    tgt.tgt_pos = dir;
                }
                shot->SetTarget(&tgt);
                if ( shot->GetMissileType() == MISL_DIRECT )
                {
                    shot->_primTtype = BACT_TGT_TYPE_DRCT;
                    shot->_target_dir = dir;
                }
                SFXEngine::SFXe.startSound(&shot->_soundcarrier, World::TWeapProto::SND_LAUNCH);

                // The incoming round is consumed by the conversion: silent removal.
                setState_msg death = {};
                death.newStatus = BACT_STATUS_DEAD;
                ResetViewing();
                SetStateInternal(&death, false);
                return;
            }
        }
    }

    if ( !buff.deflect_to_enemy )
        return;

    // The same round, sent at the enemy: it now belongs to the deflecting unit (its
    // missile list too, so kill credit and launcher lifetime stay consistent).
    LeaveOrbiterFlight();
    if ( NC_STACK_ypabact *shooter = GetLauncherBact() )
        shooter->_missiles_list.remove(this);
    deflector->_missiles_list.push_back(this);
    SetLauncherBact(deflector);
    _owner = deflector->_owner;
    _host_station = deflector->_host_station;
    _mislDirectHitUnits.clear();

    _fly_dir = dir;
    _target_vec = dir;
    _mislHomingExitDirection = dir;
    _rotation.SetZ(dir);
    vec3d x = vec3d::OY(-1.0) * dir;
    if ( x.normalise() > 0.001f )
    {
        _rotation.SetX(x);
        _rotation.SetY(dir * x);
    }

    setTarget_msg tgt = {};
    tgt.priority = 0;
    if ( aim && _mislType == MISL_TARGETED )
    {
        tgt.tgt.pbact = aim;
        tgt.tgt_type = BACT_TGT_TYPE_UNIT;
        tgt.tgt_pos = aim->_position;
    }
    else
    {
        tgt.tgt_type = BACT_TGT_TYPE_DRCT;
        tgt.tgt_pos = dir;
    }
    SetTarget(&tgt);
    if ( _mislType == MISL_ARC_GRENADE )
        _arcGrenadeVelocity = dir * _fly_dir_length;
}

bool NC_STACK_ypamissile::TargetDodges(const NC_STACK_ypabact &target) const
{
    const double chance = target.GetDodgeChance();
    if ( chance <= 0.0 )
        return false;

    // Keep the result stable as the round crosses multiple shapes or frames.
    uint32_t roll = static_cast<uint32_t>(_gid) ^ (static_cast<uint32_t>(target._gid) * 0x9e3779b9u);
    roll ^= roll >> 16;
    roll *= 0x85ebca6bu;
    roll ^= roll >> 13;
    return roll < chance * 4294967296.0;
}

bool NC_STACK_ypamissile::TubeCollisionTest(bool applyDirectDamage, NC_STACK_ypabact **hitTarget,
                                           bool *deflected, std::optional<vec3d> *visualContact)
{
    if ( visualContact )
        visualContact->reset();
    if ( !applyDirectDamage )
        _mislAttachedDamageMultiplier = 1.0f;

    _mislDirectHitUnits.clear();
    if ( hitTarget )
        *hitTarget = nullptr;
    if ( deflected )
        *deflected = false;
    if (CollisionsDisabled()) return false;

    vec3d collisionSumPosition(0.0, 0.0, 0.0);
    int collisionCount = 0;
    float collisionSumRadius = 0.0;

    // Exact terminal contact is used only for compound-only vs compound-only.
    // A legacy radius on either projectile or target keeps the upstream placement.
    vec3d compoundImpactPosition(0.0, 0.0, 0.0);
    float compoundImpactTravel = 2.0f;
    bool hasCompoundImpactPosition = false;
    bool preserveLegacyImpactPosition = false;
    float visualContactTravel = 2.0f;

    bool a5 = _mislEmitter->getBACT_inputting();

    if ( !a5 )
        a5 = getBACT_viewer();

    yw_130arg arg130;
    arg130.pos_x = _old_pos.x;
    arg130.pos_z = _old_pos.z;
    _world->GetSectorInfo(&arg130);

    cellArea *pCells[3];

    pCells[0] = arg130.pcell;

    arg130.pos_x = _position.x;
    arg130.pos_z = _position.z;
    _world->GetSectorInfo(&arg130);

    pCells[2] = arg130.pcell;

    if ( arg130.pcell == pCells[0] )
    {
        pCells[1] = pCells[0];
    }
    else
    {
        arg130.pos_x = (_position.x - _old_pos.x) * 0.5 + _old_pos.x;
        arg130.pos_z = (_position.z - _old_pos.z) * 0.5 + _old_pos.z;
        _world->GetSectorInfo(&arg130);

        pCells[1] = arg130.pcell;
    }

    auto legacyWeaponRadiusForTarget =
        [this](NC_STACK_ypabact *target) -> float
    {
        float radius = 0.0f;
        switch ( target->_bact_type )
        {
        case BACT_TYPES_BACT:
            radius = _mislRadiusHeli;
            break;
        case BACT_TYPES_TANK:
        case BACT_TYPES_CAR:
            radius = _mislRadiusTank;
            break;
        case BACT_TYPES_FLYER:
        case BACT_TYPES_UFO:
            radius = _mislRadiusFlyer;
            break;
        case BACT_TYPES_ROBO:
            radius = _mislRadiusRobo;
            break;
        default:
            radius = _radius;
            break;
        }

        return radius == 0.0f ? _radius : radius;
    };


    std::vector<NC_STACK_ypabact *> collisionTargets;
    for (int i = 0; i < 3; ++i)
        if (pCells[i] && (i == 0 || pCells[i] != pCells[i-1]))
            for (auto *bct : pCells[i]->unitsList) collisionTargets.push_back(bct);
    std::map<NC_STACK_ypabact *, Collision::Contact> shapeHits;
    if (_world->_collisionScene)
    {
        for (auto *bct : _world->_collisionScene->ShapeTargets(_old_pos, _position, GetCollisionBroadRadius()))
        {
            if (std::find(collisionTargets.begin(), collisionTargets.end(), bct) == collisionTargets.end())
                collisionTargets.push_back(bct);
            Collision::Contact contact;
            if (_world->_collisionScene->TraceProjectile(this, bct,
                    _collisionOldRotationValid ? _collisionOldRotation : _rotation, &contact))
                shapeHits[bct] = contact;
        }
        // A weapon with its own shape tests every nearby unit, shaped or not.
        if (HasCollisionShape())
        {
            for (auto *bct : collisionTargets)
            {
                if (bct == this || bct == _mislEmitter || bct->HasCollisionShape() ||
                    bct->_bact_type == BACT_TYPES_MISSLE)
                    continue;
                Collision::Contact contact;
                if (_world->_collisionScene->TraceProjectile(this, bct,
                        _collisionOldRotationValid ? _collisionOldRotation : _rotation, &contact))
                    shapeHits[bct] = contact;
            }
        }
        if (!shapeHits.empty())
        {
            // Compare the new contact with legacy sphere contacts as well;
            // a farther shape must not swallow a nearer ordinary target.
            std::map<NC_STACK_ypabact *, double> travel;
            std::vector<TCollisionSphereWorld> before, after;
            GetCollisionSpheres(before, _old_pos, _collisionOldRotationValid ? _collisionOldRotation : _rotation, false);
            GetCollisionSpheres(after, _position, _rotation, false);
            for (auto *target : collisionTargets)
            {
                double fraction = 2;
                auto entry = shapeHits.find(target);
                if (entry != shapeHits.end()) fraction = entry->second.fraction;
                else if (!target->HasCollisionShape() && !HasCollisionShape())
                {
                    std::vector<TCollisionSphereWorld> spheres;
                    target->GetCollisionSpheres(spheres, target->_position, target->_rotation, false);
                    for (size_t i = 0; i < std::min(before.size(), after.size()); ++i)
                        for (const auto &sphere : spheres)
                        {
                            vec3d point; float time;
                            const float radius = after[i].legacy ? legacyWeaponRadiusForTarget(target) : after[i].radius;
                            if (ypamissile_GetCompoundImpactPoint(before[i].center, after[i].center,
                                  radius, sphere.center, sphere.radius, &point, &time))
                                fraction = std::min(fraction, (double)time);
                        }
                }
                travel[target] = fraction;
            }
            std::stable_sort(collisionTargets.begin(), collisionTargets.end(), [&](NC_STACK_ypabact *a, NC_STACK_ypabact *b) {
                return travel[a] < travel[b];
            });
        }
    }
    for (NC_STACK_ypabact *bct : collisionTargets)
    {
        if (!bct || bct->CollisionsDisabled()) continue;
        if (_boomerangReturning && (bct->_bact_type == BACT_TYPES_MISSLE ||
            std::find(_boomerangReturnHitGids.begin(), _boomerangReturnHitGids.end(), bct->_gid) != _boomerangReturnHitGids.end()))
            continue;
        if ( bct == this || bct == _mislEmitter || bct->_status == BACT_STATUS_DEAD )
            continue;

        // Units already struck by an ancestor (chain or cluster parent) are never hit again.
        if ( !_mislChainHitGids.empty() && IsChainHit(bct) )
            continue;

        // Shots of a mounted Unit Gun never touch its carrier or sibling guns.
        if ( _mislEmitter->IsMountedFamilyWith(bct) )
            continue;

        if ( IsArmorPenetratedTarget(bct) )
            continue;

        if ( bct->_bact_type == BACT_TYPES_MISSLE )
        {
            NC_STACK_ypamissile *otherMissile = dynamic_cast<NC_STACK_ypamissile *>( bct );

            if ( CanCollideWithWeapon(otherMissile) )
            {
                if ( hitTarget )
                    *hitTarget = otherMissile;

                return true;
            }

            continue;
        }

        if (bct->_bact_type == BACT_TYPES_GUN && bct->GetEffectiveShield() >= 100.0f)
        {
            NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>( bct );

            if ( gun->IsRoboGun() )
                continue;
        }

        // Preserve the legacy/upstream AI friendly-collision rule for normal
        // projectiles. Artillery still detects terminal contact with same-owner
        // units so its explosion is unchanged; ApplyEnergyToBact() suppresses
        // only the resulting artillery damage to those units.
        if ( !_isArtilleryShellProjectile && !a5 &&
             bct->_owner == _mislEmitter->_owner )
            continue;

        if ( _mislEmitter->_bact_type == BACT_TYPES_GUN )
        {
            NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>( _mislEmitter );

            if (bct->_owner == _owner)
            {
                if (gun->IsRoboGun() && !_mislEmitter->_isUnitGunChild)
                {
                    if (bct->_bact_type == BACT_TYPES_ROBO)
                        continue;

                    if (bct->_bact_type == BACT_TYPES_GUN )
                    {
                        NC_STACK_ypagun *bgun = dynamic_cast<NC_STACK_ypagun *>( bct );

                        if (bgun->IsRoboGun() && !bct->_isUnitGunChild)
                            continue;
                    }
                }
            }
        }

        // Artillery uses its own parametric trajectory and impact point; the
        // legacy bomb start-height gate is unrelated to that trajectory and
        // would incorrectly make valid artillery unit hits disappear.
        if ( !_isArtilleryShellProjectile && _mislType == MISL_BOMB && !_mislVerticalBomb &&
             bct->_position.y < _mislStartHeight )
            continue;

        if (bct->HasCollisionShape() || HasCollisionShape())
        {
            if (collisionCount > 0) break; // Keep the nearer legacy terminal contact.
            auto entry = shapeHits.find(bct);
            if (entry == shapeHits.end()) continue;
            const Collision::Contact &contact = entry->second;
            ypaworld_arg136 obstruction{};
            obstruction.stPos = _old_pos;
            obstruction.vect = _position - _old_pos;
            obstruction.flags = 0;
            _world->ypaworld_func149(&obstruction);
            if (obstruction.isect && obstruction.tVal <= contact.fraction) continue;
            if ( TargetDodges(*bct) )
                continue;
            const bool armorPenetrates = ShouldArmorPenetrateTarget(bct);
            float multiplier = 1.0f;
            if (bct->HasDeflectBuff())
            {
                const bool overload = !bct->CanBuffDeflectEnergy(_energy);
                if (armorPenetrates || overload)
                {
                    if (overload) multiplier = bct->GetBuffDeflectEndEnergyMultiplier();
                    bct->ClearBuffDeflectCharges();
                }
                else
                {
                    bct->ConsumeBuffDeflectCharge();
                    // The existing hemisphere response takes its normal
                    // from this actual surface contact rather than a body sphere.
                    _position = _old_pos + (_position - _old_pos) * contact.fraction;
                    DeflectFromUnitCollision(bct, contact.point, 0, _position, _position,
                        GetCollisionBroadRadius(), &contact.normal);
                    if (deflected) *deflected = true;
                    return false;
                }
            }
            if (applyDirectDamage && armorPenetrates)
            {
                ApplyDirectHitToBact(bct, true, multiplier);
                RememberArmorPenetratedTarget(bct);
                --_mislArmorPenetrationRemaining;
                ApplyArmorPenetrationUnitImpactFX(&contact.point);
                continue;
            }
            if (hitTarget) *hitTarget = bct;
            if (applyDirectDamage) ApplyDirectHitToBact(bct, true, multiplier);
            else _mislAttachedDamageMultiplier = multiplier;
            _position = contact.point;
            if ( visualContact )
                *visualContact = contact.point;
            return true;
        }

        std::vector<TCollisionSphereWorld> targetSpheres;
        bct->GetCollisionSpheres(
            targetSpheres, bct->_position, bct->_rotation, false);
        if ( targetSpheres.empty() )
            continue;

        const bool useCompoundImpactPosition =
            HasManualCompoundCollision() &&
            !UsesLegacyRadiusCollision() &&
            bct->HasManualCompoundCollision() &&
            !bct->UsesLegacyRadiusCollision();

        bool collided = false;
        bool penetrated = false;

        if ( HasManualCompoundCollision() )
        {
            std::vector<TCollisionSphereWorld> oldWeaponSpheres;
            std::vector<TCollisionSphereWorld> newWeaponSpheres;
            const mat3x3 &oldRotation =
                _collisionOldRotationValid ? _collisionOldRotation : _rotation;

            GetCollisionSpheres(
                oldWeaponSpheres, _old_pos, oldRotation, false);
            GetCollisionSpheres(
                newWeaponSpheres, _position, _rotation, false);

            const size_t sphereCount =
                std::min(oldWeaponSpheres.size(), newWeaponSpheres.size());

            for (size_t wi = 0; wi < sphereCount && !collided; ++wi)
            {
                const float weaponRadius =
                    newWeaponSpheres[wi].legacy
                        ? legacyWeaponRadiusForTarget(bct)
                        : newWeaponSpheres[wi].radius;

                if ( weaponRadius <= 0.0f )
                    continue;

                for (const TCollisionSphereWorld &targetSphere :
                     targetSpheres)
                {
                    const float radiusSum =
                        weaponRadius + targetSphere.radius;
                    const float distanceSq =
                        ypamissile_SegmentSegmentDistanceSq(
                            oldWeaponSpheres[wi].center,
                            newWeaponSpheres[wi].center,
                            targetSphere.center,
                            targetSphere.center);

                    if ( distanceSq > radiusSum * radiusSum )
                        continue;

                    vec3d compoundHitPosition;
                    float compoundHitTravel = 2.0f;
                    const bool hasCompoundHitPosition =
                        useCompoundImpactPosition &&
                        ypamissile_GetCompoundImpactPoint(
                            oldWeaponSpheres[wi].center,
                            newWeaponSpheres[wi].center,
                            weaponRadius,
                            targetSphere.center,
                            targetSphere.radius,
                            &compoundHitPosition,
                            &compoundHitTravel);

                    if ( TargetDodges(*bct) )
                        continue;
                    const bool armorPenetrates = ShouldArmorPenetrateTarget(bct);
                    float deflectEndDamageMultiplier = 1.0f;
                    if ( collisionCount == 0 && bct->HasDeflectBuff() )
                    {
                        // Armor penetration breaks Deflect outright. An over-threshold
                        // impact also breaks it, but only that ending hit receives the
                        // configured damage reduction before normal hit logic continues.
                        const bool deflectOverloaded = !bct->CanBuffDeflectEnergy(_energy);
                        if ( armorPenetrates || deflectOverloaded )
                        {
                            if ( deflectOverloaded )
                                deflectEndDamageMultiplier = bct->GetBuffDeflectEndEnergyMultiplier();
                            bct->ClearBuffDeflectCharges();
                        }
                        else
                        {
                            bct->ConsumeBuffDeflectCharge();
                            DeflectFromUnitCollision(bct, targetSphere.center, targetSphere.radius,
                                                     oldWeaponSpheres[wi].center,
                                                     newWeaponSpheres[wi].center,
                                                     weaponRadius);
                            if ( deflected )
                                *deflected = true;
                            return false;
                        }
                    }

                    if ( applyDirectDamage && armorPenetrates )
                    {
                        ApplyDirectHitToBact(bct, true, deflectEndDamageMultiplier);
                        RememberArmorPenetratedTarget(bct);
                        _mislArmorPenetrationRemaining--;
                        ApplyArmorPenetrationUnitImpactFX(
                            hasCompoundHitPosition ? &compoundHitPosition : nullptr);
                        penetrated = true;
                        collided = true;
                        break;
                    }

                    collisionSumRadius += targetSphere.radius;
                    collisionCount++;
                    collisionSumPosition += bct->GetBodyOrigin();

                    if ( useCompoundImpactPosition &&
                         hasCompoundHitPosition )
                    {
                        if ( !hasCompoundImpactPosition ||
                             compoundHitTravel < compoundImpactTravel )
                        {
                            compoundImpactPosition = compoundHitPosition;
                            compoundImpactTravel = compoundHitTravel;
                            hasCompoundImpactPosition = true;
                        }
                    }
                    else
                    {
                        // Exact contact is optional for the modern path.
                        // If it cannot be resolved, keep the safe legacy placement.
                        preserveLegacyImpactPosition = true;
                    }

                    if ( visualContact && !UsesLegacyRadiusCollision() )
                    {
                        // Find the earliest surface contact for the accepted target.
                        // Sphere declaration order still controls the gameplay collision.
                        for (size_t i = 0; i < sphereCount; ++i)
                        {
                            const float radius = newWeaponSpheres[i].legacy
                                ? legacyWeaponRadiusForTarget(bct) : newWeaponSpheres[i].radius;
                            if ( radius <= 0.0f )
                                continue;

                            for (const auto &sphere : targetSpheres)
                            {
                                vec3d point;
                                float travel;
                                if ( ypamissile_GetCompoundImpactPoint(oldWeaponSpheres[i].center,
                                         newWeaponSpheres[i].center, radius, sphere.center,
                                         sphere.radius, &point, &travel) && travel < visualContactTravel )
                                {
                                    visualContactTravel = travel;
                                    *visualContact = point;
                                }
                            }
                        }
                    }

                    if ( hitTarget && !*hitTarget )
                        *hitTarget = bct;

                    if ( applyDirectDamage )
                        ApplyDirectHitToBact(bct, true, deflectEndDamageMultiplier);
                    else
                        _mislAttachedDamageMultiplier = deflectEndDamageMultiplier;

                    collided = true;
                    break;
                }
            }
        }
        else
        {
            const float weaponRadius =
                legacyWeaponRadiusForTarget(bct);

            for (auto it = targetSpheres.rbegin();
                 it != targetSpheres.rend() && !collided; ++it)
            {
                const TCollisionSphereWorld &targetSphere = *it;
                vec3d compoundHitPosition;
                float compoundHitTravel = 2.0f;
                bool hasCompoundHitPosition = false;
                bool hitDetected = false;

                if ( useCompoundImpactPosition )
                {
                    // Precise surface contact is used only when both projectile
                    // and target are compound-only. Any legacy radius on either
                    // side keeps the original vanilla impact path below.
                    hasCompoundHitPosition =
                        ypamissile_GetCompoundImpactPoint(
                            _old_pos, _position, weaponRadius,
                            targetSphere.center, targetSphere.radius,
                            &compoundHitPosition, &compoundHitTravel);
                    hitDetected = hasCompoundHitPosition;
                }
                else
                {
                    // Preserve the original vanilla radius-vs-radius collision test.
                    vec3d to_enemy = targetSphere.center - _old_pos;
                    vec3d dist_vect = _position - _old_pos;

                    if ( to_enemy.dot(_rotation.AxisZ()) < 0.3 )
                        continue;

                    const float dist_vect_len = dist_vect.normalise();
                    const vec3d vp = dist_vect * to_enemy;
                    const float vp_len = vp.length();
                    const float to_enemy_len = to_enemy.length();

                    hitDetected =
                        targetSphere.radius + weaponRadius > vp_len &&
                        sqrt(POW2(dist_vect_len) + POW2(vp_len)) >
                            fabs(to_enemy_len - weaponRadius);
                }

                if ( !hitDetected )
                    continue;

                if ( TargetDodges(*bct) )
                    continue;
                const bool armorPenetrates = ShouldArmorPenetrateTarget(bct);
                float deflectEndDamageMultiplier = 1.0f;
                if ( collisionCount == 0 && bct->HasDeflectBuff() )
                {
                    const bool deflectOverloaded = !bct->CanBuffDeflectEnergy(_energy);
                    if ( armorPenetrates || deflectOverloaded )
                    {
                        if ( deflectOverloaded )
                            deflectEndDamageMultiplier = bct->GetBuffDeflectEndEnergyMultiplier();
                        bct->ClearBuffDeflectCharges();
                    }
                    else
                    {
                        bct->ConsumeBuffDeflectCharge();
                        DeflectFromUnitCollision(bct, targetSphere.center, targetSphere.radius,
                                                 _old_pos, _position, weaponRadius);
                        if ( deflected )
                            *deflected = true;
                        return false;
                    }
                }

                if ( applyDirectDamage && armorPenetrates )
                {
                    ApplyDirectHitToBact(bct, true, deflectEndDamageMultiplier);
                    RememberArmorPenetratedTarget(bct);
                    _mislArmorPenetrationRemaining--;
                    ApplyArmorPenetrationUnitImpactFX(
                        hasCompoundHitPosition ? &compoundHitPosition : nullptr);
                    penetrated = true;
                    collided = true;
                    break;
                }

                collisionSumRadius += targetSphere.radius;
                collisionCount++;
                collisionSumPosition += bct->GetBodyOrigin();

                if ( useCompoundImpactPosition )
                {
                    // Compound-only vs compound-only accepts the resolved surface
                    // contact and keeps the terminal impact at that exact point.
                    if ( !hasCompoundImpactPosition ||
                         compoundHitTravel < compoundImpactTravel )
                    {
                        compoundImpactPosition = compoundHitPosition;
                        compoundImpactTravel = compoundHitTravel;
                        hasCompoundImpactPosition = true;
                    }
                }
                else
                {
                    preserveLegacyImpactPosition = true;
                }

                if ( hitTarget && !*hitTarget )
                    *hitTarget = bct;

                if ( applyDirectDamage )
                    ApplyDirectHitToBact(bct, true, deflectEndDamageMultiplier);
                else
                    _mislAttachedDamageMultiplier = deflectEndDamageMultiplier;

                collided = true;
            }
        }

        if ( penetrated )
            continue;
    }

    if ( collisionCount > 0 )
    {
        if ( hasCompoundImpactPosition && !preserveLegacyImpactPosition )
        {
            // Compound-only collision uses the actual surface point. This is
            // intentionally separate from the legacy radius placement below.
            _position = compoundImpactPosition;
        }
        else
        {
            // Preserve the upstream placement whenever either side uses a legacy radius.
            _position = collisionSumPosition / (float)collisionCount;

            collisionSumRadius /= (float)collisionCount;

            if ( collisionSumRadius >= 50.0 )
            {
                vec3d posDelta = _position - _old_pos;
                float deltaLen = posDelta.length();

                if ( deltaLen < 1.0 )
                    deltaLen = 1.0;

                _position -= (posDelta / deltaLen) * collisionSumRadius;
            }
        }
    }

    return collisionCount > 0;
}

bool NC_STACK_ypamissile::CanCollideWithWeapon(
        NC_STACK_ypamissile *other)
{
    if ( !System::IniConf::GameWeaponVsWeaponCollision.Get<bool>() )
        return false;

    if (CollisionsDisabled() || !other || other->CollisionsDisabled()) return false;
    if ( !other || other == this || other == _mislEmitter )
        return false;

    if ( _owner == other->_owner )
        return false;

    if ( other->_mislEmitter == this )
        return false;

    if ( _mislClusterAge < 150 || other->_mislClusterAge < 150 )
        return false;

    if ( other->_mislEmitter == _mislEmitter &&
         (_mislClusterAge < 300 || other->_mislClusterAge < 300) )
        return false;

    if ( _status == BACT_STATUS_DEAD ||
         other->_status == BACT_STATUS_DEAD )
        return false;

    if ( (_status_flg | other->_status_flg) &
         (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2) )
        return false;

    if ( !_world || other->getBACT_pWorld() != _world )
        return false;

    // Exact legacy branch: when neither Weapon uses coll_*, keep the original
    // centre-line swept test and generic Weapon radius unchanged.
    if ( !HasManualCompoundCollision() &&
         !other->HasManualCompoundCollision() )
    {
        const float radiusSum = _radius + other->_radius;
        if ( radiusSum <= 0.0f )
            return false;

        const float distSq = ypamissile_SegmentSegmentDistanceSq(
            _old_pos, _position, other->_old_pos, other->_position);
        return distSq <= radiusSum * radiusSum;
    }

    std::vector<TCollisionSphereWorld> selfOld;
    std::vector<TCollisionSphereWorld> selfNow;
    std::vector<TCollisionSphereWorld> otherOld;
    std::vector<TCollisionSphereWorld> otherNow;

    const mat3x3 &selfOldRotation =
        _collisionOldRotationValid ? _collisionOldRotation : _rotation;
    const mat3x3 &otherOldRotation =
        other->_collisionOldRotationValid
            ? other->_collisionOldRotation
            : other->_rotation;

    GetCollisionSpheres(
        selfOld, _old_pos, selfOldRotation, false);
    GetCollisionSpheres(
        selfNow, _position, _rotation, false);
    other->GetCollisionSpheres(
        otherOld, other->_old_pos, otherOldRotation, false);
    other->GetCollisionSpheres(
        otherNow, other->_position, other->_rotation, false);

    const size_t selfCount = std::min(selfOld.size(), selfNow.size());
    const size_t otherCount = std::min(otherOld.size(), otherNow.size());

    for (size_t i = 0; i < selfCount; ++i)
    {
        for (size_t j = 0; j < otherCount; ++j)
        {
            const float radiusSum =
                selfNow[i].radius + otherNow[j].radius;
            if ( radiusSum <= 0.0f )
                continue;

            const float distSq = ypamissile_SegmentSegmentDistanceSq(
                selfOld[i].center, selfNow[i].center,
                otherOld[j].center, otherNow[j].center);
            if ( distSq <= radiusSum * radiusSum )
                return true;
        }
    }

    return false;
}
