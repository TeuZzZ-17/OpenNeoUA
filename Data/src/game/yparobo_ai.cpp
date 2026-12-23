// Host station AI: wishes (conquer, defence, radar, power, safety, reconnaissance), unit production and troubles.
// Split from this file:
//   yparobo_ai_production.cpp - Host station AI production: vehicle limits and costs, force allocation, conquer/defence/robo/reconnaissance builds
//   yparobo_ai_wish.cpp - Host station AI wishes, service, troubles, enemy host search, commanders and danger checks
//   yparobo_ai_world.cpp - Host station AI world scan, layer 3, squads and messages
#include <inttypes.h>
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include "common/log.h"
#include "game/yw.h"
#include "game/yparobo.h"
#include "game/yw_net.h"
#include "fmtlib/printf.h"
#include "system/inivals.h"
#include "common/crashdiag.h"
#include "world/tools.h"
#include <math.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_set>
#include <vector>
#include <limits>
#include "game/yparobo_internal.h"
#include "game/host_ai_timing.h"

void NC_STACK_yparobo::AI_layer1(update_msg *arg)
{
    if ( _status == BACT_STATUS_DEAD )
    {
        int a4 = getBACT_yourLastSeconds();
        a4 -= arg->frameTime;
        setBACT_yourLastSeconds(a4);
    }

    _airconst = _airconst_static;

    _soundcarrier.Sounds[0].Pitch = _soundcarrier.Sounds[0].PitchBase;
    _soundcarrier.Sounds[0].Volume = _volume;
    if ( _playerRoboAIBehavior )
        ResetPlayerMobileCockpitPitch();

    for (World::TRoboGun &gun : _roboGuns)
    {
        if (gun.gun_obj)
            gun.gun_obj->_owner = _owner;
    }

    EnergyInteract(arg);

    if ( _primTtype == BACT_TGT_TYPE_CELL )
        _target_vec = _primTpos - _position;
    else if ( _primTtype != BACT_TGT_TYPE_UNIT )
        _target_vec = vec3d(0.0, 0.0, 0.0);

    int v9 = getBACT_inputting();

    if ( v9 )
        User_layer(arg);
    else
        AI_layer3(arg);
}

void NC_STACK_yparobo::AI_doMove(update_msg *arg)
{
    move_msg arg74;

    yparobo_func70__sub2__sub0();

    float v49 = arg->frameTime / 1000.0;

    _roboFlotage = _mass * 9.80665;

    if ( _target_dir.y < -0.7 )
        _roboFlotage = _mass * 3.0 * 9.80665;

    if ( _target_dir.y > 0.7 )
        _roboFlotage = _mass * 0.91 * 9.80665;

    float v39;
    if ( _primTtype )
        v39 = _target_vec.XZ().length();
    else
        v39 = 0.0;

    if ( v39 >= 100.0 )
    {
        if ( _status_flg & BACT_STFLAG_UPWRD )
        {
            _airconst *= 3.0;

            _roboFlotage = _mass * 2.5 * 9.80665;
            _thraction = 0;

            float v38 = 1.0 - v49 * 4.0;
            if ( v38 < 0.0 )
                v38 = 0.1;

            _fly_dir_length *= v38;
        }
        else if ( _primTtype )
        {
            _thraction = _force;
        }
        else
        {
            _thraction = 0;
        }

        if ( !(_status_flg & BACT_STFLAG_UPWRD) )
        {
            float v52 = _rotation.AxisZ().XZ().length();
            float v51 = _target_dir.XZ().length();

            if ( v52 <= 0.0001 || v51 <= 0.0001 )
            {
                _slider_time = 0;
                _status_flg &= ~BACT_STFLAG_XLEFT;
            }
            else
            {
                float v47 = _target_dir.XZ().dot( _rotation.AxisZ().XZ() ) / (v51 * v52);

                float v23 = clp_acos(v47);

                float v24 = fabs(v23);

                if ( v24 >= 0.001 )
                {
                    float mxx = v49 * _maxrot;

                    if ( v24 > mxx )
                        v23 = mxx;

                    if ( _rotation.AxisZ().XZ().cross( _target_dir.XZ() ) < 0.0 )
                        v23 = -v23;

                    float v28;

                    if ( v23 <= 0.0 )
                    {
                        if ( !(_status_flg & BACT_STFLAG_XLEFT) || !_slider_time )
                            _slider_time = arg->gTime;

                        v28 = (arg->gTime - _slider_time) * 0.9 * 0.001 + 0.1;
                        _status_flg |= BACT_STFLAG_XLEFT;
                    }
                    else
                    {
                        if ( _status_flg & BACT_STFLAG_XLEFT || !_slider_time )
                            _slider_time = arg->gTime;

                        v28 = (arg->gTime - _slider_time) * 0.9 * 0.001 + 0.1;
                        _status_flg &= ~BACT_STFLAG_XLEFT;
                    }

                    if ( v28 > 1.0 )
                        v28 = 1.0;

                    v23 *= v28;

                    sub_4A10E8(v23);
                }
            }
        }

        arg74.field_0 = v49;
        arg74.flag = 0;
        arg74.vec = _target_vec.X0Z() / v39;
    }
    else
    {
        _thraction = 0;

        if ( fabs(_fly_dir.x * _fly_dir_length) <= 0.1 && fabs(_fly_dir.z * _fly_dir_length) <= 0.1 )
        {
            if ( !(_roboState & ROBOSTATE_BUILDRADAR) &&
                    !(_roboState & ROBOSTATE_BUILDPOWER) &&
                    !(_roboState & ROBOSTATE_BUILDSAFE) )
            {
                bool v14 = yparobo_func70__sub2__sub1();

                if ( v14 && _roboWFlags & 1 )
                {
                    float v18;
                    if ( _status_flg & BACT_STFLAG_UPWRD )
                        v18 = _mass * 1.5;
                    else
                        v18 = _mass * 0.82;

                    _roboFlotage = v18 * 9.80665;
                }
                else
                {
                    if ( fabs(_target_dir.y) < 0.7 )
                        _fly_dir_length *= 0.35;
                }

                // robo_does_flux must stay unchanged: it is useful for the
                // final settling motion when the player Host Station uses
                // AI-style movement. Only robo_does_twist is suppressed while
                // the player is directly inside the Host Station or one of its
                // attached guns, because that rotates the camera/view.
                if ( v14 && (_roboWFlags & 2) && !IsPlayerDirectlyControllingThisRobo() )
                {
                    sub_4A1014(_maxrot * 0.3 * v49);
                }
            }
        }
        else
        {
            _airconst *= 3.0;
            _fly_dir_length *= 0.8;

            if ( fabs(_fly_dir.x * _fly_dir_length) < 0.1 && fabs(_fly_dir.z * _fly_dir_length) < 0.1 )
            {
                _fly_dir.z = 0;
                _fly_dir.x = 0;

                setTarget_msg v34;
                v34.tgt_type = BACT_TGT_TYPE_NONE;
                v34.priority = 0;
                SetTarget(&v34);
            }
        }
        arg74.vec = vec3d(0.0, 0.0, 0.0);
        arg74.flag = 0;
        arg74.field_0 = v49;
    }

    Move(&arg74);
}

int NC_STACK_yparobo::FindBestBldRadar()
{
    int id = -1;
    int power = 0;
    int i = 0;

    for (const World::TBuildingProto &proto : _world->GetBuildProtos())
    {
        if ( proto.EnableMask & (1 << _owner) )
        {
            if ( proto.ModelID == 2 )
            {
                if ( (_roboBuildSpare + _energy - _energy_max * 0.2) > proto.Energy )
                {
                    int protoPow = proto.Power;

                    for (const World::TBuildingProto::TGun &gun : proto.Guns)
                    {
                        if ( gun.VhclID )
                            protoPow += 10;
                    }

                    if ( protoPow > power )
                    {
                        power = protoPow;
                        id = i;
                    }
                }
            }
        }

        i++;
    }

    return id;
}

void NC_STACK_yparobo::sub_4F4FF4(int sectID, setTarget_msg *parg67)
{
    Common::Point pt(sectID % _wrldSectors.x, sectID / _wrldSectors.x);

    if ( _cellId == pt )
    {
        if ( pt.x >= 2 )
            pt.x--;
        else
            pt.x++;
    }
    else
    {
        if ( pt.x > _cellId.x )
            pt.x--;
        if ( pt.x < _cellId.x )
            pt.x++;

        if ( pt.y > _cellId.y )
            pt.y--;
        if ( pt.y < _cellId.y )
            pt.y++;
    }

    parg67->tgt_type = BACT_TGT_TYPE_CELL;
    parg67->priority = 0;
    parg67->tgt_pos = World::SectorIDToCenterPos3( pt );
}

// In a network game the others have to hear about a building, no matter who starts it.
bool NC_STACK_yparobo::StartBuilding(int buildingID, const Common::Point &cell)
{
    ypaworld_arg148 arg148;
    arg148.owner = _owner;
    arg148.blg_ID = buildingID;
    arg148.CellId = cell;
    arg148.field_C = 0;
    arg148.field_18 = 0;

    if ( !_world->ypaworld_func148(&arg148) )
        return false;

    if ( _world->_isNetGame )
    {
        uamessage_startBuild sbMsg;
        sbMsg.msgID = UAMSG_STARTBUILD;
        sbMsg.owner = _owner;
        sbMsg.bproto = buildingID;
        sbMsg.sec_x = cell.x;
        sbMsg.sec_y = cell.y;

        _world->NetBroadcastMessage(&sbMsg, sizeof(sbMsg), true);
    }

    return true;
}

void NC_STACK_yparobo::buildRadar(update_msg *arg)
{
    Common::Point pt( _roboBuildingCellID % _wrldSectors.x, _roboBuildingCellID / _wrldSectors.x );

    float v35 = arg->frameTime * 0.001;

    if ( _world->SectorAt(_roboBuildingCellID).PurposeType != cellArea::PT_NONE )
    {
        setTarget_msg arg67;
        arg67.tgt_type = BACT_TGT_TYPE_NONE;
        arg67.priority = 0;

        SetTarget(&arg67);
        _roboBuildingDuty = 0;
    }
    else
    {
        int build_id = FindBestBldRadar();

        if ( build_id == -1 )
        {
            setTarget_msg arg67;
            arg67.tgt_type = BACT_TGT_TYPE_NONE;
            arg67.priority = 0;

            SetTarget(&arg67);
            _roboBuildingDuty = 0;
        }
        else
        {
            Common::Point dist = _cellId.AbsDistance( pt );
            if ( dist.x > 1 || dist.y > 1 ) // More than one sector distance
            {
                setTarget_msg arg67;
                sub_4F4FF4(_roboBuildingCellID, &arg67);

                arg67.tgt_type = BACT_TGT_TYPE_CELL_IND;

                SetTarget(&arg67);
            }
            else if ( dist ) // Not null distance (1 sector distance)
            {
                setTarget_msg arg67;
                arg67.tgt_type = BACT_TGT_TYPE_NONE;
                arg67.priority = 0;
                SetTarget(&arg67);

                vec2d t = World::SectorIDToCenterPos2( pt ) - _position.XZ();

                t.normalise();

                float v41 = t.dot( _rotation.AxisZ().XZ() );

                if ( v41 <= 0.9 )
                {
                    float a2 = clp_acos(v41);

                    if ( t.cross( _rotation.AxisZ().XZ() ) > 0.0 )
                        a2 = -a2;

                    if ( a2 < -_maxrot * v35 )
                        a2 = -_maxrot * v35;

                    if ( a2 > _maxrot * v35 )
                        a2 = _maxrot * v35;

                    sub_4A10E8(a2);
                }
                else
                {
                    if ( StartBuilding(build_id, pt) )
                    {
                        const World::TBuildingProto &proto = _world->GetBuildProtos().at(build_id);

                        if ( _roboBuildSpare >= proto.Energy )
                        {
                            _roboBuildSpare -= proto.Energy;
                        }
                        else
                        {
                            _energy -= proto.Energy - _roboBuildSpare;
                            _roboBuildSpare = 0;
                        }

                        _roboBuildingDuty = 0;

                        if ( _roboNewAI )
                            _roboRadarDelay = HostAI::Cooldown(_roboTimeScale, _roboEpRadar);
                    }
                    else
                    {
                        setTarget_msg arg67_1;
                        arg67_1.tgt_type = BACT_TGT_TYPE_NONE;
                        arg67_1.priority = 0;

                        SetTarget(&arg67_1);

                        _roboBuildingDuty = 0;
                    }
                }
            }
            else
            {
                setTarget_msg arg67;

                sub_4F4FF4(_roboBuildingCellID, &arg67);

                arg67.tgt_type = BACT_TGT_TYPE_CELL_IND;

                SetTarget(&arg67);
            }
        }
    }
}

int NC_STACK_yparobo::FindBestBldPowerStation()
{
    int id = -1;
    int power = 0;
    int i = 0;

    // A skilled station that has none spends whatever it has.
    const double budget = _roboSkilled && NeedsPower() ?
        _roboBuildSpare + _roboVehicleSpare + _energy - _energy_max * 0.05 :
        _roboBuildSpare + _energy - _energy_max * 0.2;

    for (const World::TBuildingProto &proto : _world->GetBuildProtos())
    {
        if ( proto.EnableMask & (1 << _owner) )
        {
            if ( proto.ModelID == 1 )
            {
                if ( budget > proto.Energy )
                {
                    int protoPow = proto.Power;

                    for (const World::TBuildingProto::TGun &gun : proto.Guns)
                    {
                        if ( gun.VhclID )
                            protoPow += 10;
                    }

                    if ( protoPow > power )
                    {
                        power = protoPow;
                        id = i;
                    }
                }
            }
        }
        i++;
    }

    return id;
}

void NC_STACK_yparobo::buildPower(update_msg *arg)
{
    Common::Point pt(_roboBuildingCellID % _wrldSectors.x, _roboBuildingCellID / _wrldSectors.x);

    float v38 = arg->frameTime * 0.001;

    if ( _world->SectorAt( _roboBuildingCellID ).PurposeType != cellArea::PT_NONE )
    {
        setTarget_msg arg67;
        arg67.tgt_type = BACT_TGT_TYPE_NONE;
        arg67.priority = 0;
        SetTarget(&arg67);

        _roboBuildingDuty = 0;
    }
    else
    {
        yw_arg176 arg176;
        arg176.owner = _owner;
        _world->ypaworld_func176(&arg176);

        if ( _world->SectorAt( _roboBuildingCellID ).energy_power != 255 && ( arg176.field_4 >= 0.9 || arg176.field_4 <= 0.001) )
        {
            int bldid = FindBestBldPowerStation();

            if ( bldid == -1 )
            {
                setTarget_msg arg67;
                arg67.tgt_type = BACT_TGT_TYPE_NONE;
                arg67.priority = 0;
                SetTarget(&arg67);
                _roboBuildingDuty = 0;
            }
            else
            {
                Common::Point dist = _cellId.AbsDistance( pt );
                if ( dist.x > 1 || dist.y > 1 ) // More than one sector distance
                {
                    setTarget_msg arg67;
                    sub_4F4FF4(_roboBuildingCellID, &arg67);
                    arg67.tgt_type = BACT_TGT_TYPE_CELL_IND;
                    SetTarget(&arg67);
                }
                else if ( dist ) // Not null distance (1 sector distance)
                {
                    setTarget_msg arg67;
                    arg67.tgt_type = BACT_TGT_TYPE_NONE;
                    arg67.priority = 0;
                    SetTarget(&arg67);

                    vec2d t = World::SectorIDToCenterPos2( pt ) - _position.XZ();

                    t.normalise();

                    float v44 = t.dot( _rotation.AxisZ().XZ() );

                    if ( v44 <= 0.9 )
                    {
                        float a2 = clp_acos(v44);

                        if ( t.cross( _rotation.AxisZ().XZ() ) > 0.0 )
                            a2 = -a2;

                        if ( a2 < -_maxrot * v38 )
                            a2 = -_maxrot * v38;

                        if ( a2 > _maxrot * v38 )
                            a2 = _maxrot * v38;

                        sub_4A10E8(a2);
                    }
                    else
                    {
                        if ( StartBuilding(bldid, pt) )
                        {
                            const World::TBuildingProto &proto = _world->GetBuildProtos().at(bldid);

                            if ( _roboSkilled && NeedsPower() )
                            {
                                const int more = std::clamp(proto.Energy - _roboBuildSpare, 0, _roboVehicleSpare);
                                _roboVehicleSpare -= more;
                                _roboBuildSpare += more;
                            }

                            if ( _roboBuildSpare >= proto.Energy )
                            {
                                _roboBuildSpare -= proto.Energy;
                            }
                            else
                            {
                                _energy -= proto.Energy - _roboBuildSpare;
                                _roboBuildSpare = 0;
                            }

                            _roboBuildingDuty = 0;

                            if ( _roboNewAI )
                                _roboPowerDelay = HostAI::Cooldown(_roboTimeScale, _roboEpPower);
                        }
                        else
                        {
                            setTarget_msg arg67_1;
                            arg67_1.tgt_type = BACT_TGT_TYPE_NONE;
                            arg67_1.priority = 0;
                            SetTarget(&arg67_1);
                            _roboBuildingDuty = 0;
                        }
                    }
                }
                else
                {
                    setTarget_msg arg67;
                    sub_4F4FF4(_roboBuildingCellID, &arg67);
                    arg67.tgt_type = BACT_TGT_TYPE_CELL_IND;
                    SetTarget(&arg67);
                }
            }
        }
        else
        {
            setTarget_msg arg67;
            arg67.tgt_type = BACT_TGT_TYPE_NONE;
            arg67.priority = 0;
            SetTarget(&arg67);
            _roboBuildingDuty = 0;
        }
    }
}

int NC_STACK_yparobo::FindBestBldDefenceCenter()
{
    int id = -1;
    int power = 0;
    int i = 0;

    for (const World::TBuildingProto &proto : _world->GetBuildProtos())
    {
        if ( proto.EnableMask & (1 << _owner) )
        {
            if ( proto.ModelID == 3 )
            {
                if ( (_roboBuildSpare + _energy - _energy_max * 0.2) > proto.Energy )
                {
                    int protoPow = proto.Power;

                    for (const World::TBuildingProto::TGun &gun : proto.Guns)
                    {
                        if ( gun.VhclID )
                            protoPow += 10;
                    }

                    if ( protoPow > power )
                    {
                        power = protoPow;
                        id = i;
                    }
                }
            }
        }
        i++;
    }

    return id;
}

void NC_STACK_yparobo::buildSafe(update_msg *arg)
{
    // Copy of sub4_sub0 with minor changes
    Common::Point pt(_roboBuildingCellID % _wrldSectors.x, _roboBuildingCellID / _wrldSectors.x);

    float v35 = arg->frameTime * 0.001;

    if ( _world->SectorAt( _roboBuildingCellID ).PurposeType != cellArea::PT_NONE )
    {
        setTarget_msg arg67;
        arg67.tgt_type = BACT_TGT_TYPE_NONE;
        arg67.priority = 0;

        SetTarget(&arg67);
        _roboBuildingDuty = 0;
    }
    else
    {
        int build_id = FindBestBldDefenceCenter();

        if ( build_id == -1 )
        {
            setTarget_msg arg67;
            arg67.tgt_type = BACT_TGT_TYPE_NONE;
            arg67.priority = 0;

            SetTarget(&arg67);
            _roboBuildingDuty = 0;
        }
        else
        {
            Common::Point dist = _cellId.AbsDistance( pt );
            if ( dist.x > 1 || dist.y > 1 ) // More than one sector distance
            {
                setTarget_msg arg67;
                sub_4F4FF4(_roboBuildingCellID, &arg67);

                arg67.tgt_type = BACT_TGT_TYPE_CELL_IND;

                SetTarget(&arg67);
            }
            else if ( dist ) // Not null distance (1 sector distance)
            {
                setTarget_msg arg67;
                arg67.tgt_type = BACT_TGT_TYPE_NONE;
                arg67.priority = 0;
                SetTarget(&arg67);

                vec2d t = World::SectorIDToCenterPos2( pt ) - _position.XZ();

                t.normalise();

                float v41 = t.dot( _rotation.AxisZ().XZ() );

                if ( v41 <= 0.9 )
                {
                    float a2 = clp_acos(v41);

                    if ( t.cross( _rotation.AxisZ().XZ() ) > 0.0 )
                        a2 = -a2;

                    if ( a2 < -_maxrot * v35 )
                        a2 = -_maxrot * v35;

                    if ( a2 > _maxrot * v35 )
                        a2 = _maxrot * v35;

                    sub_4A10E8(a2);
                }
                else
                {
                    if ( StartBuilding(build_id, pt) )
                    {
                        const World::TBuildingProto &proto = _world->GetBuildProtos().at(build_id);

                        if ( _roboBuildSpare >= proto.Energy )
                        {
                            _roboBuildSpare -= proto.Energy;
                        }
                        else
                        {
                            _energy -= proto.Energy - _roboBuildSpare;
                            _roboBuildSpare = 0;
                        }

                        _roboBuildingDuty = 0;

                        if ( _roboNewAI )
                            _roboSafetyDelay = HostAI::Cooldown(_roboTimeScale, _roboEpSafety);
                    }
                    else
                    {
                        setTarget_msg arg67_1;
                        arg67_1.tgt_type = BACT_TGT_TYPE_NONE;
                        arg67_1.priority = 0;

                        SetTarget(&arg67_1);

                        _roboBuildingDuty = 0;
                    }
                }
            }
            else
            {
                setTarget_msg arg67;

                sub_4F4FF4(_roboBuildingCellID, &arg67);

                arg67.tgt_type = BACT_TGT_TYPE_CELL_IND;

                SetTarget(&arg67);
            }

        }
    }
}

void NC_STACK_yparobo::changePlace()
{
    Common::Point pt(_roboBuildingCellID % _wrldSectors.x, _roboBuildingCellID / _wrldSectors.x);

    if ( _world->IsGamePlaySector(pt) )
    {
        float v12 = _cellId.LengthTo<float>( pt );

        if ( v12 >= 0.1 )
        {
            setTarget_msg arg67;
            arg67.tgt_type = BACT_TGT_TYPE_CELL_IND;
            arg67.priority = 0;
            arg67.tgt_pos = World::SectorIDToCenterPos3( pt );

            SetTarget(&arg67);
        }
        else
        {
            _roboSafetyCellID = 0;
            _roboSafetyValue = 0;
            _roboSafetyCellIndex = 0;
            _roboPositionCellID = 0;
            _roboRadarCellID = 0;
            _roboPowerCellID = 0;
            _roboPositionValue = 0;
            _roboRadarValue = 0;
            _roboPowerValue = 0;
            _roboPositionCellIndex = 0;
            _roboRadarCellIndex = 0;
            _roboPowerCellIndex = 0;

            _roboBuildingDuty = 0;

            _roboState &= ~(ROBOSTATE_READYRADAR | ROBOSTATE_READYPOWER
                                 | ROBOSTATE_READYSAFE | ROBOSTATE_FOUNDPLACE);

            setTarget_msg arg67;
            arg67.tgt_type = BACT_TGT_TYPE_NONE;
            arg67.priority = 0;
            SetTarget(&arg67);

            if ( _roboNewAI )
                _roboPositionDelay = HostAI::Cooldown(_roboTimeScale, _roboEpChangePlace);
        }
    }
    else
    {
        _roboBuildingDuty = 0;
    }
}
