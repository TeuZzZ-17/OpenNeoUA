// State machine (SetStateInternal), viewer switching and property setters/getters.
#include "game/ypabact_internal.h"
#include "system/gametime.h"
#include "game/ypabact_parts.h"

size_t NC_STACK_ypabact::SetStateInternal(setState_msg *arg)
{
    int result = 0;

    if ( arg->newStatus )
        _status = arg->newStatus;

    if ( arg->setFlags )
        _status_flg |= arg->setFlags;

    if ( arg->unsetFlags )
        _status_flg &= ~arg->unsetFlags;

    // Timed Vehicle vp_fire visuals (MGUN pulses and Weapon-side requested
    // fire poses) do not rely on BACT_STFLAG_FIRE. Preserve them while ground
    // movement and handbraking alternate NORMAL/IDLE.
    const bool keepTimedVehicleFireVP =
        _vp_active == 7 &&
        _vehicle_fire_vp_end_time > _clock &&
        (arg->newStatus == BACT_STATUS_NORMAL || arg->newStatus == BACT_STATUS_IDLE);
    if ( arg->newStatus == BACT_STATUS_DEAD && (_vp_active != 2 && _vp_active != 3) )
    {
        _energy = -10000;
        SFXEngine::SFXe.StopCarrier(&_mimic_soundcarrier);

        SetVP(_vp_dead);

        _vp_active = 2;

        if ( _soundFlags & 2 )
        {
            if ( _oflags & BACT_OFLAG_USERINPT )
            {
                yw_arg180 v43;
                v43.effects_type = 4;

                _world->ypaworld_func180(&v43);
            }

            SFXEngine::SFXe.sub_424000(&_soundcarrier, 1);
            _soundFlags &= ~2;
        }

        if ( _oflags & BACT_OFLAG_USERINPT )
            SFXEngine::SFXe.sub_424000(&_soundcarrier, 8);

        if ( _soundFlags & 1 )
        {
            _soundFlags &= ~1;
            SFXEngine::SFXe.sub_424000(&_soundcarrier, 0);
        }

        if ( _soundFlags & 8 )
        {
            _soundFlags &= ~8;
            SFXEngine::SFXe.sub_424000(&_soundcarrier, 3);
        }

        if ( _soundFlags & 4 )
        {
            _soundFlags &= ~4;
            SFXEngine::SFXe.sub_424000(&_soundcarrier, 2);
        }

        SFXEngine::SFXe.startSound(&_soundcarrier, 7);
        if ( (ypabact_IsAirVehicle(this) && !(_status_flg & BACT_STFLAG_LAND)) ||
             ypabact_IsMountedOnAirborneCarrier(this) )
            SFXEngine::SFXe.startSound(&_soundcarrier, World::TVhclProto::SND_AIREXPLODE);

        _soundFlags |= 0x80;

        StartChainFXByTrigger(World::TChainFXConfig::TRIGGER_AIR_DESTROYED);
        StartDestFXByType(World::DestFX::FX_DEATH);

        result = 1;
    }

    if ( arg->newStatus == BACT_STATUS_NORMAL && 1 != _vp_active && !keepTimedVehicleFireVP )
    {
        SetVP(_vp_normal);

        _vp_active = 1;

        if ( _soundFlags & 8 )
        {
            _soundFlags &= ~8;
            SFXEngine::SFXe.sub_424000(&_soundcarrier, 3);
        }

        if ( _soundFlags & 4 )
        {
            _soundFlags &= ~4;
            SFXEngine::SFXe.sub_424000(&_soundcarrier, 2);
        }

        if ( _soundFlags & 0x80 )
        {
            _soundFlags &= ~0x80;
            SFXEngine::SFXe.sub_424000(&_soundcarrier, 7);
        }

        if ( !(_soundFlags & 1) )
        {
            _soundFlags |= 1;
            SFXEngine::SFXe.startSound(&_soundcarrier, 0);
        }

        result = 1;
    }

    if ( arg->newStatus == BACT_STATUS_BEAM && 5 != _vp_active )
    {
        _vp_active = 5;
        SetVP(_vp_genesis);

        if ( _soundFlags & 8 )
        {
            _soundFlags &= ~8;
            SFXEngine::SFXe.sub_424000(&_soundcarrier, 3);
        }

        if ( _soundFlags & 4 )
        {
            _soundFlags &= ~4;
            SFXEngine::SFXe.sub_424000(&_soundcarrier, 2);
        }

        if ( _soundFlags & 0x80 )
        {
            _soundFlags &= ~0x80;
            SFXEngine::SFXe.sub_424000(&_soundcarrier, 7);
        }

        if ( !(_soundFlags & 0x200) )
        {
            _soundFlags |= 0x200;
            SFXEngine::SFXe.startSound(&_soundcarrier, 9);
        }

        StartDestFXByType(World::DestFX::FX_BEAM);

        result = 1;
    }

    if ( arg->newStatus == BACT_STATUS_IDLE && _vp_active != 6 && !keepTimedVehicleFireVP )
    {
        SetVP(_vp_wait);
        _vp_active = 6;

        if ( _soundFlags & 1 )
        {
            _soundFlags &= ~1;
            SFXEngine::SFXe.sub_424000(&_soundcarrier, 0);
        }

        if ( _soundFlags & 8 )
        {
            _soundFlags &= ~8;
            SFXEngine::SFXe.sub_424000(&_soundcarrier, 3);
        }

        if ( _soundFlags & 0x80 )
        {
            _soundFlags &= ~0x80;
            SFXEngine::SFXe.sub_424000(&_soundcarrier, 7);
        }

        if ( !(_soundFlags & 4) )
        {
            _soundFlags |= 4;
            SFXEngine::SFXe.startSound(&_soundcarrier, 2);
        }

        result = 1;
    }

    if ( arg->newStatus == BACT_STATUS_CREATE && 4 != _vp_active )
    {
        _vp_active = arg->newStatus;
        // disable_genesis = 1: the unit shows its normal model instead of the Genesis plasma.
        SetVP(DisableCreationGenesis() ? _vp_normal : _vp_genesis);

        if ( _soundFlags & 2 )
        {
            if ( _oflags & BACT_OFLAG_USERINPT )
            {
                yw_arg180 v46;
                v46.effects_type = 4;

                _world->ypaworld_func180(&v46);
            }

            SFXEngine::SFXe.sub_424000(&_soundcarrier, 1);
            _soundFlags &= ~2;
        }

        if ( _soundFlags & 1 )
        {
            _soundFlags &= ~1;
            SFXEngine::SFXe.sub_424000(&_soundcarrier, 0);
        }

        if ( _soundFlags & 4 )
        {
            _soundFlags &= ~4;
            SFXEngine::SFXe.sub_424000(&_soundcarrier, 2);
        }

        if ( _soundFlags & 0x80 )
        {
            _soundFlags &= ~0x80;
            SFXEngine::SFXe.sub_424000(&_soundcarrier, 7);
        }

        if ( !(_soundFlags & 8) && !DisableCreationGenesis() )
        {
            _soundFlags |= 8;
            SFXEngine::SFXe.startSound(&_soundcarrier, 3);
        }

        StartDestFXByType(World::DestFX::FX_CREATE);

        result = 1;
    }

    if ( arg->unsetFlags == BACT_STFLAG_FIRE && _vp_active == 7 )
    {
        if ( _oflags & BACT_OFLAG_USERINPT )
        {
            yw_arg180 v45;
            v45.effects_type = 4;
            _world->ypaworld_func180(&v45);
        }

        SetVP(_vp_normal);
        _vp_active = 1;

        SFXEngine::SFXe.sub_424000(&_soundcarrier, 1);

        _soundFlags &= ~2;

        result = 1;
    }

    if ( arg->unsetFlags == BACT_STFLAG_DEATH2 && _vp_active == 3 )
    {
        _vp_active = 1;
        SetVP(_vp_normal);

        result = 1;
    }

    if ( arg->setFlags == BACT_STFLAG_FIRE && _vp_active != 7 )
    {
        _vp_active = 7;
        SetVP(_vp_fire);

        if ( !(_soundFlags & 2) )
        {
            if ( _oflags & BACT_OFLAG_USERINPT )
            {
                yw_arg180 v42;
                v42.effects_type = 3;
                _world->ypaworld_func180(&v42);
            }

            _soundFlags |= 2;
            SFXEngine::SFXe.startSound(&_soundcarrier, 1);
        }
        result = 1;
    }

    if ( arg->setFlags == BACT_STFLAG_DEATH2 )
    {
        _status = BACT_STATUS_DEAD;

        // Inline Physical FX use DEATH2 as their terminal impact/lifetime event.
        // Trigger the authored explode sound, palette and shake once even if the
        // impact VP is already active, so audio/feedback is not coupled to rendering.
        if ( _inlinePhysicalFX && !_inlinePhysicalExplodeFXStarted )
        {
            _inlinePhysicalExplodeFXStarted = true;
            _soundcarrier.Position = _position;
            _soundcarrier.Vector = _fly_dir * _fly_dir_length;
            SFXEngine::SFXe.startSound(&_soundcarrier, World::TVhclProto::SND_EXPLODE);
        }

        if ( _vp_active != 3 )
        {
            SetVP(_vp_megadeth);
            _vp_active = 3;

            if ( _soundFlags & 2 )
            {
                if ( _oflags & BACT_OFLAG_USERINPT )
                {
                    yw_arg180 v44;
                    v44.effects_type = 4;
                    _world->ypaworld_func180(&v44);
                }

                SFXEngine::SFXe.sub_424000(&_soundcarrier, 1);
                _soundFlags &= ~2;
            }

            if ( _oflags & BACT_OFLAG_USERINPT )
                SFXEngine::SFXe.sub_424000(&_soundcarrier, 8);

            if ( _soundFlags & 1 )
            {
                _soundFlags &= ~1;
                SFXEngine::SFXe.sub_424000(&_soundcarrier, 0);
            }

            if ( _soundFlags & 8 )
            {
                _soundFlags &= ~8;
                SFXEngine::SFXe.sub_424000(&_soundcarrier, 3);
            }

            if ( _soundFlags & 4 )
            {
                _soundFlags &= ~4;
                SFXEngine::SFXe.sub_424000(&_soundcarrier, 2);
            }

            if ( _soundFlags & 0x80 )
            {
                _soundFlags &= ~0x80;
                SFXEngine::SFXe.sub_424000(&_soundcarrier, 7);
            }

            if ( !_inlinePhysicalFX )
                SFXEngine::SFXe.startSound(&_soundcarrier, World::TVhclProto::SND_EXPLODE);

            StartChainFXByTrigger(World::TChainFXConfig::TRIGGER_DESTROYED);
            MakeDestroyedCrater();
            StartDestFXByType(World::DestFX::FX_MEGADETH);

            _fly_dir_length = 0;

            result = 1;
        }
    }
    if (arg->newStatus == BACT_STATUS_CREATE)
    {
        if (ypabact_IsGenesisSeparationVehicle(this)) _genesisExitPending=true;
        PlaceGenesisAboveTerrain();
    }
    return result;
}

void NC_STACK_ypabact::ypabact_func122(update_msg *upd)
{
    float ftime = upd->frameTime * 0.001;

    if ( 0.001 * (upd->gTime - _lastFrmStamp) > 0.0 )
    {
        // Interpolate rotation
        _rotation += _netDRot * ftime;

        vec3d axis = _rotation.AxisX();

        if (axis.normalise() > 0.0001)
            _rotation.SetX( axis );
        else
            _rotation.SetX( vec3d::OX(1.0) );

        axis = _rotation.AxisY();

        if (axis.normalise() > 0.0001)
            _rotation.SetY( axis );
        else
            _rotation.SetY( vec3d::OY(1.0) );

        // Get "90 - angle" between interpolated X and Y
        float as = C_PI_2 - clp_acos( _rotation.AxisX().dot( _rotation.AxisY() ));

        // Calculate correction axis
        vec3d axs = _rotation.AxisX() * _rotation.AxisY();

        // FIX MY MATH ?
        // axs must be 1.0 normalised?

        // Rotate Y axis for 90" between X and Y
        vec3d newY = mat3x3::AxisAngle(axs, -as).Transform( _rotation.AxisY() );

        _rotation.SetY( newY );

        _rotation.SetZ( _rotation.AxisX() * _rotation.AxisY() );

        _position += _fly_dir * (_fly_dir_length * ftime * 6.0);

        CorrectPositionInLevelBox(nullptr);
    }
}

void NC_STACK_ypabact::ypabact_func123(update_msg *upd)
{
    float ftime = upd->frameTime * 0.001;
    float stupd = (upd->gTime - _lastFrmStamp) * 0.001;

    if ( stupd > 0.0 )
    {
        _rotation += _netDRot * ftime;

        vec3d axis = _rotation.AxisX();

        if (axis.normalise() > 0.0001)
            _rotation.SetX( axis );
        else
            _rotation.SetX( vec3d::OX(1.0) );

        axis = _rotation.AxisY();

        if (axis.normalise() > 0.0001)
            _rotation.SetY( axis );
        else
            _rotation.SetY( vec3d::OY(1.0) );

        axis = _rotation.AxisZ();

        if (axis.normalise() > 0.0001)
            _rotation.SetZ( axis );
        else
            _rotation.SetZ( vec3d::OZ(1.0) );

        vec3d spd = _fly_dir * _fly_dir_length + _netDSpeed * stupd;

        bool hgun = false;
        if (_bact_type == BACT_TYPES_GUN)
        {
            NC_STACK_ypagun *guno = dynamic_cast<NC_STACK_ypagun *>(this);
            if (guno)
            {
                hgun = guno->IsRoboGun();
            }
        }

        if (_bact_type != BACT_TYPES_GUN || hgun)
            _position = spd * ftime * 6.0;

        CorrectPositionInLevelBox(nullptr);

        if ( _status_flg & BACT_STFLAG_LAND )
        {
            ypaworld_arg136 arg136;
            arg136.stPos = _position;
            arg136.vect = _rotation.AxisY() * 200.0;
            arg136.flags = 0;

            _world->ypaworld_func136(&arg136);

            if ( arg136.isect )
                _position = arg136.isectPos - _rotation.AxisY() * _overeof;
        }
    }
}

void NC_STACK_ypabact::setBACT_viewer(bool vwr)
{
    uamessage_viewer viewMsg;

    if ( !vwr )
        ResetAlternativeView();

    if ( vwr )
    {
        if ( _world && !_world->CanControlUnitInSpectatorMode(this) )
            return;

        // OpenNeoUA custom: artillery shell platforms are map-only artillery; never let the
        // camera/viewer enter one (that is what made it look possessed in 1st person).
        if ( _world && IsArtilleryShellPlatform() )
            return;

        if (_world->_viewerBact)
        {
            if ( _world->_viewerBact->_bact_type != BACT_TYPES_MISSLE )
                _salve_counter = 0;
        }

        _world->ypaworld_func131(this); //Set current bact

        _oflags |= BACT_OFLAG_VIEWER;

        if ( _world->_isNetGame )
            viewMsg.view = 1;

        if ( _bact_type == BACT_TYPES_BACT && !(_status_flg & BACT_STFLAG_LAND) && _status == BACT_STATUS_NORMAL )
            _thraction = _force;

        SFXEngine::SFXe.startSound(&_soundcarrier, 8);
    }
    else
    {
        _oflags &= ~BACT_OFLAG_VIEWER;

        if ( _world->_isNetGame )
            viewMsg.view = 0;

        SFXEngine::SFXe.sub_424000(&_soundcarrier, 8);

        if ( _bact_type != BACT_TYPES_MISSLE && _bact_type != BACT_TYPES_ROBO && _status != BACT_STATUS_DEAD )
        {
            if ( _host_station == _parent )
            {
                if ( !(_status_flg & BACT_STFLAG_WAYPOINT) || !(_status_flg & BACT_STFLAG_WAYPOINTCCL) )
                {
                    for (NC_STACK_ypabact* &node : _kidList)
                        node->CopyTargetOf(this);
                }
            }
            else
            {
                if ( !(_status_flg & BACT_STFLAG_WAYPOINT) || !(_status_flg & BACT_STFLAG_WAYPOINTCCL) )
                    CopyTargetOf(_parent);
            }
        }
    }

    if ( _world->_isNetGame ) // Network message send routine?
    {
        viewMsg.msgID = UAMSG_VIEWER;
        viewMsg.owner = _owner;
        viewMsg.classID = _bact_type;
        viewMsg.id = _gid;

        if ( viewMsg.classID == BACT_TYPES_MISSLE )
        {
            NC_STACK_ypamissile *miss = dynamic_cast<NC_STACK_ypamissile *>(this);
            viewMsg.launcher = miss->GetLauncherBact()->_gid;
        }

        _world->NetBroadcastMessage(&viewMsg, sizeof(viewMsg), true);
    }
}

void NC_STACK_ypabact::setBACT_airconst(int air)
{
    _airconst = air;
    _airconst_static = air;
}

void NC_STACK_ypabact::setBACT_landingOnWait(bool lnding)
{
    if ( lnding )
        _oflags |= BACT_OFLAG_LANDONWAIT;
    else
        _oflags &= ~BACT_OFLAG_LANDONWAIT;
}

void NC_STACK_ypabact::setBACT_yourLastSeconds(int ls)
{
    _yls_time = ls;
}

void NC_STACK_ypabact::SyncActiveCollisionShape(NC_STACK_base *targetVP)
{
    std::shared_ptr<Collision::Shape> selected = _collisionShapeNormal;
    if ( _collisionShapeWait &&
         ((targetVP && targetVP == _vp_wait && _vp_wait != _vp_normal) ||
          _vp_active == 6 ||
          (_status_flg & BACT_STFLAG_LAND)) )
    {
        selected = _collisionShapeWait;
    }
    else if ( _collisionShapeFire &&
              ((targetVP && targetVP == _vp_fire && _vp_fire != _vp_normal) ||
               _vp_active == 7) )
    {
        selected = _collisionShapeFire;
    }

    if ( !selected )
        selected = _collisionShapeNormal;

    _collisionShape = std::move(selected);
}

void NC_STACK_ypabact::SetVP(NC_STACK_base *vp)
{
    Common::DeleteAndNull(&_current_vp);
    if (vp)
        _current_vp = vp->GenRenderInstance();
    SyncActiveCollisionShape(vp);
}

void NC_STACK_ypabact::setBACT_aggression(int aggr)
{
    _aggr = aggr;

    for (NC_STACK_ypabact* &nod : _kidList)
        nod->_aggr = aggr;
}

void NC_STACK_ypabact::setBACT_extraViewer(bool vwr)
{
    if ( vwr )
        _oflags |= BACT_OFLAG_EXTRAVIEW;
    else
        _oflags &= ~BACT_OFLAG_EXTRAVIEW;
}

void NC_STACK_ypabact::setBACT_alwaysRender(bool rndr)
{
    if ( rndr )
        _oflags |= BACT_OFLAG_ALWAYSREND;
    else
        _oflags &= ~BACT_OFLAG_ALWAYSREND;
}

bool NC_STACK_ypabact::IsParentMyRobo() const
{
    return (_host_station) && (_parent) && (_host_station == _parent);
}

void NC_STACK_ypabact::ChangeEscapeFlag(bool escape)
{
    if ( escape )
        _status_flg |= BACT_STFLAG_ESCAPE;
    else
        _status_flg &= ~BACT_STFLAG_ESCAPE;

    // May be do it in recursion?
    for( NC_STACK_ypabact* &node : _kidList )
    {
        if ( escape )
            node->_status_flg |= BACT_STFLAG_ESCAPE;
        else
            node->_status_flg &= ~BACT_STFLAG_ESCAPE;
    }
}

bool NC_STACK_ypabact::IsHidden() const
{
    if (_hidden)
        return true;

    if (_world && _world->IsHidden(_owner))
        return true;

    return false;
}

bool NC_STACK_ypabact::IsHiddenFor(uint8_t owner) const
{
    if (owner == _owner) // Own unit can be seen
        return false;

    if (_pSector && _pSector->IsUnhideFor(owner))
        return false;

    if (_hidden)
        return true;

    if (_world && _world->IsHidden(_owner))
        return true;

    return false;
}
