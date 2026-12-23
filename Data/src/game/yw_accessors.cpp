// World property setters/getters and vehicle tests.
#include <cinttypes>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include "common/includes.h"
#include "game/yw.h"
#include "game/yw_internal.h"
#include "nucleus/loaders.h"
#include "gui/button.h"
#include "nucleus/amesh.h"
#include "gui/font.h"
#include "game/yparobo.h"
#include "platform/windp.h"
#include "platform/wav.h"
#include "game/yw_net.h"
#include "gui/uacommon.h"
#include "gui/root.h"
#include "gui/uamsgbox.h"
#include "common/env.h"
#include "system/inivals.h"
#include "system/gametime.h"
#include "system/framepacer.h"
#include "system/system.h"
#include "locale/locale.h"
#include "common/utils.h"
#include "common/crashdiag.h"
#include "world/energyfx.h"
#include "world/tools.h"
#include "game/yw_impl.h"
#include "game/yw_parts.h"

void NC_STACK_ypaworld::setYW_normVisLimit(int limit)
{
    _normalVizLimit = limit;
}

void NC_STACK_ypaworld::setYW_fadeLength(int len)
{
    _normalFadeLength = len;
}

void NC_STACK_ypaworld::setYW_skyVisLimit(int limit)
{
    _skyVizLimit = limit;
}

void NC_STACK_ypaworld::setYW_skyFadeLength(int len)
{
    _skyFadeLength = len;
}

void NC_STACK_ypaworld::setYW_skyHeight(int hght)
{
    _skyHeight = hght;
}

void NC_STACK_ypaworld::setYW_skyRender(int dorender)
{
    _skyRender = dorender;
    UpdateSkyHorizonRenderSectors();
}

void NC_STACK_ypaworld::setYW_doEnergyRecalc(int doRecalc)
{
    _doEnergyRecalc = doRecalc;
}

int32_t NC_STACK_ypaworld::GetSkyHorizonDistance() const
{
    const int32_t configured = System::IniConf::GfxSkyDistance.Get<int32_t>();
    return std::max<int32_t>(YW_SKY_HORIZON_DISTANCE_MIN,
                             std::min<int32_t>(YW_SKY_HORIZON_DISTANCE_MAX, configured));
}

// Distance where world effects (transient visuals, ground decals, decal smoke) must be
// fully invisible. _normalVizLimit is only a CPU-side budget; with the sky dome the
// visible world ends at the sky horizon.
float NC_STACK_ypaworld::GetEffectDrawDistance() const
{
    float limit = (float)_normalVizLimit;
    if ( _skyRender && _skyObject )
        limit = std::min(limit, (float)GetSkyHorizonDistance());
    return limit;
}

void NC_STACK_ypaworld::UpdateSkyHorizonRenderSectors()
{
    if ( !_skyRender )
    {
        setYW_visSectors(YW_RENDER_SECTORS_MAX);
        return;
    }

    const float sectorLength = World::CVSectorLength;

    // RenderGame uses a diamond-shaped (Manhattan-distance) sector window.
    // Convert the circular sky radius to the worst-case diagonal Manhattan
    // radius, then keep two additional hidden sector layers behind the dome.
    const int32_t horizonRadius = (int32_t)std::ceil(
        ((float)GetSkyHorizonDistance() / sectorLength) * 1.41421356237f);
    const int32_t safeRadius =
        horizonRadius + YW_SKY_HORIZON_SECTOR_MARGIN;

    setYW_visSectors(safeRadius * 2 + 1);
}

void NC_STACK_ypaworld::setYW_visSectors(int visSectors)
{
    _renderSectors = yw_ClampRenderSectors(visSectors);
    _normalVizLimit = yw_RenderSectorsToNormalVizLimit(_renderSectors);
}

void NC_STACK_ypaworld::setYW_userHostStation(NC_STACK_ypabact *host)
{
    if ( _userRobo && _userRobo != host )
    {
        NC_STACK_yparobo *previous = dynamic_cast<NC_STACK_yparobo *>(_userRobo);
        if ( previous )
            previous->_roboState &= ~NC_STACK_yparobo::ROBOSTATE_PLAYERROBO;
    }
    _userRobo = host;
    _playerOwner = host->_owner;
}

bool NC_STACK_ypaworld::CanShareHostUnits(const NC_STACK_ypabact *a, const NC_STACK_ypabact *b) const
{
    return !_isNetGame && a && b && a != b &&
           a->_bact_type == BACT_TYPES_ROBO && b->_bact_type == BACT_TYPES_ROBO &&
           a->_owner != World::OWNER_0 && a->_owner == b->_owner &&
           b->_energy > 0 && b->_status != BACT_STATUS_DEAD &&
           !(b->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2 | BACT_STFLAG_CLEAN));
}

NC_STACK_yparobo *NC_STACK_ypaworld::FindAlliedHost(const NC_STACK_ypabact *host) const
{
    if ( CanShareHostUnits(host, _userRobo) )
        return static_cast<NC_STACK_yparobo *>(_userRobo);
    for ( auto *candidate : _unitsList )
        if ( CanShareHostUnits(host, candidate) )
            return static_cast<NC_STACK_yparobo *>(candidate);
    return nullptr;
}

void NC_STACK_ypaworld::setYW_userVehicle(NC_STACK_ypabact *bact)
{
    if ( !CanControlUnitInSpectatorMode(bact) )
        return;

    // OpenNeoUA custom: never make an artillery shell platform the player-controlled vehicle;
    // artillery shells are commanded only from the 2D strategic map.
    if ( bact && bact->IsArtilleryShellPlatform() )
        return;

    if ( bact != _userUnit )
    {
        NC_STACK_ypabact *oldpBact = _userUnit;

        if ( oldpBact )
            _prevUnitId = oldpBact->_gid;

        _userUnit = bact;

        _vehicleTakenControlTimestamp = _timeStamp;
        _vehicleTakenCommandId = _userUnit->_commandID;
        _guiDragDefaultMouse = false;

        if ( _userUnit->_bact_type == BACT_TYPES_ROBO )
        {
            _joyIgnoreY = true;
            _joyIgnoreX = true;
        }

        FFeedback_VehicleChanged();

        if ( oldpBact )
            ypaworld_func2__sub0__sub1(this, oldpBact, _userUnit);
    }
}

void NC_STACK_ypaworld::setYW_screenW(int w)
{
    _screenSize.x = w;
}

void NC_STACK_ypaworld::setYW_screenH(int h)
{
    _screenSize.y = h;
}

void NC_STACK_ypaworld::setYW_dontRender(bool drndr)
{
    _doNotRender = drndr;
}

int NC_STACK_ypaworld::getYW_mapSizeX()
{
    return _mapSize.x;
}

int NC_STACK_ypaworld::getYW_mapSizeY()
{
    return _mapSize.y;
}

Common::Point NC_STACK_ypaworld::GetMapSize()
{
    return _mapSize;
}

int NC_STACK_ypaworld::getYW_normVisLimit()
{
    return _normalVizLimit;
}

int NC_STACK_ypaworld::getYW_fadeLength()
{
    return _normalFadeLength;
}

int NC_STACK_ypaworld::getYW_skyHeight()
{
    return _skyHeight;
}

int NC_STACK_ypaworld::getYW_skyRender()
{
    return _skyRender;
}

int NC_STACK_ypaworld::getYW_doEnergyRecalc()
{
    return _doEnergyRecalc;
}

int NC_STACK_ypaworld::getYW_visSectors()
{
    return _renderSectors;
}

NC_STACK_ypabact *NC_STACK_ypaworld::getYW_userHostStation()
{
    return _userRobo;
}

NC_STACK_ypabact *NC_STACK_ypaworld::getYW_userVehicle()
{
    return _userUnit;
}

int NC_STACK_ypaworld::getYW_lvlFinished()
{
    if ( _levelInfo.State != TLevelInfo::STATE_COMPLETED && _levelInfo.State != TLevelInfo::STATE_ABORTED )
        return 0;

    return 1;
}

int NC_STACK_ypaworld::getYW_screenW()
{
    return _screenSize.x;
}

int NC_STACK_ypaworld::getYW_screenH()
{
    return _screenSize.y;
}

TLevelInfo &NC_STACK_ypaworld::GetLevelInfo()
{
    return _levelInfo;
}

int NC_STACK_ypaworld::getYW_destroyFX()
{
    return _fxLimit;
}

NC_STACK_windp *NC_STACK_ypaworld::getYW_pNET()
{
    return _netDriver;
}

int NC_STACK_ypaworld::getYW_invulnerable()
{
    return _invulnerable;
}

// A support prototype: job_support > 0 and a mobile power generator, either its own
// power fields or a mounted gun_type = power module.
bool NC_STACK_ypaworld::IsSupportVehicleProto(int protoID)
{
    const World::TVhclProto *proto = FindVhclProto(protoID);
    if ( !proto || proto->job_support <= 0 || proto->model_id == BACT_TYPES_GUN ||
         proto->model_id == BACT_TYPES_ROBO || proto->model_id == BACT_TYPES_MISSLE )
        return false;

    auto hasPower = [](const World::TVhclProto &p)
    {
        return p.power > 0 && p.power_radius_xyz.x > 0.0 && p.power_radius_xyz.z > 0.0;
    };
    if ( hasPower(*proto) )
        return true;

    for (const World::TRoboGun &gun : proto->unit_guns)
    {
        World::TVhclProto *gunProto = FindVhclProto(gun.robo_gun_type);
        if ( gun.robo_gun_type > 0 && gunProto && hasPower(*gunProto) &&
             gunProto->initParams.Get<int32_t>(NC_STACK_ypagun::GUN_ATT_FIRETYPE, -1) == NC_STACK_ypagun::GUN_TYPE_POWER )
            return true;
    }
    return false;
}

int NC_STACK_ypaworld::TestVehicle(int protoID, int job, NC_STACK_ypabact *target, bool supportRoleLost)
{
    const World::TVhclProto &proto = _vhclProtos[ protoID ];

    // Support units are built and reused only for support (job 7) while their generator lives.
    const bool supportRole = !supportRoleLost && IsSupportVehicleProto(protoID);
    if ( job == 7 )
        return supportRole ? proto.job_support : -1;
    if ( supportRole )
        return -1;

    int legacyValue = -1;

    if ( proto.is_mimic )
    {
        switch ( job )
        {
        case 1: legacyValue = proto.job_fightrobo; break;
        case 2: legacyValue = proto.job_fighttank; break;
        case 4: legacyValue = proto.job_fighthelicopter; break;
        case 3: legacyValue = proto.job_fightflyer; break;
        case 5: return proto.job_reconnoitre;
        case 6: return proto.job_conquer;
        default:return -1;
        }
    }
    else
    {
        World::TWeapProto *wpn = proto.weapon == -1
                               ? nullptr
                               : &_weaponProtos.at(proto.weapon);

        switch ( job )
        {
        case 1:
        case 2:
        case 3:
        case 4:
            if ( (((proto.mgun_set && proto.mgun == -1) ||
                   (!proto.mgun_set && proto.mgun_shot_time <= 0)) && !wpn) ||
                 proto.model_id == BACT_TYPES_UFO )
                return -1;

            if ( job == 1 ) legacyValue = proto.job_fightrobo;
            if ( job == 2 ) legacyValue = proto.job_fighttank;
            if ( job == 3 ) legacyValue = proto.job_fightflyer;
            if ( job == 4 ) legacyValue = proto.job_fighthelicopter;
            break;

        case 5:
            return proto.job_reconnoitre;

        case 6:
            if ( !wpn || proto.model_id == BACT_TYPES_UFO )
                return -1;
            return proto.job_conquer;

        default:
            return -1;
        }
    }

    // OpenNeoUA: when AllocForce knows the concrete enemy, allow a new
    // fine-grained job_fight* to override the old coarse strategic group.
    // Legacy-only vehicles keep legacyValue; a vehicle with fine jobs gets 0
    // for any fine class it leaves out.
    if ( target )
    {
        int specificValue = 0;
        if ( World::TryGetSpecificFightJob(
                 proto, World::ResolveVehicleCombatClass(target), &specificValue) )
            return specificValue;
    }

    return legacyValue;
}
