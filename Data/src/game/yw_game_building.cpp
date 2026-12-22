// Building placement in game: terrain/collision coverage checks, units crushed by buildings, construction begin/update.
// ypaworld game logic core: level loading, maps, units creation, sector ownership and per-frame world updates.
// Areas split into their own files:
//   yw_spectator.cpp ....... spectator mode and follow camera
//   yw_superitem.cpp ....... super items (custom waves, detonation, front)
//   yw_mobile_power.cpp .... power stations, mobile power generators and sector energy
//   yw_fx.cpp .............. transient visuals, chain/decoration/atmospheric FX
//   yw_render.cpp .......... rendering of sectors, fillers, sky, transient VPs and the game view
//   yw_recorder.cpp ........ replay recorder
//   yw_debug.cpp ........... debug overlays and F1 info overlay
//   yw_artillery_markers.cpp artillery shell map markers
// Shared helpers are declared in yw_game_impl.h.
#include <inttypes.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
#include <algorithm>
#include <cctype>
#include <vector>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include "common/env.h"
#include "common/includes.h"
#include "game/yw_internal.h"
#include "game/yw.h"
#include "game/yw_net.h"
#include "platform/windp.h"
#include "nucleus/loaders.h"
#include "game/yparobo.h"
#include "gui/font.h"
#include "gui/uacommon.h"
#include "system/inivals.h"
#include "system/gametime.h"
#include "system/system.h"
#include "world/spin.h"
#include "common/crashdiag.h"
#include "game/yw_game_impl.h"
#include "world/collision_shape.h"
#include "game/ypatank.h"

void NC_STACK_ypaworld::sb_0x456384(const Common::Point &cellId, int ownerid2, int blg_id, int a7)
{
    uamessage_bldVhcl bvMsg;

    cellArea &cell = _cells(cellId);
    World::TBuildingProto *bld = &_buildProtos[ blg_id ];
    TSectorDesc *sectp = &_secTypeArray[ bld->SecType ];

    int v43 = 1;

    NC_STACK_yparobo *robo = nullptr;

    if ( cell.IsGamePlaySector() )
    {
        ClearBuildingImpactFX(cellId);
        _lvlBuildingsMap(cellId) = blg_id;
        _lvlTypeMap(cellId) = bld->SecType;

        cell.type_id = bld->SecType;
        cell.energy_power = 0;
        cell.PurposeType = cellArea::PT_BUILDINGS;
        cell.SectorType = sectp->SectorType;
        cell.PurposeIndex = blg_id;
        cell.BuildingTint = bld->tint;
        cell.ParticleFXProtoId = blg_id;
        cell.ParticleFXNextTime = 0;
        cell.ParticleFXPersistentId = 0;
        cell.ParticleFXEmitterId = 0;

        int v49;

        if ( sectp->SectorType == 1 )
        {
            cell.buildings_health.fill(0);

            v49 = 1;
        }
        else
        {
            v49 = 3;
        }

        for (int yy = 0; yy < v49; yy++)
        {
            for (int xx = 0; xx < v49; xx++)
                cell.buildings_health.At(xx, yy) = sectp->SubSectors.At(xx, yy)->StartHealth;
        }

        if ( bld->ModelID == 1 )
        {
            const int power = IsPlasmaCurrencyEnabled() && IsWorkshopPlayerOwner(ownerid2) ?
                Workshop::PowerValue(bld->Power, GetBuildingLevels(blg_id).Get(Workshop::Stat::Radar)) : bld->Power;
            SetupPowerStationInfo(&cell, power, blg_id);
        }

        CellSetOwner(&cell, ownerid2);

        for( NC_STACK_ypabact * &unit: _unitsList )
        {
            if (unit->_bact_type == BACT_TYPES_ROBO && unit->_owner == ownerid2)
            {
                robo = dynamic_cast<NC_STACK_yparobo *>(unit);
                break;
            }
        }

        if ( _isNetGame )
        {
            if ( robo != _userRobo )
                v43 = 0;
        }

        if ( !a7 )
        {
            if ( robo && robo->_status != BACT_STATUS_DEAD && v43 )
            {
                NC_STACK_ypagun *commander = nullptr;

                int v39 = robo->getROBO_commCount();

                v39++;

                robo->setROBO_commCount(v39);

                size_t netMounts = 0;

                for ( size_t i = 0; i < bld->Guns.size(); i++)
                {
                    World::TBuildingProto::TGun &GunProto = bld->Guns[i];

                    if ( !GunProto.VhclID )
                        break;

                    if ( !World::IsBuildingGunPrototype(_vhclProtos, GunProto.VhclID) )
                    {
                        ypa_log_out("WARNING: building %d: sbact_vehicle %d is not a gun; mount skipped.\n", blg_id, GunProto.VhclID);
                        continue;
                    }

                    ypaworld_arg146 v33;
                    v33.vehicle_id = GunProto.VhclID;
                    v33.pos = GunProto.Pos + World::SectorIDToCenterPos3( cellId );

                    NC_STACK_ypabact *gun_obj = ypaworld_func146(&v33);
                    NC_STACK_ypagun *gunn = dynamic_cast<NC_STACK_ypagun *>(gun_obj);

                    if ( gunn )
                    {
                        gun_obj->_owner = ownerid2;
                        ApplyWorkshopBuildingGunUpgrades(gun_obj, blg_id);

                        gunn->ypagun_func128(GunProto.Dir, false);

                        setState_msg v34;
                        v34.newStatus = BACT_STATUS_CREATE;
                        v34.unsetFlags = 0;
                        v34.setFlags = 0;

                        gunn->SetStateInternal(&v34);

                        gun_obj->_scale_time = gun_obj->GetCreationTime(500);
                        gun_obj->_scale = vec3d(1.0, 1.0, 1.0);

                        gun_obj->_host_station = robo;
                        gun_obj->_commandID = v39;

                        // A newly constructed building's gameplay gun/module
                        // components are children of the owner Host Station too.
                        // Keep debuff inheritance consistent with normal vehicle
                        // production so post-infection buildings cannot spawn
                        // clean attached actors.
                        gun_obj->InheritActiveStatusFromParent(robo);

                        // The list in the message ends at the first empty entry: keep it without holes.
                        if ( _isNetGame && netMounts < std::size(bvMsg.vhcl) )
                        {
                            gun_obj->_gid |= ownerid2 << 24;

                            bvMsg.vhcl[netMounts].id = gun_obj->_gid;
                            bvMsg.vhcl[netMounts].base = GunProto.Dir;
                            bvMsg.vhcl[netMounts].pos = gun_obj->_position;
                            bvMsg.vhcl[netMounts].protoID = GunProto.VhclID;
                            netMounts++;
                        }

                        if ( commander )
                        {
                            commander->AddSubject(gunn);
                        }
                        else
                        {
                            commander = gunn;

                            robo->AddSubject(gunn);
                        }
                    }
                }

                if ( _isNetGame )
                {
                    bvMsg.msgID = UAMSG_BUILDINGVHCL;
                    bvMsg.tstamp = _timeStamp;
                    bvMsg.owner = ownerid2;

                    NetBroadcastMessage(&bvMsg, sizeof(bvMsg), true);
                }
            }
        }
    }
}

bool yw_IsBuildingTerrainCollisionPolygon(const UAskeleton::Data *skel,
                                                  const UAskeleton::Polygon &poly,
                                                  float terrainHalfExtent)
{
    if ( !skel || poly.num_vertices < 3 )
        return false;

    float minX =  1.0e30f;
    float maxX = -1.0e30f;
    float minZ =  1.0e30f;
    float maxZ = -1.0e30f;
    float maxAbsY = 0.0f;

    for (int i = 0; i < poly.num_vertices; ++i)
    {
        const int vertexID = poly.v[i];
        if ( vertexID < 0 || (size_t)vertexID >= skel->POO.size() )
            return false;

        const UAskeleton::Vertex &v = skel->POO[vertexID];
        minX = std::min(minX, (float)v.x);
        maxX = std::max(maxX, (float)v.x);
        minZ = std::min(minZ, (float)v.z);
        maxZ = std::max(maxZ, (float)v.z);
        maxAbsY = std::max(maxAbsY, std::fabs((float)v.y));
    }

    // Vanilla LEGO collision skeletons use one full-size, flat Y=0 polygon for
    // the sector surface (300x300 for a 3x3 LEGO slot, 900x900 for compact
    // single-LEGO sectors). Exclude exactly that polygon from the building
    // volume; foundations/ramps that merely touch Y=0 remain building geometry.
    constexpr float kGroundEpsilon = 0.5f;
    return maxAbsY <= kGroundEpsilon &&
           minX <= -terrainHalfExtent + kGroundEpsilon &&
           maxX >=  terrainHalfExtent - kGroundEpsilon &&
           minZ <= -terrainHalfExtent + kGroundEpsilon &&
           maxZ >=  terrainHalfExtent - kGroundEpsilon;
}

bool yw_PointCoveredByBuildingCollision(NC_STACK_skeleton *collision,
                                             const vec3d &localPoint,
                                             float terrainHalfExtent)
{
    if ( !collision )
        return false;

    UAskeleton::Data *skel = collision->GetSkelet();
    if ( !skel || skel->polygons.empty() )
        return false;

    bool hasBuildingGeometry = false;
    float minX =  1.0e30f;
    float maxX = -1.0e30f;
    float minY =  1.0e30f;
    float maxY = -1.0e30f;
    float minZ =  1.0e30f;
    float maxZ = -1.0e30f;

    for (const UAskeleton::Polygon &poly : skel->polygons)
    {
        if ( yw_IsBuildingTerrainCollisionPolygon(skel, poly, terrainHalfExtent) )
            continue;

        hasBuildingGeometry = true;
        for (int i = 0; i < poly.num_vertices; ++i)
        {
            const int vertexID = poly.v[i];
            if ( vertexID < 0 || (size_t)vertexID >= skel->POO.size() )
                continue;

            const UAskeleton::Vertex &v = skel->POO[vertexID];
            minX = std::min(minX, (float)v.x);
            maxX = std::max(maxX, (float)v.x);
            minY = std::min(minY, (float)v.y);
            maxY = std::max(maxY, (float)v.y);
            minZ = std::min(minZ, (float)v.z);
            maxZ = std::max(maxZ, (float)v.z);
        }
    }

    if ( !hasBuildingGeometry )
        return false;

    constexpr float kBoundsEpsilon = 0.25f;
    if ( localPoint.x < minX - kBoundsEpsilon || localPoint.x > maxX + kBoundsEpsilon ||
         localPoint.y < minY - kBoundsEpsilon || localPoint.y > maxY + kBoundsEpsilon ||
         localPoint.z < minZ - kBoundsEpsilon || localPoint.z > maxZ + kBoundsEpsilon )
        return false;

    // Building collision skeletons are not guaranteed to be closed solids.
    // The Stoudson/Superitem pyramid is a concrete vanilla example: a unit on
    // the ground in its central footprint has no horizontal +X wall crossing,
    // even though several roof tiers are directly above it.  Therefore the
    // primary test is "is authored building collision geometry overhead at
    // this X/Z and above this point?".  UA uses negative Y as up, so a smaller
    // local Y is above the unit.  Aircraft above the roof naturally fail this
    // test, and points outside the footprint have no polygon hit.
    vec3d verticalPoint = localPoint;
    verticalPoint.x += 0.03125f;
    verticalPoint.z += 0.0625f;

    constexpr float kPlaneEpsilon = 0.00001f;
    constexpr float kSurfaceEpsilon = 0.25f;

    for (size_t i = 0; i < skel->polygons.size(); ++i)
    {
        const UAskeleton::Polygon &poly = skel->polygons[i];
        if ( yw_IsBuildingTerrainCollisionPolygon(skel, poly, terrainHalfExtent) ||
             std::fabs(poly.B) <= kPlaneEpsilon )
            continue;

        const float y = -(poly.A * verticalPoint.x + poly.C * verticalPoint.z + poly.D) / poly.B;
        if ( y > verticalPoint.y + kSurfaceEpsilon )
            continue;

        const vec3d hitPoint(verticalPoint.x, y, verticalPoint.z);
        if ( sub_44D36C(hitPoint, (int)i, collision) )
            return true;
    }

    // Fallback for authored structures that have enclosing walls but no usable
    // roof/overhead polygon.  Closed collision shells still get the legacy
    // parity test, while the vertical test above covers open/non-manifold LEGO
    // skeletons such as the Superitem pyramid.
    vec3d rayPoint = localPoint;
    rayPoint.y += 0.03125f;
    rayPoint.z += 0.0625f;

    std::vector<float> hitX;
    hitX.reserve(8);

    constexpr float kDuplicateHitEpsilon = 0.05f;

    for (size_t i = 0; i < skel->polygons.size(); ++i)
    {
        const UAskeleton::Polygon &poly = skel->polygons[i];
        if ( yw_IsBuildingTerrainCollisionPolygon(skel, poly, terrainHalfExtent) ||
             std::fabs(poly.A) <= kPlaneEpsilon )
            continue;

        const float x = -(poly.B * rayPoint.y + poly.C * rayPoint.z + poly.D) / poly.A;
        if ( x <= rayPoint.x + kPlaneEpsilon )
            continue;

        const vec3d hitPoint(x, rayPoint.y, rayPoint.z);
        if ( !sub_44D36C(hitPoint, (int)i, collision) )
            continue;

        bool duplicate = false;
        for (float oldX : hitX)
        {
            if ( std::fabs(oldX - x) <= kDuplicateHitEpsilon )
            {
                duplicate = true;
                break;
            }
        }

        if ( !duplicate )
            hitX.push_back(x);
    }

    return (hitX.size() & 1u) != 0;
}

void NC_STACK_ypaworld::DestroyUnitsCoveredByBuilding(cellArea *cell, uint8_t buildingID)
{
    if ( !cell || buildingID >= _buildProtos.size() )
        return;

    const World::TBuildingProto &proto = _buildProtos[buildingID];
    if ( (size_t)proto.SecType >= _secTypeArray.size() )
        return;

    TSectorDesc &sector = _secTypeArray[proto.SecType];
    const int slotCount = sector.SectorType == 1 ? 1 : 3;
    const int slotOffset = sector.SectorType == 1 ? 0 : -1;
    const float terrainHalfExtent = sector.SectorType == 1 ? 450.0f : 150.0f;

    auto pointCovered = [&](const vec3d &worldPoint) -> bool
    {
        for (int y = 0; y < slotCount; ++y)
        {
            for (int x = 0; x < slotCount; ++x)
            {
                TSubSectorDesc *subSector = sector.SubSectors.At(x, y);
                if ( !subSector )
                    continue;

                const int legoID = subSector->HPModels[0];
                if ( legoID < 0 || (size_t)legoID >= _legoArray.size() )
                    continue;

                NC_STACK_skeleton *collision = _legoArray[legoID].CollisionSkelet;
                if ( !collision )
                    continue;

                vec3d legoPos = cell->CenterPos +
                        vec3d((slotOffset + x) * 300.0f, 0.0f,
                              (slotOffset + y) * 300.0f);
                legoPos.y = cell->height;

                if ( yw_PointCoveredByBuildingCollision(collision,
                                                     worldPoint - legoPos,
                                                     terrainHalfExtent) )
                    return true;
            }
        }

        return false;
    };

    // Snapshot/safe iterator is required because ModifyEnergy may immediately
    // remove a killed actor from the sector list.
    for (NC_STACK_ypabact *unit : cell->unitsList.safe_iter())
    {
        if ( !unit || unit->_status == BACT_STATUS_DEAD ||
             (unit->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2)) ||
             unit->_bact_type == BACT_TYPES_MISSLE )
            continue;

        bool covered = pointCovered(unit->_position);

        if ( !covered && !unit->HasCollisionShape() )
        {
            std::vector<NC_STACK_ypabact::TCollisionSphereWorld> spheres;
            unit->GetCollisionSpheres(spheres, unit->_position, unit->_rotation, false);

            for (const NC_STACK_ypabact::TCollisionSphereWorld &sphere : spheres)
            {
                // Test authored collision-node centers, not their broad radius.
                // This catches large/compound units actually entering the future
                // building while avoiding helicopters or vehicles merely near it.
                if ( pointCovered(sphere.center) )
                {
                    covered = true;
                    break;
                }
            }
        }

        if ( !covered )
            continue;

        bact_arg84 kill;
        kill.energy = -22000000;
        kill.unit = nullptr;
        unit->ModifyEnergy(&kill);
    }
}

void NC_STACK_ypaworld::DestroyAllGunsInSector(cellArea *cell)
{
    /*
     * Destroy all GUN units in sector
     */

    // Safe iterator, because it will call ModifyEnergy->Die for units
    for ( NC_STACK_ypabact* itUnit : cell->unitsList.safe_iter() )
    {
        int v5 = 0;

        if ( _isNetGame )
        {
            // In netgame only destroy own units
            if ( itUnit->_owner == _userUnit->_owner )
            {
                if ( itUnit->_status != BACT_STATUS_DEAD && itUnit->_status != BACT_STATUS_BEAM && itUnit->_status != BACT_STATUS_CREATE )
                {
                    if ( itUnit->_bact_type == BACT_TYPES_GUN )
                    {
                        NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>( itUnit );

                        if (!gun->IsRoboGun())
                            v5 = 1;
                    }
                }
            }
        }
        else
        {
            if ( itUnit->_status != BACT_STATUS_DEAD && itUnit->_status != BACT_STATUS_BEAM && itUnit->_status != BACT_STATUS_CREATE )
            {
                if ( itUnit->_bact_type == BACT_TYPES_GUN )
                {
                    NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>( itUnit );

                    if (!gun->IsRoboGun())
                        v5 = 1;
                }
            }
        }

        if ( v5 )
        {
            bact_arg84 v8;
            v8.energy = -22000000;
            v8.unit = nullptr;

            itUnit->ModifyEnergy(&v8);
        }
    }
}

extern int yw_GetAutomaticGenesisPitch(int energy);

int NC_STACK_ypaworld::FindPlainGroundSecType(uint8_t surfaceType)
{
    // True when the model and its children hold only sector ground (BODEN).
    std::function<bool(NC_STACK_base *, size_t &)> onlyGround = [&](NC_STACK_base *base, size_t &meshes)
    {
        if (!base) return false;
        for (const GFX::TMesh &mesh : base->Meshes)
        {
            if (!NC_STACK_base::IsSectorTerrainMesh(mesh)) return false;
            meshes++;
        }
        for (NC_STACK_base *kid : base->GetKidList())
            if (!onlyGround(kid, meshes)) return false;
        return true;
    };

    const auto isPlainGround = [&](TSectorDesc &desc)
    {
        if (desc.SectorType == 1) return false; // need the full 3x3 layout
        size_t meshes = 0;
        for (int zz = 0; zz < 3; zz++)
            for (int xx = 0; xx < 3; xx++)
            {
                const TSubSectorDesc *sub = desc.SubSectors.At(xx, zz);
                if (!sub || sub->HPModels[0] >= _legoArray.size() ||
                    !onlyGround(_legoArray[sub->HPModels[0]].Base, meshes))
                    return false;
            }
        return meshes > 0;
    };

    int anySurface = -1;
    for (size_t i = 0; i < _secTypeArray.size(); i++)
    {
        if (!isPlainGround(_secTypeArray[i])) continue;
        if (_secTypeArray[i].SurfaceType == surfaceType) return (int)i;
        if (anySurface < 0) anySurface = (int)i;
    }
    return anySurface;
}

bool NC_STACK_ypaworld::BuildingConstructBegin(cellArea *cell, uint8_t buildID, int owner, int cTime)
{
    if (!cell)
        return false;

    if (cell->IsBorder())
        return false;

    auto it = _inBuildProcess.find(cell->Id);
    if (it != _inBuildProcess.end())
        return false;

    if ( IsBuildingPlacementLimitReached(owner, buildID) )
        return false;
    CountBuildingPlacement(owner, buildID); // destroyed buildings still count
    TConstructInfo &bldProc = _inBuildProcess[cell->Id];
    bldProc.CellID = cell->CellId;
    bldProc.Time = 0;
    const float seconds = _buildProtos[buildID].building_time;
    bldProc.EndTime = seconds >= 0.0f ? (int)std::lround(seconds * 1000.0f) : cTime;
    bldProc.BuildID = buildID;
    bldProc.Owner = owner;
    if (System::IniConf::GameBuildingVisualGenesis.Get<bool>())
        bldProc.GroundSecType = FindPlainGroundSecType(_secTypeArray[_buildProtos[buildID].SecType].SurfaceType);

    cell->PurposeType = cellArea::PT_CONSTRUCTING;
    // OpenNeoUA custom: a new building levels the ground of its sector.
    ClearTerrainCratersInCell(cell->CellId);

    auto &proto = _buildProtos[buildID];
    if (proto.genesis_effects_defined && bldProc.EndTime > 0)
    {
        // Owns the carrier plus per-construction copies of the palette/shake
        // parameters: their duration is this construction (placement -> completion).
        struct TBuildingGenesisFx
        {
            TSndCarrier Carrier;
            TSndFXParam Pal;
            TSndFxPosParam Shk;
        };
        auto fx = std::shared_ptr<TBuildingGenesisFx>(new TBuildingGenesisFx(), [](TBuildingGenesisFx *owned) {
            SFXEngine::SFXe.StopCarrier(&owned->Carrier);
            delete owned;
        });
        bldProc.GenesisCarrier = std::shared_ptr<TSndCarrier>(fx, &fx->Carrier);

        proto.GenesisFX.LoadSamples();
        auto &carrier = fx->Carrier;
        // Sound 0: looping sample until completion (the deleter stops it).
        // Sound 1: palette/shake, ramping mag0 -> mag1 over the whole construction.
        carrier.Resize(2);
        carrier.Position = cell->CenterPos;
        carrier.Vector = vec3d(0.0, 0.0, 0.0);
        auto &sound = carrier.Sounds[0];
        auto &event = proto.GenesisFX;
        sound.PSample = event.MainSample.Sample ? event.MainSample.Sample->GetSampleData() : nullptr;
        sound.Volume = event.volume;
        sound.SetLoop(true);
        event.ConfigureSoundSource(sound);
        if (proto.building_time >= 0.0f || event.auto_pitch)
        {
            const int referenceEnergy = proto.building_time >= 0.0f
                ? (int)std::lround(std::min(proto.building_time, 10.0f) * 5000.0f) : proto.Energy;
            const int pitch = yw_GetAutomaticGenesisPitch(referenceEnergy);
            sound.ConfigurePitchRange(pitch, pitch);
        }

        auto &effects = carrier.Sounds[1];
        fx->Pal = event.sndPrm;
        fx->Pal.time = bldProc.EndTime;
        fx->Shk = event.sndPrm_shk;
        fx->Shk.time = bldProc.EndTime;
        if (fx->Pal.slot > 0)
        {
            effects.PPFx = &fx->Pal;
            effects.SetPFx(true);
        }
        if (fx->Shk.IsActive())
        {
            effects.PShkFx = &fx->Shk;
            effects.SetShk(true);
        }
        SFXEngine::SFXe.startSound(&carrier, 0);
        SFXEngine::SFXe.startSound(&carrier, 1);
    }

    for (NC_STACK_ypabact * &unit : _unitsList)
    {
        if ( !proto.genesis_sound_defined && unit->_bact_type == BACT_TYPES_ROBO && owner == unit->_owner )
        {
            SFXEngine::SFXe.startSound(&unit->_soundcarrier, 11);
            break;
        }
    }

    return true;
}

int ypaworld_func137__sub0__sub0(UAskeleton::Data *skl, int id, const vec3d &v, float r, vec3d &out)
{
    UAskeleton::Polygon &pg = skl->polygons[id];
    vec3d tmp(0.0, 0.0, 0.0);

    for (int i = 0; i < pg.num_vertices; i++)
    {
        int16_t idd = pg.v[i];
        tmp += static_cast<vec3d> (skl->POO[ idd ]);
    }

    vec3d tmp2 = tmp / pg.num_vertices - v;

    float v26 = tmp2.length();

    if ( v26 <= r )
        return 0;

    out = tmp2 * (r / v26) + v;

    return 1;
}

void NC_STACK_ypaworld::ypaworld_func137__sub0(ypaworld_arg137 *arg, const TSectorCollision &a2)
{
    const auto testPolygon = [&](size_t i)
    {
        const UAskeleton::Polygon &tria = a2.sklt->GetSkelet()->polygons[i];

        vec3d t0 = tria.Normal();

        float v9 = t0.dot( arg->pos2 );

        if ( v9 > 0.0 )
        {
            float v26 = -( t0.dot( arg->pos ) + tria.D) / ( t0.dot( t0 ) * arg->radius);

            if ( v26 > 0.0 && v26 <= 1.0 )
            {
                vec3d tx = arg->pos + t0 * (arg->radius * v26);

                int v27 = 0;

                vec3d v18;

                if ( ypaworld_func137__sub0__sub0(a2.sklt->GetSkelet(), i, tx, arg->radius, v18) )
                {
                    if ( sub_44D36C(v18, i, a2.sklt) )
                        v27 = 1;
                }
                else
                    v27 = 1;

                if ( v27 )
                {
                    if ( arg->coll_count < arg->coll_max )
                    {
                        int pos = arg->coll_count;

                        arg->collisions[pos].pos1 = a2.pos + tx;
                        arg->collisions[pos].pos2 = tria.Normal();

                        arg->coll_count++;
                    }
                }
            }
        }
    };

    // OpenNeoUA custom: a terrain crater surface tests only the polygons near the
    // sphere (a contact can come from a polygon centre up to two radii away).
    if ( a2.craterGrid )
    {
        const double reach = 2.0 * std::fabs(arg->radius);
        if ( a2.craterGrid->Query(arg->pos.x - reach, arg->pos.z - reach,
                                  arg->pos.x + reach, arg->pos.z + reach, testPolygon) )
            return;
    }

    for (size_t i = 0; i < a2.sklt->GetSkelet()->polygons.size(); i++)
        testPolygon(i);
}

NC_STACK_ypabact * NC_STACK_ypaworld::FindBactByCmdOwn(uint32_t commandID, char owner)
{
    for ( NC_STACK_ypabact * &robo : _unitsList )
    {
        if ( robo->_bact_type == BACT_TYPES_ROBO && robo->_owner == owner)
        {
            if ( robo->_commandID == commandID )
            {
                if ( robo->_status == BACT_STATUS_DEAD )
                    return nullptr;
                else
                    return robo;
            }
            else
            {
                for ( NC_STACK_ypabact * &unit : robo->_kidList )
                {
                    if ( unit->_commandID == commandID )
                    {
                        if ( unit->_status == BACT_STATUS_DEAD )
                            return nullptr;
                        else
                            return unit;
                    }
                }
            }
        }
    }

    return nullptr;
}

void NC_STACK_ypaworld::BuildingConstructUpdate(int dtime)
{
    for(auto it  = _inBuildProcess.begin(); it != _inBuildProcess.end(); )
    {
        TConstructInfo &bldProc = it->second;
        bldProc.Time += dtime;
        if (bldProc.GenesisCarrier)
            SFXEngine::SFXe.UpdateSoundCarrier(bldProc.GenesisCarrier.get());

        if ( bldProc.Time >= bldProc.EndTime )
        {
            cellArea &rCell = _cells( bldProc.CellID );
            rCell.PurposeType = cellArea::PT_NONE;
            rCell.PurposeIndex = 0;

            // Resolve only actors that would actually be enclosed by the new
            // building collision volume. Do this before sb_0x456384 creates
            // attached building guns/modules so those new actors are untouched.
            DestroyUnitsCoveredByBuilding(&rCell, bldProc.BuildID);

            sb_0x456384(bldProc.CellID, bldProc.Owner, bldProc.BuildID, 0);

            if ( bldProc.Owner == _userRobo->_owner )
            {
                if ( _buildProtos[ bldProc.BuildID ].ModelID )
                {
                    yw_arg159 arg159;

                    arg159.unit = _userRobo;
                    arg159.Priority = 65;

                    switch( _buildProtos[ bldProc.BuildID ].ModelID )
                    {
                        case 1:
                        arg159.MsgID = 36;
                        break;

                        case 2:
                        arg159.MsgID = 38;
                        break;

                        case 3:
                        arg159.MsgID = 37;
                        break;

                        default:
                        arg159.MsgID = 0;
                        break;
                    }

                    ypaworld_func159(&arg159);
                }
            }
            it = _inBuildProcess.erase(it);
        }
        else
            ++it;
    }
}
