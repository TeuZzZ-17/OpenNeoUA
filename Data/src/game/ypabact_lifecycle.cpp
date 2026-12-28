// Targets, subjects, state requests, renewal, creation/beaming time updates, sector visibility and network updates.
#include "game/ypabact_internal.h"
#include "system/gametime.h"
#include "game/ypabact_parts.h"

void NC_STACK_ypabact::SetTarget(setTarget_msg *arg)
{
    _assess_time = 0;
    yw_130arg arg130;

    constexpr float CurSectrLength = World::CVSectorLength + 10.0;

    if ( _status_flg & BACT_STFLAG_DEATH1 && arg->tgt_type == BACT_TGT_TYPE_UNIT )
    {
        ypa_log_out("ALARM!!! bact-settarget auf logische Leiche owner %d, class %d, prio %d\n", _owner, _bact_type, arg->priority);
    }
    else if ( arg->priority )
    {
        if ( arg->tgt_type != BACT_TGT_TYPE_UNIT || _secndTtype != BACT_TGT_TYPE_UNIT ||
             arg->tgt.pbact != _secndT.pbact )
            _debuffRetargetGid = 0;
        if ( _secndTtype == BACT_TGT_TYPE_UNIT )
            _secndT.pbact->DeleteAttacker(this, 1);

        switch ( arg->tgt_type )
        {
        case BACT_TGT_TYPE_CELL:
        case BACT_TGT_TYPE_CELL_IND:
            _secndTtype = BACT_TGT_TYPE_CELL;

            arg130.pos_x = arg->tgt_pos.x;
            arg130.pos_z = arg->tgt_pos.z;

            if ( arg130.pos_x < CurSectrLength )
                arg130.pos_x = CurSectrLength;

            if ( arg130.pos_x > _wrldSize.x - CurSectrLength )
                arg130.pos_x = _wrldSize.x - CurSectrLength;

            if ( arg130.pos_z > -CurSectrLength )
                arg130.pos_z = -CurSectrLength;

            if ( arg130.pos_z < _wrldSize.y + CurSectrLength )
                arg130.pos_z = _wrldSize.y + CurSectrLength;

            if ( _world->GetSectorInfo(&arg130) )
            {
                _secndT.pcell = arg130.pcell;
                _sencdTpos.x = arg130.pos_x;
                _sencdTpos.z = arg130.pos_z;
                _sencdTpos.y = arg130.pcell->height;
            }
            else
            {
                _secndTtype = BACT_TGT_TYPE_NONE;
                _secndT.pcell = nullptr;
            }
            break;

        case BACT_TGT_TYPE_UNIT:
        case BACT_TGT_TYPE_UNIT_IND:
            _secndT.pbact = arg->tgt.pbact;
            _secndTtype = BACT_TGT_TYPE_UNIT;

            if ( _secndT.pbact )
            {
                if ( _secndT.pbact->_status_flg & BACT_STFLAG_DEATH1 )
                {
                    ypa_log_out("totes vehicle als nebenziel, owner %d, class %d\n", arg->tgt.pbact->_owner, arg->tgt.pbact->_bact_type);
                    _secndTtype = BACT_TGT_TYPE_NONE;
                }
                else
                {
                    _sencdTpos = _secndT.pbact->_position;
                    _secndT.pbact->AddAttacker(this, 1);
                }
            }
            else
            {
                ypa_log_out("Yppsn\n");
                _secndTtype = BACT_TGT_TYPE_NONE;
            }
            break;

        case BACT_TGT_TYPE_FRMT:
            _secndTtype = BACT_TGT_TYPE_FRMT;
            _sencdTpos = arg->tgt_pos;
            break;

        case BACT_TGT_TYPE_NONE:
            _secndT.pbact = nullptr;
            _secndTtype = BACT_TGT_TYPE_NONE;
            break;

        default:
            _secndTtype = arg->tgt_type;
            break;
        }
    }
    else
    {
        if ( _primTtype == BACT_TGT_TYPE_UNIT )
            _primT.pbact->DeleteAttacker(this, 0);

        switch ( arg->tgt_type )
        {
        case BACT_TGT_TYPE_CELL:
        case BACT_TGT_TYPE_CELL_IND:
            _primT_cmdID = 0;
            _primTtype = BACT_TGT_TYPE_CELL;

            arg130.pos_x = arg->tgt_pos.x;
            arg130.pos_z = arg->tgt_pos.z;

            if ( arg130.pos_x < CurSectrLength )
                arg130.pos_x = CurSectrLength;

            if ( arg130.pos_x > _wrldSize.x - CurSectrLength )
                arg130.pos_x = _wrldSize.x - CurSectrLength;

            if ( arg130.pos_z > -CurSectrLength )
                arg130.pos_z = -CurSectrLength;

            if ( arg130.pos_z < _wrldSize.y + CurSectrLength )
                arg130.pos_z = _wrldSize.y + CurSectrLength;

            if ( _world->GetSectorInfo(&arg130) )
            {
                _primT.pcell = arg130.pcell;
                _primTpos.x = arg130.pos_x;
                _primTpos.z = arg130.pos_z;
                _primTpos.y = arg130.pcell->height;
            }
            else
            {
                _primTtype = BACT_TGT_TYPE_NONE;
                _primT.pcell = nullptr;
            }
            break;

        case BACT_TGT_TYPE_UNIT:
        case BACT_TGT_TYPE_UNIT_IND:
            _primT.pbact = arg->tgt.pbact;
            _primTtype = BACT_TGT_TYPE_UNIT;

            if ( _primT.pbact )
            {
                if ( _primT.pbact->_status_flg & BACT_STFLAG_DEATH1 )
                {
                    ypa_log_out("totes vehicle als hauptziel, owner %d, class %d - ich bin class %d\n", arg->tgt.pbact->_owner, arg->tgt.pbact->_bact_type, _bact_type);
                    _primTtype = BACT_TGT_TYPE_NONE;
                    return;
                }

                _primTpos = _primT.pbact->_position;

                _primT.pbact->AddAttacker(this, 0);

                _primT_cmdID = arg->tgt.pbact->_commandID;
            }
            else
            {
                ypa_log_out("PrimT. without a pointer\n");
                _primTtype = BACT_TGT_TYPE_NONE;
            }
            break;

        case BACT_TGT_TYPE_FRMT:
            _primTtype = BACT_TGT_TYPE_FRMT;
            _primT_cmdID = 0;
            _primTpos = arg->tgt_pos;
            break;

        case BACT_TGT_TYPE_NONE:
            _primT.pbact = nullptr;
            _waypoints_count = 0;
            _primTtype = BACT_TGT_TYPE_NONE;
            _status_flg &= ~BACT_STFLAG_WAYPOINT;
            break;

        case BACT_TGT_TYPE_DRCT:
            _target_dir = arg->tgt_pos;
            _primTtype = BACT_TGT_TYPE_DRCT;
            _primT.pbact = nullptr;
            _primT_cmdID = 0;
            break;

        default:
            _primTtype = arg->tgt_type;
            break;
        }

        if ( arg->tgt_type == BACT_TGT_TYPE_CELL || arg->tgt_type == BACT_TGT_TYPE_UNIT )
        {
            for ( NC_STACK_ypabact* &node : _kidList )
            {
                if ( node->_status != BACT_STATUS_DEAD)
                {
                    node->SetTarget(arg);
                    if ( !(_status_flg & BACT_STFLAG_WAYPOINT)  )
                        node->_status_flg &= ~(BACT_STFLAG_WAYPOINT | BACT_STFLAG_WAYPOINTCCL);
                }
            }
        }
    }
}

void NC_STACK_ypabact::AddSubject(NC_STACK_ypabact *kid)
{
    newMaster_msg arg73;

    arg73.bact = this;
    arg73.list = &_kidList;

    kid->SetNewMaster(&arg73);
}

void NC_STACK_ypabact::SetNewMaster(newMaster_msg *arg)
{
    _kidRef.Detach();

    _kidRef = arg->list->push_front(this);

    _parent = arg->bact;

    if ( !_world || !_parent || _bact_type == BACT_TYPES_ROBO ||
         _bact_type == BACT_TYPES_MISSLE )
        return;
    auto *newHost = _parent->_bact_type == BACT_TYPES_ROBO
        ? static_cast<NC_STACK_yparobo *>(_parent) : _parent->_host_station;
    if ( !_world->CanShareHostUnits(_host_station, newHost) || _owner != newHost->_owner )
        return;

    const auto rebind = [&](const auto &visit, NC_STACK_ypabact *unit) -> void {
        if ( unit->_host_station == _host_station )
        {
            for ( auto *child : unit->_kidList )
                visit(visit, child);
            unit->_host_station = newHost;
        }
    };
    rebind(rebind, this);
}

void NC_STACK_ypabact::SetState(setState_msg *arg)
{
    const bool advancesDeath =
        arg->newStatus == BACT_STATUS_DEAD ||
        (arg->setFlags & BACT_STFLAG_DEATH2);

    // Once Die() has started, live-state transitions from an already-running
    // vehicle update must not replace the death VP or restart its loop sounds.
    if ( (_status_flg & BACT_STFLAG_DEATH1) && !advancesDeath )
        return;

    if ( IsInvulnerableToDamage() && arg->newStatus == BACT_STATUS_DEAD )
    {
        if ( _energy <= 0 )
            _energy = _energy_max > 0 ? _energy_max : 1;

        return;
    }

    if ( (_bact_type == BACT_TYPES_TANK || _bact_type == BACT_TYPES_CAR) && arg->newStatus == BACT_STATUS_DEAD )
    {
        setState_msg newarg;
        newarg.unsetFlags = 0;
        newarg.newStatus = BACT_STATUS_NOPE;
        newarg.setFlags = BACT_STFLAG_DEATH2;

        SetState(&newarg);
    }
    else
    {
        int v6 = SetStateInternal(arg);

        if ( _world->_isNetGame )
        {
            if ( v6 && _owner && _bact_type != BACT_TYPES_MISSLE )
            {
                uamessage_setState ssMsg;
                ssMsg.msgID = UAMSG_SETSTATE;
                ssMsg.owner = _owner;
                ssMsg.id = _gid;
                ssMsg.newStatus = arg->newStatus;
                ssMsg.setFlags = arg->setFlags;
                ssMsg.unsetFlags = arg->unsetFlags;
                ssMsg.classID = _bact_type;

                _world->NetBroadcastMessage(&ssMsg, sizeof(ssMsg), true);
            }
        }
    }
}

void NC_STACK_ypabact::ypabact_func89(IDVPair *arg)
{
    dprintf("MAKE ME %s\n","ypabact_func89");
}

void NC_STACK_ypabact::ypabact_func93(IDVPair *arg)
{
    dprintf("MAKE ME %s\n","ypabact_func93");
}

void NC_STACK_ypabact::ypabact_func95(IDVPair *arg)
{
    dprintf("MAKE ME %s\n","ypabact_func95");
}

// Reset
void NC_STACK_ypabact::Renew()
{
    _spawnSeparationPending = false;
    if ( _spawn_sound_active )
        SFXEngine::SFXe.sub_424000(&_soundcarrier, World::TVhclProto::SND_SPAWN);
    _spawn_sound_active = false;
    _at_death_spawn.eject_force = 0.0f;
    _debugIgnoredByAI = false;
    if (_world && _world->_collisionScene) _world->_collisionScene->Forget(this);
    _collisionShape.reset();
    _collisionShapeNormal.reset();
    _collisionShapeWait.reset();
    _collisionShapeFire.reset();
    _disableCollision = false;
    _unitTwistStrength = 0.0f;
    _unitFluxStrength = 0.0f;
    _unitTwistMode = BodyTwist::OFF;
    _unitBodyTwist = 0.0;
    _unitFluxPhase = 0;
    _disable_genesis = 0;
    _air_dead = false;
    _vertical_force_mult = 1.0f;
    _building_time = -1.0f;
    _shapeCollisionDamageStamp = -1;
    ClearPlayerSprintPitchExtra();
    if ( _inlinePhysicalFX )
    {
        SFXEngine::SFXe.StopCarrier(&_soundcarrier);
        _soundcarrier.Clear();
        _inlinePhysicalFX.reset();
    }
    _inlinePhysicalImpactDamageSpent = false;
    _inlinePhysicalExplodeFXStarted = false;
    _inlinePhysicalLifetimeMs = 0;

    _oflags = BACT_OFLAG_EXACTCOLL;
    _status_flg = 0;
    _host_station = nullptr;
    _isGenesisProduced = false;
    _genesisExitPending = false;
    _genesisGroundChecked = false;
    _yls_time = 3000;
    _primTtype = BACT_TGT_TYPE_NONE;

    _secndTtype = BACT_TGT_TYPE_NONE;
    _primT_cmdID = 0;

    _wrldSectors = _world->GetMapSize();

    _wrldSize = World::SectorIDToPos2( _wrldSectors );

    _commandID = 0;
    _mimic_disguise_vehicleID = 0;
    ResetBuffState();
    _killer = nullptr;
    _brkfr_time = 0;
    _brkfr_time2 = 0;
    _mpos.x = 0;
    _mpos.y = 0;
    _mpos.z = 0;
    _handbrakeHeld = false;
    _gun_leftright = 0.0;
    _scale_time = 0;
    _clock = 0;
    _debugVisualTimeOffset = 0;
    _debugPlayerProjectile = false;
    _AI_time1 = 0;
    _AI_time2 = 0;
    _search_time1 = 0;
    _search_time2 = 0;
    _slider_time = 0;
    _mgun_time = 0;
    _mgun_energy_cost_time = 0;
    _weapon_time = 0;
    ResetProgressiveWeaponFireRate();
    _extra_weapons = {0, 0, 0};
    _weapon_player_switch_mode = World::TVhclProto::WEAPON_PLAYER_SWITCH_MODE_SEQUENCE;
    _weapon_ai_switch_mode = World::TVhclProto::WEAPON_AI_SWITCH_MODE_SEQUENCE;
    _weapon_slot_index = 0;
    _current_weapon_id = -1;
    _current_weapon_source_slot = 0;
    _userHomingPrimaryTargetGid = 0;
    _userHomingTargetCycleRequested = false;
    _alternativeViewActive = false;
    _mgun_set = false;
    _mgun_shot_time = 0;
    _mgun_shot_time_user = 0;
    _workshopApplied = false;
    _workshopBuildingId = -1;
    _upgradeAttack = 1.0f;
    _upgradeAttackSpeed = 1.0f;
    _upgradeSupportLevel = 0;
    _mgun_vp_dead = 0;
    _mgun_vp_megadeth = 0;
    _mgun_3ds_dead.clear();
    _mgun_3ds_megadeth.clear();
    _mgun_base_dead.clear();
    _mgun_base_megadeth.clear();
    _mgun_energy = 0.0;
    _mgun_angle = 0.0;
    _mgun_energy_set = false;
    _mgun_cockpit_camera_recoil = 0.0f;
    _mgun_angle_set = false;
    _mgun_soundcarrier.Clear();
    _mimic_soundcarrier.Clear();
    _mgun_sound_index = 0;
    _vehicle_fire_vp_end_time = 0;
    _cockpit_camera_offset = vec3d(0.0, 0.0, 0.0);
    _cockpit_camera_offset_defined = false;
    _cockpit_gun_camera_recoil = 0.0f;
    _cockpit_camera_hide_vehicle = false;
    _mgun_decal_enable = false;
    _mgun_decal = World::TChainFXConfig();
    ResetFeatureRuntimeState();
    _newtarget_time = 0;
    _assess_time = 0;
    _scale_pos = 0;
    _scale_delay = 0;
    _beam_time = 0;
    _energy_time = 0;
    _recoilVisualStartOffset = vec3d(0.0, 0.0, 0.0);
    _recoilVisualPeakOffset = vec3d(0.0, 0.0, 0.0);
    _recoilVisualStartPitch = 0.0f;
    _recoilVisualPeakPitch = 0.0f;
    _recoilVisualPhaseStartTime = 0;
    _recoilVisualKickEndTime = 0;
    _recoilVisualHoldEndTime = 0;
    _recoilVisualReturnEndTime = 0;
    _heliLandingVisualOffsetY = 0.0f;
    _groundVisualPoseActive = false;
    _groundVisualOffsetY = 0.0f;
    _groundVisualLastPhysY = 0.0;
    _groundVisualLastPos = vec3d(0.0, 0.0, 0.0);
    _groundVisualUp = vec3d::OY(1.0);
    _recoilAiRecoveryEndTime = 0;
    _recoilPlayerRecoveryEndTime = 0;
    _recoilPushVel = vec3d(0.0, 0.0, 0.0);
    _blastPushVel = vec3d(0.0, 0.0, 0.0);
    _configuredAirPushTilt = vec3d(0.0, 0.0, 0.0);
    _groundBounceStart = -1;
    _fallDamageAirborne = false;
    _fallDamageConsumed = false;
    _deinitInProgress = false;
    ypabact_ResetDamagedFX(this);
    _regen_fx_next_time = 0;
    _drain_fx_next_time = 0;
    _supportZone = Common::Point(-1, -1);
    _supportMoving = false;
    _supportHasAnchor = false;
    _supportAnchor = vec3d(0.0, 0.0, 0.0);
    _supportHoldRadius = 0.0f;
    _supportThinkTime = 0;
    _supportWanderTime = 0;
    _energy_visual_state_time = -1;
    _energy_visual_state = UNIT_ENERGY_VISUAL_NONE;
    _energy_visual_level = 0;
    _energyFlowRemainder = 0.0;
    _energyGainMark = EnergyFlow::Mark();
    _energyLossMark = EnergyFlow::Mark();
    ClearActiveDebuff();
    _fe_time = -45000;
    _salve_counter = 0;
    _kill_after_shot = 0;
    _debuffRetargetGid = 0;
    _suicide_handoff_wait_fire_release = false;

    _current_vp.reset();

    _vp_active = 0;
    _volume = 0; //_soundcarrier.Sounds[0].Volume;

    _m_cmdID = 0;
    _gun_angle_user = _gun_angle;
    _oflags |= BACT_OFLAG_LANDONWAIT;

    for (World::DestFX &x : _destroyFX)
        x = World::DestFX();

    _extDestroyFX.clear();
    _chainFX.clear();
    _craterConfig = World::TCraterConfig();

    _spawn_visual.SetVP(nullptr);
    for (extra_vproto &vp : _vp_extra)
        vp = extra_vproto();

    _current_waypoint = 0;

    _attackersList.clear();
    _kidList.clear();
    _missiles_list.clear();
}

void NC_STACK_ypabact::ypabact_func98(IDVPair *arg)
{
    dprintf("MAKE ME %s\n","ypabact_func98");
}

void NC_STACK_ypabact::CreationTimeUpdate(update_msg *arg)
{
    if (!_genesisGroundChecked) PlaceGenesisAboveTerrain();
    if (ypabact_IsGenesisSeparationVehicle(this) && _host_station)
        _genesisExitPending = true;
    // disable_genesis = 1: no scale-in, the creation phase is over on the first update.
    if ( DisableCreationGenesis() )
        _scale_time = 0;
    // Every spawn path only sets the remaining time: the first update records the whole length.
    if ( _scale_time > _genesis_total_time )
        _genesis_total_time = _scale_time;
    _scale_time -= arg->frameTime;

    float v30 = arg->frameTime / 1000.0;

    if ( _scale_time > 0 )
    {
        _status_flg |= BACT_STFLAG_SCALE;

        if ( _scale_time < 0 )
            _scale = vec3d(1.0);
        else
            _scale = vec3d( GenesisScale(_scale_time, _genesis_total_time) );

        // A mounted gun turns with its carrier (UpdateUnitGuns), not with its own spin.
        if ( !(_isUnitGunChild && _parent && _parent->_status == BACT_STATUS_CREATE) )
            _rotation = mat3x3::RotateY( 2.5 / std::max<double>(_scale.x, GenesisSpinMinScale) * v30 ) * _rotation;
    }
    else
    {
        _genesis_total_time = 0;
        setState_msg v25;
        v25.newStatus = BACT_STATUS_NORMAL;
        v25.setFlags = 0;
        v25.unsetFlags = 0;

        SetState(&v25);

        _status_flg &= ~BACT_STFLAG_SCALE;

        bact_arg80 v24;

        v24.pos = _position;
        v24.field_C = 0;

        SetPosition(&v24);

        NC_STACK_ypabact *a4 = _world->getYW_userHostStation();

        if ( _host_station == a4 || _world->CanShareHostUnits(a4, _host_station) )
        {

            if ( IsParentMyRobo() )
            {
                robo_arg134 v23;
                v23.unit = this;
                v23.field_4 = 14;
                v23.field_8 = 0;
                v23.field_C = 0;
                v23.field_10 = 0;
                v23.field_14 = 26;

                _host_station->placeMessage(&v23);
            }
        }

        if ( _host_station )
        {
            if ( _bact_type != BACT_TYPES_GUN )
            {
                _fly_dir = v24.pos - _host_station->_position;

                float fly_len = _fly_dir.length();

                if ( fly_len > 0.001 )
                    _fly_dir /= fly_len;

                _fly_dir_length = 20.0;
            }
        }
    }
}

void NC_STACK_ypabact::MarkSectorsForView()
{
    /* Missle does not have kids, if else it's a BUG or must be another missle */
    if ( _bact_type == BACT_TYPES_MISSLE )
        return;

    /* Unit already dead also must do not have any kids */
    if ( _status == BACT_STATUS_DEAD || _status == BACT_STATUS_CREATE )
        return;

    if ( !_parent || _cellId != _parent->_cellId ||
        (_radar > _parent->_radar || _unhideRadar > _parent->_unhideRadar) )
    {
        if ( _owner < 8 )
        {
            for (int i = -_radar; i <= _radar; i++)
            {
                int yy = _cellId.y + i;

                if ( _radar == 1 )
                {
                    if ( yy > 0 && yy < _wrldSectors.y - 1 )
                    {
                        if (_unhideRadar > 0)
                        {
                            if ( _cellId.x > 1 )
                            {
                                _world->SectorAt(_cellId.x - 1, yy).AddToViewMask(_owner);
                                _world->SectorAt(_cellId.x - 1, yy).AddUnhideMask(_owner);
                            }

                            _world->SectorAt(_cellId.x, yy).AddToViewMask(_owner);
                            _world->SectorAt(_cellId.x, yy).AddUnhideMask(_owner);

                            if ( _cellId.x + 1 < _wrldSectors.x - 1 )
                            {
                                _world->SectorAt(_cellId.x + 1, yy).AddToViewMask(_owner);
                                _world->SectorAt(_cellId.x + 1, yy).AddUnhideMask(_owner);
                            }
                        }
                        else
                        {
                            if ( _cellId.x > 1 )
                                _world->SectorAt(_cellId.x - 1, yy).AddToViewMask(_owner);

                            _world->SectorAt(_cellId.x, yy).AddToViewMask(_owner);

                            if ( _cellId.x + 1 < _wrldSectors.x - 1 )
                                _world->SectorAt(_cellId.x + 1, yy).AddToViewMask(_owner);
                        }
                    }
                }
                else
                {
                    float vtmp = POW2((float)_radar) - POW2((float)i);

                    if (vtmp < 0.0)
                        vtmp = 0.0;

                    int tmp = dround( sqrt(vtmp) );

                    if (_unhideRadar > 0 && Common::ABS(i) < _unhideRadar)
                    {
                        for (int j = -tmp; j <= tmp; j++)
                        {
                            Common::Point d(_cellId.x + j, yy);

                            if ( _world->IsGamePlaySector(d) )
                            {
                                _world->SectorAt(d).AddToViewMask(_owner);
                                if (Common::ABS(j) < _unhideRadar)
                                    _world->SectorAt(d).AddUnhideMask(_owner);
                            }
                        }
                    }
                    else
                    {
                        for (int j = -tmp; j <= tmp; j++)
                        {
                            Common::Point d(_cellId.x + j, yy);

                            if ( _world->IsGamePlaySector(d) )
                                _world->SectorAt(d).AddToViewMask(_owner);
                        }
                    }
                }
            }
        }
    }

    for( NC_STACK_ypabact* &kid : _kidList )
        kid->MarkSectorsForView();
}

void NC_STACK_ypabact::ypabact_func103(IDVPair *arg)
{
    dprintf("MAKE ME %s\n","ypabact_func103");
}

void NC_STACK_ypabact::HandleVisChildrens(int *arg)
{
    NC_STACK_base *vps[] {
    _vp_normal,
    _vp_dead,
    _vp_fire,
    _vp_genesis,
    _vp_wait,
    _vp_megadeth};

    for ( NC_STACK_base *vp : vps )
    {
        if (!vp)
            continue;
        for( NC_STACK_base *kd : vp->GetKidList())
        {
            if ( *arg == 1 )
            {
                kd->SetParentFollow(true);

                kd->SetPosition( kd->GetPos() - _position );
            }
            else if ( *arg == 2 )
            {
                kd->SetParentFollow(true);

                kd->SetPosition( kd->GetPos() + _position );
            }
        }
    }
}

void NC_STACK_ypabact::BeamingTimeUpdate(update_msg *arg)
{
    float v14 = 0.66;

    if ( _scale_delay <= 0 )
    {
        if ( _scale_time >= 1980.0 )
        {
            if ( _scale_time >= 3000 )
            {
                _world->ypaworld_func168(this);

                _status_flg |= BACT_STFLAG_CLEAN;

                Die();

                if ( _oflags & BACT_OFLAG_USERINPT )
                    _status_flg |= BACT_STFLAG_NORENDER;
                else
                    Release();

                _status_flg &= ~BACT_STFLAG_SCALE;
            }
            else
            {
                _status_flg |= BACT_STFLAG_SCALE;

                _scale = vec3d(1.0, 30.0, 1.0) - vec3d::OY( (_scale_time - 1980.0) * 30.0 / 1020.0 );
            }
        }
        else
        {
            if ( GetVP() != _vp_genesis )
            {
                setState_msg arg78;
                arg78.newStatus = BACT_STATUS_BEAM;
                arg78.setFlags = 0;
                arg78.unsetFlags = 0;

                SetState(&arg78);
            }

            _status_flg |= BACT_STFLAG_SCALE;

            _scale = vec3d(1.0, 0.0, 1.0) + vec3d::OY( (30 * _scale_time)/ (v14 * 3000.0) );
        }

        _scale_time += arg->frameTime;
    }
    else
    {
        _scale_delay -= arg->frameTime;
    }
}

void ypabact_NetUpdate_VPHACKS(NC_STACK_ypabact *bact, update_msg *upd)
{
    if ( bact->_vp_extra_mode == 1 )
    {
        int engy = bact->GetPlasmaDurationMs();

        sb_0x4874c4(bact, engy, upd->frameTime, 0.75);
        bact->_scale_time -= upd->frameTime;

        if ( bact->_scale_time < 0 )
            bact->_vp_extra[0].SetVP(nullptr);
    }

    if ( bact->_vp_extra_mode == 2 )
    {
        NC_STACK_yparobo *roboo = dynamic_cast<NC_STACK_yparobo *>(bact);

        if (roboo)
        {
            roboo->_roboBeamTimePre -= upd->frameTime;
            if ( roboo->_roboBeamTimePre <= 0 )
            {
                roboo->_roboBeamTimePre = 0;
                SFXEngine::SFXe.startSound(&bact->_soundcarrier, 10);

                roboo->_roboState &= ~NC_STACK_yparobo::ROBOSTATE_MOVE;
                bact->_vp_extra[0].flags = 0;
                bact->_vp_extra[1].flags = 0;
            }
            else
            {
                if ( roboo->_roboBeamFXTime <= 0 )
                {
                    if ( bact->_vp_extra[0].flags & EVPROTO_FLAG_ACTIVE )
                    {
                        roboo->_roboBeamFXTime = roboo->_roboBeamTimePre / 10;
                        bact->_vp_extra[0].flags &= ~EVPROTO_FLAG_ACTIVE;
                    }
                    else
                    {
                        roboo->_roboBeamFXTime = (1500 - roboo->_roboBeamTimePre) / 10;
                        bact->_vp_extra[0].pos = bact->_position;
                        bact->_vp_extra[0].rotate = bact->_rotation;;
                        bact->_vp_extra[0].flags = 3;
                        bact->_vp_extra[0].scale = 1.25;
                        bact->_vp_extra[0].SetVP(bact->_vp_genesis);
                    }

                    if ( roboo->_vp_extra[1].flags & EVPROTO_FLAG_ACTIVE )
                    {
                        roboo->_roboBeamFXTime = roboo->_roboBeamTimePre / 10;
                        bact->_vp_extra[1].flags &= ~EVPROTO_FLAG_ACTIVE;
                    }
                    else
                    {
                        roboo->_roboBeamFXTime = (1500 - roboo->_roboBeamTimePre) / 10;
                        bact->_vp_extra[1].pos = roboo->_roboBeamPos;
                        bact->_vp_extra[1].rotate = bact->_rotation;
                        bact->_vp_extra[1].flags = 1;
                        bact->_vp_extra[1].SetVP(bact->_vp_genesis);
                    }
                }
                roboo->_roboBeamFXTime -= upd->frameTime;
            }

        }
    }
}

void NC_STACK_ypabact::NetUpdate(update_msg *upd)
{
    ypabact_NetUpdate_VPHACKS(this, upd);

    yw_130arg arg130;
    arg130.pos_x = _position.x;
    arg130.pos_z = _position.z;
    if ( !_world->GetSectorInfo(&arg130) )
    {
        FixBeyondTheWorld();

        arg130.pos_x = _position.x;
        arg130.pos_z = _position.z;
        _world->GetSectorInfo(&arg130);
    }

    cellArea *oldSect = _pSector;

    _cellId = arg130.CellId;
    _pSector = arg130.pcell;

    if ( oldSect != arg130.pcell )
    {
        _cellRef.Detach();
        _cellRef = _pSector->unitsList.push_back(this);
    }

    _clock += upd->frameTime;
    ypabact_UpdateSpawnAtDeathProtection(this);

    UpdateActiveDebuff(upd);
    UpdateActiveBuff(upd);
    UpdateUnitBodyMotion(upd->frameTime);
    UpdateDamageFX(upd);
    UpdateParticleFX(upd);
    UpdateEnergyStatusFX(upd);

    ypabact_func117(upd);

    for ( NC_STACK_ypamissile* misl : Utils::IterateListCopy<NC_STACK_ypamissile *>(_missiles_list) )
    {
        misl->SetLauncherBact(this);
        misl->Update(upd);
    }

    sub_481F94(this);

    _tForm.Pos = _position;
    _tForm.Pos.y += GetUnitBodyFluxOffset();

    if ( _status_flg & BACT_STFLAG_SCALE )
        _tForm.SclRot = GetBodyRotation().Transpose() * mat3x3::Scale(_scale);
    else
        _tForm.SclRot = GetBodyRotation().Transpose();

    ypabact_ApplyDamagedSoundPitch(this);

    int units_cnt = upd->units_count;

    upd->units_count = 0;

    for (NC_STACK_ypabact* bct : _kidList.safe_iter())
    {
        bct->NetUpdate(upd);
        upd->units_count++;
    }

    upd->units_count = units_cnt;

    _soundcarrier.Position = _position;
    _soundcarrier.Vector = _fly_dir * _fly_dir_length;
    BeforeSoundCarrierUpdate();

    SFXEngine::SFXe.UpdateSoundCarrier(&_soundcarrier);
    ypabact_UpdateStatusSoundCarrier(this, &_debuff_soundcarrier);
    ypabact_UpdateStatusSoundCarrier(this, &_player_launch_shake_carrier);
    ypabact_UpdateStatusSoundCarrier(this, &_laser_launch_soundcarrier);
    ypabact_UpdateStatusSoundCarrier(this, &_mgun_recoil_shake_carrier);
}

void NC_STACK_ypabact::ypabact_func117(update_msg *upd)
{
    if (_world->_netInterpolate)
        ypabact_func122(upd);
    else
        ypabact_func123(upd);
}

void NC_STACK_ypabact::Release()
{
    if ( _owner )
    {
        if ( _world->_isNetGame )
        {
            if ( _bact_type != BACT_TYPES_MISSLE )
            {
                uamessage_destroyVhcl destrMsg;

                destrMsg.msgID = UAMSG_DESTROYVHCL;
                destrMsg.owner = _owner;
                destrMsg.id = _gid;
                destrMsg.type = _bact_type;

                _world->NetBroadcastMessage(&destrMsg, sizeof(destrMsg), true);
            }
        }
    }

    _world->ypaworld_func144(this);
}
