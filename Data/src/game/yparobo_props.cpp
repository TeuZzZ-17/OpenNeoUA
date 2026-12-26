// Host station dead-time update, command lookups, prototype setup, property getters/setters and constructor.
#include <cinttypes>
#include <cstdio>
#include <cstddef>
#include <cstring>
#include "common/log.h"
#include "game/yw.h"
#include "game/yparobo.h"
#include "game/yw_net.h"
#include "fmtlib/printf.h"
#include "system/inivals.h"
#include "common/crashdiag.h"
#include "world/tools.h"
#include <cmath>
#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_set>
#include <vector>
#include <limits>
#include "game/yparobo_internal.h"
#include "game/yparobo_parts.h"

void NC_STACK_yparobo::HandBrake(update_msg *arg)
{
    NC_STACK_ypabact::HandBrake(arg);

    if ( GetHandBrakePower() <= 0.0f )
        return;

    _thraction = 0;
    _roboFlotage = _mass * 9.80665;
}

void NC_STACK_yparobo::CorrectPositionOnLand()
{
}

void NC_STACK_yparobo::DeadTimeUpdate(update_msg *arg)
{
    int a4 = getBACT_yourLastSeconds();

    if ( !(_status_flg & BACT_STFLAG_DEATH2) )
    {
        setState_msg arg78;
        arg78.newStatus = BACT_STATUS_NOPE;
        arg78.unsetFlags = 0;
        arg78.setFlags = BACT_STFLAG_DEATH2;
        SetState(&arg78);
    }

    _status_flg |= BACT_STFLAG_LAND;

    // disable_genesis (1 or at_death): the host station falls and explodes as usual but releases no death plasma.
    if ( _owner == 0 || _vp_genesis == nullptr || DisableDeathGenesis() )
    {
        if ( a4 > 0 )
            return;

        int v31 = getBACT_inputting();

        if ( v31 )
            _status_flg |= BACT_STFLAG_NORENDER;
        else
            Release();

        return;
    }

    int v33 = GetPlasmaDurationMs();

    if ( _vp_extra[0].flags & EVPROTO_FLAG_ACTIVE )
    {
        UpdateDeathPlasmaMagnet(arg->frameTime);
        _scale_time -= arg->frameTime;

        if ( _scale_time <= 0 )
        {
            _vp_extra[0].SetVP(nullptr);

            if ( a4 > 0 )
                return;

            int v30 = getBACT_inputting();

            if ( v30 )
                _status_flg |= BACT_STFLAG_NORENDER;
            else
                Release();

            return;
        }

        _vp_extra[0].scale = sqrt((float)_scale_time / (float)v33) * 0.75;

        if ( _vp_extra[0].scale < 0.0 )
            _vp_extra[0].scale = 0;

        float v16 = _maxrot * 2.0 * ((float)arg->frameTime / 1000.0);

        _vp_extra[0].rotate = mat3x3::RotateY(v16) * _vp_extra[0].rotate;

        if ( a4 <= 0 )
            _status_flg |= BACT_STFLAG_NORENDER;
    }
    else
    {
        _scale_time = v33;
        _vp_extra[0].scale = 0.75;
        _vp_extra[0].pos = _position;
        _vp_extra[0].rotate = _rotation;
        _vp_extra[0].SetVP(_vp_genesis);
        _vp_extra[0].flags |= (EVPROTO_FLAG_ACTIVE | EVPROTO_FLAG_SCALE);

        if ( _world->_isNetGame )
        {
            uamessage_startPlasma sbMsg;
            sbMsg.msgID = UAMSG_STARTPLASMA;
            sbMsg.owner = _owner;
            sbMsg.scale = 0.75;
            sbMsg.time = v33;
            sbMsg.id = _gid;
            sbMsg.pos = _position;
            sbMsg.dir = _rotation;

            _world->NetBroadcastMessage(&sbMsg, sizeof(sbMsg), true);
        }
    }
}

bool yparobo_CommanderTargets(const NC_STACK_yparobo *robo, const NC_STACK_ypabact *commander, int tgType, uint32_t commandId, const Common::Point &sector)
{
    int type = commander->_primTtype;
    vec3d pos = commander->_primTpos;
    uint32_t cmdId = commander->_primT_cmdID;

    if ( robo->_roboDockUser && commander->_commandID == robo->_roboDockUser )
    {
        type = robo->_roboDockTargetType;
        pos = robo->_roboDockTargetPos;
        cmdId = robo->_roboDockTargetCommandID;
    }
    else if ( (commander->_status_flg & BACT_STFLAG_WAYPOINT) && !(commander->_status_flg & BACT_STFLAG_WAYPOINTCCL) &&
              commander->_waypoints_count > 0 && commander->_waypoints_count <= int(std::size(commander->_waypoints)) )
    {
        // The primary target of a routed squad is only its next waypoint.
        type = commander->_m_cmdID ? BACT_TGT_TYPE_UNIT : BACT_TGT_TYPE_CELL;
        pos = commander->_waypoints[commander->_waypoints_count - 1];
        cmdId = commander->_m_cmdID;
    }

    if ( type != tgType )
        return false;
    if ( tgType == BACT_TGT_TYPE_UNIT )
        return commandId != 0 && cmdId == commandId;
    return tgType == BACT_TGT_TYPE_CELL && World::PositionToSectorID(pos) == sector;
}

int yparobo_CountCommandersTargeting(const NC_STACK_yparobo *robo, int tgType, uint32_t commandId, const Common::Point &sector)
{
    int count = 0;
    for ( const NC_STACK_ypabact *node : robo->_kidList )
    {
        // Same rule as yparobo_func128: a dying commander holds no target.
        if ( node->_status != BACT_STATUS_DEAD && !(node->_status_flg & BACT_STFLAG_DEATH1) &&
             yparobo_CommanderTargets(robo, node, tgType, commandId, sector) )
            count++;
    }
    return count;
}

void NC_STACK_yparobo::yparobo_func128(robo_arg128 *arg)
{
    arg->comm_bacto = nullptr;
    arg->comm_bact = nullptr;

    for ( NC_STACK_ypabact* &node : _kidList )
    {
        if ( !(node->_status_flg & BACT_STFLAG_DEATH1) )
        {
            int v7;

            if ( arg->flags & 1 )
            {
                if ( arg->comm_id == node->_commandID )
                {
                    arg->comm_bact = node;
                    arg->comm_bacto = node;
                    v7 = 1;
                }
                else
                {
                    v7 = 0;
                }
            }
            else
            {
                v7 = 1;
            }

            int v21;
            if ( arg->flags & 2 )
            {
                if ( _roboNewAI && (arg->tgType == BACT_TGT_TYPE_CELL || arg->prim_comm_id) )
                {
                    if ( yparobo_CommanderTargets(this, node, arg->tgType, arg->prim_comm_id, World::PositionToSectorID(arg->tgt_pos)) )
                    {
                        arg->comm_bact = node;
                        arg->comm_bacto = node;
                    }
                }
                else if ( node->_primTtype == arg->tgType || _roboDockTargetType == arg->tgType )
                {
                    Common::Point tgsec = World::PositionToSectorID(arg->tgt_pos);
                    Common::Point rbtg;

                    uint32_t v16;
                    if ( node->_commandID == _roboDockUser && _roboDockUser )
                    {
                        rbtg = World::PositionToSectorID( _roboDockTargetPos );
                        v16 = _roboDockTargetCommandID;
                    }
                    else
                    {
                        rbtg = World::PositionToSectorID( node->_primTpos );
                        v16 = node->_primT_cmdID;
                    }

                    if ( (arg->tgType == BACT_TGT_TYPE_UNIT && !arg->prim_comm_id && arg->tgt.pbact == node->_primT.pbact)
                            || (arg->tgType == BACT_TGT_TYPE_UNIT && arg->prim_comm_id != 0 && v16 == arg->prim_comm_id)
                            || (arg->tgType == BACT_TGT_TYPE_CELL && rbtg == tgsec) )
                    {
                        arg->comm_bact = node;
                        arg->comm_bacto = node;
                    }
                }
                v21 = 0;
            }
            else
            {
                v21 = 1;
            }

            int v26;
            if ( !(arg->flags & 4) )
            {
                v26 = 1;
            }
            else
            {
                if ( node->_primTtype == BACT_TGT_TYPE_CELL )
                {
                    float tx, ty;

                    if ( node->_commandID == _roboDockUser && _roboDockUser )
                    {
                        tx = _roboDockTargetPos.x;
                        ty = _roboDockTargetPos.z;
                    }
                    else
                    {
                        tx = node->_primTpos.x;
                        ty = node->_primTpos.z;
                    }
                    if ( POW2(arg->distance) > POW2(tx - arg->tgt_pos.x) + POW2(ty - arg->tgt_pos.z) )
                    {
                        arg->comm_bact = node;
                        arg->comm_bacto = node;

                        v26 = 1;
                    }
                    else
                    {
                        v26 = 0;
                    }
                }
                else
                {
                    v26 = 0;
                }
            }

            if ( v7 && v21 && v26 )
                break;
        }
    }
}

void NC_STACK_yparobo::yparobo_func129(IDVPair *arg)
{
    dprintf("MAKE ME %s\n","yparobo_func129");
}

void NC_STACK_yparobo::yparobo_func130(IDVPair *arg)
{
    dprintf("MAKE ME %s\n","yparobo_func130");
}

void NC_STACK_yparobo::yparobo_func131(IDVPair *arg)
{
    dprintf("MAKE ME %s\n","yparobo_func131");
}

size_t NC_STACK_yparobo::yparobo_func132(setTarget_msg *arg)
{
    if ( !arg->priority )
    {
        arg->tgt_type = BACT_TGT_TYPE_NONE;
        return 0;
    }

    if (_kidRef) //FIXME Think it's must be yw->_unitsList
    {
        for (NC_STACK_ypabact* &node : *_kidRef.PList())
        {
            if (arg->priority == node->_commandID)
            {
                if ( node->_status != BACT_STATUS_DEAD &&
                     (node->_owner == _owner || !node->IsIgnoredByAI()) )
                {
                    arg->priority = 0;
                    arg->tgt_type = BACT_TGT_TYPE_UNIT;
                    arg->tgt.pbact = node;
                    return 1;
                }
                else
                {
                    arg->priority = 0;
                    arg->tgt_type = BACT_TGT_TYPE_NONE;
                    return 0;
                }
            }

            for (NC_STACK_ypabact* &subnode : node->_kidList)
            {
                if (arg->priority == subnode->_commandID)
                {
                    if ( subnode->_status != BACT_STATUS_DEAD &&
                         (subnode->_owner == _owner || !subnode->IsIgnoredByAI()) )
                    {
                        arg->priority = 0;
                        arg->tgt_type = BACT_TGT_TYPE_UNIT;
                        arg->tgt.pbact = subnode;
                        return 1;
                    }
                    else
                    {
                        arg->priority = 0;
                        arg->tgt_type = BACT_TGT_TYPE_NONE;
                        return 0;
                    }
                }
            }
        }
    }

    arg->tgt_type = BACT_TGT_TYPE_NONE;
    arg->priority = 0;
    return 0;
}

int NC_STACK_yparobo::yparobo_func134__sub1(robo_arg134 *arg)
{
    int v2 = 1;

    switch(arg->field_4)
    {
    case 1:
    {
        NC_STACK_ypabact *bacto = _world->getYW_userVehicle();

        if ( bacto->_bact_type != BACT_TYPES_MISSLE )
            v2 = 1;
        else
            v2 = 0;
    }
    break;

    case 2:
    case 3:
    case 4:
        if ( arg->field_8 == stru_5B0628[ arg->field_4 ].field_0 && arg->field_C == stru_5B0628[ arg->field_4 ].field_4 )
            v2 = 0;
        else
            v2 = 1;
        break;

    case 6:
        v2 = (_clock - dword_515138[ arg->field_8 ] > 45000) || dword_515138[ arg->field_8 ] == 0;
        dword_515138[ arg->field_8 ] = _clock;
        break;

    case 7:
        v2 = 1;
        if ( arg->unit && arg->unit->_bact_type == BACT_TYPES_GUN )
        {
            NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>( arg->unit );

            if ( gun->IsRoboGun() )
                v2 = 0;
        }

        break;

    case 9:
    case 10:
    case 13:
        if ( arg->field_8 == stru_5B0628[arg->field_4].field_0 )
            v2 = 0;
        else
            v2 = 1;
        break;

    case 5:
    case 8:
    case 11:
    case 12:
    case 14:
    case 31:
    case 32:
    case 33:
    case 34:
    case 35:
        v2 = 1;
        break;

    case 18:
    case 19:
    case 40:
        // The table outlives a level while unit clocks restart from zero, so a stored time in the
        // future is stale. Messages sent without a cooldown (enemy sightings) always play.
        if ( arg->field_8 <= 0 || _clock < stru_5B0628[ arg->field_4 ].field_10 ||
             (_clock - stru_5B0628[ arg->field_4 ].field_10) > arg->field_8 )
        {
            stru_5B0628[ arg->field_4 ].field_10 = _clock;
            v2 = 1;
        }
        else
            v2 = 0;

        break;

    default:
        break;
    }

    if ( v2 )
    {
        stru_5B0628[arg->field_4].field_0 = arg->field_8;
        stru_5B0628[arg->field_4].field_4 = arg->field_C;
        stru_5B0628[arg->field_4].field_8 = arg->field_10;
    }

    return v2;
}

void NC_STACK_yparobo::ypabact_func65__sub0()
{
    if ( _beam_time )
    {
        if ( _clock - _beam_time > 2000 )
        {
            bool isNotViewBeaming = false;

            for ( NC_STACK_ypabact* &v1 : _pSector->unitsList )
            {
                if ( v1->_status == BACT_STATUS_BEAM && v1->_owner == _owner && !v1->getBACT_viewer() )
                {
                    isNotViewBeaming = true;
                    break;
                }
            }

            if ( !isNotViewBeaming )
            {
                _world->ypaworld_func168(this);

                vec3d tt = _position;

                _position = _old_pos;
                _roboYPos = _old_pos.y;

                if ( !_world->IsPlayingAsOtherFaction() &&
                     !_world->SaveGame( fmt::sprintf("save:%s/%d.fin", _world->_GameShell->UserName, _world->_levelInfo.LevelID) ) )
                    ypa_log_out("Warning, final sgm save error\n");

                _position = tt;

                if ( _world->_GameShell )
                    uaDeleteFile(_world->MissionRestartSavePath());

                _status_flg |= BACT_STFLAG_CLEAN;

                Die();
            }

        }
    }
    else
    {
        // Manual Host Station movement already brought the Robo physically
        // into the open Beam Gate sector. Keep its real position and start the
        // finish sequence there: no forced centering, no Y snap and no hidden
        // teleport. Vanilla teleport mode keeps the original sector-center snap.
        const bool manualPlayerRobo =
            _playerRoboAIBehavior && IsPlayerRobo() && _world &&
            this == _world->getYW_userHostStation();

        if ( !manualPlayerRobo )
            _position = World::SectorIDToCenterPos3( _cellId );

        for (NC_STACK_ypabact* &unit : _kidList )
        {
            unit->_status_flg |= BACT_STFLAG_CLEAN;

            for (NC_STACK_ypabact* &sub_unit : unit->_kidList )
                sub_unit->_status_flg |= BACT_STFLAG_CLEAN;
        }

        if ( !_world->IsPlayingAsOtherFaction() )
            _world->_levelInfo.Buddies.clear();

        int v15 = 0;

        for ( NC_STACK_ypabact* &bct : _pSector->unitsList )
        {
            if  ( bct->_status != BACT_STATUS_DEAD )
            {
                if ( bct->_bact_type != BACT_TYPES_ROBO && bct->_bact_type != BACT_TYPES_MISSLE && bct->_bact_type != BACT_TYPES_GUN && bct->_owner == _owner )
                {
                    vec2d temp = World::SectorIDToCenterPos2( _cellId );
                    float v17 = fabs(bct->_position.x - temp.x);
                    float v29 = fabs(bct->_position.z - temp.y);

                    if ( v17 <= 450.0 || v29 <= 450.0 )
                    {
                        bct->_status = BACT_STATUS_BEAM;

                        bct->_scale_time = 0;

                        bct->_scale_delay = v15 + 1000;
                        v15 += 400;
                    }
                }
            }
        }

        _beam_time = _clock;
    }
}

void NC_STACK_yparobo::setBACT_inputting(bool inpt)
{
    if ( inpt && _world && !_world->CanControlUnitInSpectatorMode(this) )
        return;

    NC_STACK_ypabact::setBACT_inputting(inpt);

    if ( inpt )
    {
        _world->setYW_userHostStation(this);

        _roboState |= ROBOSTATE_PLAYERROBO;
        _playerRoboAIBehavior = System::IniConf::GameRoboPlayerAIBehavior.Get<bool>();
    }
}

void NC_STACK_yparobo::setROBO_proto(World::TRoboProto *proto)
{
    for (World::TRoboGun &gun : _roboGuns)
    {
        if ( gun.gun_obj )
        {
            if ( !( gun.gun_obj->_status_flg & BACT_STFLAG_DEATH1 ) )
                gun.gun_obj->Die();

            gun.gun_obj->Release();

            gun.gun_obj = nullptr;
        }
    }

    _roboGuns = proto->guns;

    for (World::TRoboGun &gun : _roboGuns)
    {
        ypaworld_arg146 gun_req;

        gun_req.pos = _position + _rotation.Transpose().Transform(gun.pos);

        gun_req.vehicle_id = gun.robo_gun_type;

        NC_STACK_ypabact *gun_obj = _world->ypaworld_func146(&gun_req);
        NC_STACK_ypagun *gungun = dynamic_cast<NC_STACK_ypagun *>(gun_obj);

        gun.gun_obj = gun_obj;

        if ( gun_obj )
        {
            if (gungun)
            {
                gungun->ypagun_func128(gun.dir, false);

                gungun->setGUN_roboGun(1);
            }

            gun_obj->_owner = _owner;
            _world->ApplyWorkshopMountedUpgrades(gun_obj, *this);
            if (gungun)
                gungun->ApplyMountAngles(gun);
            gun_obj->_commandID = dword_5B1128;
            gun_obj->_host_station = this;
            gun_obj->InheritActiveStatusFromParent(this);
            gun_obj->_gunDisplayName = gun.robo_gun_name;

            dword_5B1128++;

            if ( _world->_isNetGame )
            {
                gun_obj->_gid |= gun_obj->_owner << 24;
                gun_obj->_commandID |= gun_obj->_owner << 24;
            }

            gun_obj->_aggr = 60;

            AddSubject(gun_obj);
        }
        else
        {
            ypa_log_out("Unable to create Robo-Gun\n");
        }
    }

    _roboDockPos = proto->dock;
    _viewer_position = proto->viewer;
    _viewer_max_up = proto->robo_viewer_max_up;
    _viewer_max_down = proto->robo_viewer_max_down;
    _viewer_max_side = proto->robo_viewer_max_side;

    setBACT_extraViewer(true);
    setBACT_alwaysRender(true);

    _roboColls = proto->coll;
}

void NC_STACK_yparobo::setROBO_epConquer(int ep)
{
    _roboEpConquer = ep;
}

void NC_STACK_yparobo::setROBO_epDefense(int ep)
{
    _roboEpDefense = ep;
}

void NC_STACK_yparobo::setROBO_epRadar(int ep)
{
    _roboEpRadar = ep;
}

void NC_STACK_yparobo::setROBO_epPower(int ep)
{
    _roboEpPower = ep;
}

void NC_STACK_yparobo::setROBO_epSafety(int ep)
{
    _roboEpSafety = ep;
}

void NC_STACK_yparobo::setROBO_commCount(int comm)
{
    dword_5B1128 = comm;
}

void NC_STACK_yparobo::setROBO_battVehicle(int batt)
{
    _roboEnergyLife = batt;
}

void NC_STACK_yparobo::setROBO_battBeam(int batt)
{
    _roboEnergyMove = batt;
}

void NC_STACK_yparobo::setROBO_fillMode(int fil)
{
    _roboFillMode = fil;
}

void NC_STACK_yparobo::setROBO_waitSway(float strength)
{
    _roboFluxStrength = strength;
}

void NC_STACK_yparobo::setROBO_waitRotate(float strength)
{
    _roboTwistStrength = strength;
}

void NC_STACK_yparobo::setROBO_epChangeplace(int ep)
{
    _roboEpChangePlace = ep;
}

void NC_STACK_yparobo::setROBO_epReconnoitre(int ep)
{
    _roboEpRecon = ep;
}

void NC_STACK_yparobo::setROBO_epRobo(int ep)
{
    _roboEpRobo = ep;
}

void NC_STACK_yparobo::setROBO_viewAngle(int angl)
{
    _viewer_rotation = mat3x3::Ident();
    _viewer_horiz_angle = angl * C_PI_180;
    _viewer_rotation = mat3x3::RotateY(_viewer_horiz_angle) * _viewer_rotation;
}

void NC_STACK_yparobo::setROBO_safDelay(int delay)
{
    _roboSafetyDelay = delay;
}

void NC_STACK_yparobo::setROBO_powDelay(int delay)
{
    _roboPowerDelay = delay;
}

void NC_STACK_yparobo::setROBO_radDelay(int delay)
{
    _roboRadarDelay = delay;
}

void NC_STACK_yparobo::setROBO_cplDelay(int delay)
{
    _roboPositionDelay = delay;
}

void NC_STACK_yparobo::setROBO_defDelay(int delay)
{
    _roboEnemyDelay = delay;
}

void NC_STACK_yparobo::setROBO_conDelay(int delay)
{
    _roboConqDelay = delay;
}

void NC_STACK_yparobo::setROBO_robDelay(int delay)
{
    _roboDangerDelay = delay;
}

void NC_STACK_yparobo::setROBO_recDelay(int delay)
{
    _roboExploreDelay = delay;
}

int NC_STACK_yparobo::getROBO_epConquer()
{
    return _roboEpConquer;
}

int NC_STACK_yparobo::getROBO_epDefense()
{
    return _roboEpDefense;
}

int NC_STACK_yparobo::getROBO_epRadar()
{
    return _roboEpRadar;
}

int NC_STACK_yparobo::getROBO_epPower()
{
    return _roboEpPower;
}

int NC_STACK_yparobo::getROBO_epSafety()
{
    return _roboEpSafety;
}

int NC_STACK_yparobo::getROBO_commCount()
{
    return dword_5B1128;
}

int NC_STACK_yparobo::getROBO_battVehicle()
{
    return _roboEnergyLife;
}

int NC_STACK_yparobo::getROBO_battBeam()
{
    return _roboEnergyMove;
}

int NC_STACK_yparobo::getROBO_fillMode()
{
    return _roboFillMode;
}

std::vector<World::TRoboGun> &NC_STACK_yparobo::GetGuns()
{
    return _roboGuns;
}

int NC_STACK_yparobo::getROBO_epChangeplace()
{
    return _roboEpChangePlace;
}

int NC_STACK_yparobo::getROBO_epReconnoitre()
{
    return _roboEpRecon;
}

int NC_STACK_yparobo::getROBO_epRobo()
{
    return _roboEpRobo;
}

int NC_STACK_yparobo::getROBO_roboState()
{
    return _roboState;
}

int NC_STACK_yparobo::getROBO_safDelay()
{
    return _roboSafetyDelay;
}

int NC_STACK_yparobo::getROBO_powDelay()
{
    return _roboPowerDelay;
}

int NC_STACK_yparobo::getROBO_radDelay()
{
    return _roboRadarDelay;
}

int NC_STACK_yparobo::getROBO_cplDelay()
{
    return _roboPositionDelay;
}

int NC_STACK_yparobo::getROBO_defDelay()
{
    return _roboEnemyDelay;
}

int NC_STACK_yparobo::getROBO_conDelay()
{
    return _roboConqDelay;
}

int NC_STACK_yparobo::getROBO_robDelay()
{
    return _roboDangerDelay;
}

int NC_STACK_yparobo::getROBO_recDelay()
{
    return _roboExploreDelay;
}

int NC_STACK_yparobo::getROBO_loadFlags()
{
    if ( ShouldUsePlayerRoboResourceTrend() )
        return _playerRoboResourceTrendLoadFlags;

    return _roboEnergyLoadFlags;
}

int NC_STACK_yparobo::getROBO_lossFlags()
{
    if ( ShouldUsePlayerRoboResourceTrend() )
        return _playerRoboResourceTrendLossFlags;

    return _roboEnergyLossFlags;
}

int NC_STACK_yparobo::getROBO_absReload()
{
    return _roboEnergyReloadPS;
}

NC_STACK_yparobo::NC_STACK_yparobo()
{
    _roboFlotage = 0.;
    _roboColls = World::rbcolls();
    _roboYPos = 0.;

    _roboTwistStrength = 0.0f;
    _roboFluxStrength = -1.0f;
    _roboState = 0;
    _roboNewAI = 0;
    _roboTimeScale = 0;

    _roboEpConquer = 0;
    _roboEpRadar = 0;
    _roboEpPower = 0;
    _roboEpDefense = 0;
    _roboEpSafety = 0;
    _roboEpRecon = 0;
    _roboEpChangePlace = 0;
    _roboEpRobo = 0;

    _roboDockEnerg = 0;
    _roboDockCnt = 0;
    _roboDockUser = 0;
    _roboDockTime = 0;
    _roboDockTargetPos = vec3d();
    _roboDockTargetBact = nullptr;
    _roboDockTargetType = 0;
    _roboDockAggr = 0;
    _roboDockTargetCommandID = 0;
    _roboDockPos = vec3d();

    _roboRadarValue = 0;
    _roboRadarCell = nullptr;
    _roboRadarCellID = 0;  //For AI
    _roboRadarCellIndex = 0;
    _roboRadarTime = 0;
    _roboRadarDelay = 0; //??

    _roboSafetyValue = 0;
    _roboSafetyCell = nullptr;  //For AI
    _roboSafetyCellID = 0;  //For AI
    _roboSafetyCellIndex = 0;
    _roboSafetyTime = 0;
    _roboSafetyDelay = 0; //??

    //Power
    _roboPowerValue = 0;
    _roboPowerCell = nullptr;  //For AI
    _roboPowerCellID = 0;  //For AI
    _roboPowerCellIndex = 0;
    _roboPowerTime = 0;
    _roboPowerPaused = false;
    _roboPowerDelay = 0; //??

    //Enemy
    _roboEnemyValue = 0;
    _roboEnemyCell = nullptr;  //For AI
    _roboEnemyCellID = 0;  //For AI
    _roboEnemyCommandID = 0;  //For AI
    _roboEnemyTime = 0;
    _roboEnemyDiv = 0;
    _roboEnemyDelay = 0; //??

    _roboConqValue = 0;
    _roboConqCell = nullptr;  //For AI
    _roboConqCellID = 0;  //For AI
    _roboConqCellIndex = 0;
    _roboConqTime = 0;
    _roboConqDelay = 0; //??

    _roboPositionValue = 0;
    _roboPositionCell = nullptr;  //For AI
    _roboPositionCellID = 0;  //For AI
    _roboPositionCellIndex = 0;  //For AI
    _roboPositionTime = 0;
    _roboPositionDelay = 0; //??
    _roboExploreValue = 0;
    _roboExploreCell = nullptr;  //For AI
    _roboExploreCellID = 0;  //For AI
    _roboExploreCellIndex = 0;  //For AI
    _roboExploreTime = 0;
    _roboExploreDelay = 0; //??
    _roboDangerValue = 0;
    _roboDangerCell = nullptr;  //For AI
    _roboDangerCellID = 0;  //For AI
    _roboDangerCommandID = 0;  //For AI
    _roboDangerTime = 0;
    _roboDangerDelay = 0; //??
    _roboVehicleCellID = 0;  //For AI
    _roboVehicleCell = nullptr;  //For AI

    _roboVehicleDuty = 0;  //For AI
    _roboVehicleCommandID = 0;  //For AI
    _roboBuildingCellID = 0;  //For AI
    _roboBuildingCell = nullptr;  //For AI
    _roboBuildingDuty = 0;  //For AI

    _roboTestEnemyTime = 0;

    _roboGuns.clear();

    _roboEnergyLife = 0; //??

    _roboEnergyMove = 0; //??

    _roboFillMode = 0;
    _roboEnergyLoadFlags = 0;
    _roboEnergyLossFlags = 0;
    ResetPlayerRoboResourceTrend();

    _roboEnergyReloadPS = 0;
    _roboBuildSpare = 0;
    _roboVehicleSpare = 0;
    _roboBeamTimePre = 0;
    _roboBeamPos = vec3d();
    _roboBeamFXTime = 0;

    _playerRoboAIBehavior = false;
    ResetPlayerMobileMove();

    for (auto &t : _roboAttackers)
    {
        t.field_0 = 0;
        t.field_4 = 0;
    }

    _roboAttackersTime = 0;
    _roboAttackersClearTime = 0;
}
