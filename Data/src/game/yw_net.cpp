// Multiplayer game logic: message handling and synchronisation of units and sectors.
#include <stdlib.h>
#include <string.h>
#include "system/sound.h"
#include "game/yw.h"
#include "game/yw_internal.h"
#include "game/yw_net.h"
#include "game/yw_net_internal.h"
#include "common/log.h"
#include "game/ypabact.h"
#include "game/yparobo.h"
#include "game/ypagun.h"
#include "game/ypamissile.h"
#include "gui/font.h"
#include "platform/windp.h"
#include "fmtlib/printf.h"
#include "system/inivals.h"

#define C_2PI_127       0.04947390005653217698   // (2PI / 127)
#define C_127_2PI       20.21267777267070764265  // (127 / 2PI)

extern char **ypaworld__string_pointers;

bool SPEED_DOWN_NET = false;
static uamessage_vhclDataI vhcldata_interpolate;
static uamessage_vhclDataE vhcldata_exact;
uint32_t HNDL_MSG[108];

float maxSpeed = 0.0;

const int netDebug_NUM = 4000;
int netDebug_CREATE_CNT = 0;
uint32_t netDebug_CREATED[World::CVFractionsCount][netDebug_NUM];
int netDebug_DESTROY_CNT = 0;
uint32_t netDebug_DESTROYED[World::CVFractionsCount][netDebug_NUM];

void netDebug_AddCreated(uint8_t owner, uint32_t id)
{
    if ( netDebug_CREATE_CNT >= netDebug_NUM )
        netDebug_CREATE_CNT = 0;

    netDebug_CREATED[owner][ netDebug_CREATE_CNT ] = id;
    netDebug_CREATE_CNT++;
}

void netDebug_addDestroyed(uint8_t owner, uint32_t id)
{
    if ( netDebug_DESTROY_CNT >= netDebug_NUM )
        netDebug_DESTROY_CNT = 0;

    netDebug_DESTROYED[ owner ][ netDebug_DESTROY_CNT ] = id;
    netDebug_DESTROY_CNT++;
}

void yw_netReportError(NC_STACK_ypabact *host, uint32_t id)
{
    NC_STACK_ypaworld *ywo = host->getBACT_pWorld();

    if ( ywo->_userRobo != host )
    {
        bool created = false;
        for (int i = 0; i < netDebug_CREATE_CNT; i++)
        {
            if ( netDebug_CREATED[host->_owner][i] == id )
            {
                created = true;
                break;
            }
        }

        if ( created )
            log_netlog("\n--- shadow vehicle %d was created\n", id);
        else
            log_netlog("\n--- shadow vehicle %d was NOT created\n", id);

        bool destroyed = false;
        for (int i = 0; i < netDebug_DESTROY_CNT; i++)
        {
            if ( netDebug_DESTROYED[host->_owner][i] == id )
            {
                destroyed = true;
                break;
            }
        }

        if ( destroyed )
            log_netlog("\n--- shadow vehicle %d was just destroyed\n", id);
        else
            log_netlog("\n--- shadow vehicle %d was NOT destroyed\n", id);
    }
}

void NC_STACK_ypaworld::SendCRC(int lvlid)
{
    uint32_t crc = fileCrc32("data:scripts/feinde.scr");
    crc = fileCrc32("data:scripts/feinde.scr", crc);
    crc = fileCrc32("data:scripts/user.scr", crc);
    crc = fileCrc32("data:scripts/weap_f.scr", crc);
    crc = fileCrc32("data:scripts/weap_u.scr", crc);
    crc = fileCrc32("data:scripts/net_robo.scr", crc);
    crc = fileCrc32("data:scripts/net_bldg.scr", crc);
    crc = fileCrc32("data:scripts/flaks.scr", crc);
    crc = fileCrc32("data:scripts/net_ypa.scr", crc);
    crc = fileCrc32("data:scripts/inetrobo.scr", crc);

    crc = fileCrc32( fmt::sprintf("levels:multi/L%02d%02d.ldf", lvlid, lvlid) , crc);

    _GameShell->netCRC = crc;

    uamessage_crc crcmsg;
    crcmsg.msgID = UAMSG_CRC;
    crcmsg.owner = _GameShell->netPlayerOwner;
    crcmsg.checksum = crc;

    NetBroadcastMessage(&crcmsg, sizeof(crcmsg), true);
}

void yw_CheckCRCs(NC_STACK_ypaworld *yw)
{
    UserData *usr = yw->_GameShell;

    std::string strs[4];

    if ( usr->takTime > 0 )
    {
        usr->takTime -= usr->DTime;
    }
    else
    {
        usr->takTime = 15000;

        int plCnt = yw->_netDriver->GetPlayerCount();

        bool err = false;
        int errmsg = 0;

        for (int i = 0; i < plCnt; i++)
        {
            UserData::TNetPlayerLobbyData &pl = yw->_GameShell->lobbyPlayers[i];
            if ( StriCmp(yw->_GameShell->netPlayerName, pl.Name) &&
                    usr->netCRC != pl.DataChecksum &&
                    pl.DataChecksum != 0 &&
                    usr->netCRC != 0 )
            {
                err = true;
                strs[errmsg] = fmt::sprintf("%s %s", pl.Name, Locale::Text::Advanced(Locale::ADV_HASHMISS) );
                errmsg++;
            }
        }

        if ( err )
        {
            const std::string lngstr = Locale::Text::Advanced(Locale::ADV_COMPUTER);

            for (int i = 0; i < errmsg; i++)
            {
                sub_4D0C24(yw, lngstr, strs[i]);
            }
        }
    }
}

NC_STACK_ypabact * NC_STACK_ypaworld::yw_getHostByOwner(uint8_t owner)
{
    for( NC_STACK_ypabact* &bct : _unitsList )
    {
        if ( bct->_owner == owner && bct->_bact_type == BACT_TYPES_ROBO )
            return bct;
    }

    return nullptr;
}

NC_STACK_ypabact * NetGetBactByID(NC_STACK_ypabact *host, uint32_t id)
{
    if ( id == host->_gid )
        return host;

    for( NC_STACK_ypabact* &comm : host->_kidList )
    {
        if ( id == comm->_gid )
            return comm;

        for( NC_STACK_ypabact* &unit : comm->_kidList )
        {
            if ( unit->_gid == id)
                return unit;
        }
    }

    yw_netReportError(host, id);

    return nullptr;
}

void yw_netBakeVhcl(NC_STACK_ypabact *bact, uamessage_vhclData *dat, int id, int interpolate)
{
    vhcldata *common = nullptr;
    vhcldataE *extended = nullptr;

    if ( id >= 1024 )
    {
        log_netlog("Vehicle Buffer overflow!!! more than 500 vehicles\n");
        return;
    }

    if ( interpolate )
    {
        uamessage_vhclDataI *datI = static_cast<uamessage_vhclDataI *>(dat);
        if (datI)
        {
            common = &datI->data[id];
        }
    }
    else
    {
        uamessage_vhclDataE *datE = static_cast<uamessage_vhclDataE *>(dat);
        if (datE)
        {
            common = &datE->data[id];
            extended = &datE->data[id];
        }
    }

    if (!common)
    {
        log_netlog("yw_netBakeVhcl ERROR #1\n");
        return;
    }

    common->pos_x = (int32_t)bact->_position.x / 2;
    common->pos_y = (int32_t)bact->_position.y / 2;
    common->pos_z = (int32_t)bact->_position.z / 2;

    if ( !interpolate && extended)
    {
        extended->speed = bact->_fly_dir * bact->_fly_dir_length;
    }

    if ( bact->getBACT_viewer() && (bact->_status_flg & BACT_STFLAG_LAND) )
    {
        float len = bact->_viewer_overeof - bact->_overeof;
        common->pos_y += (int32_t)len / 2;
    }

    if ( bact->_bact_type == BACT_TYPES_GUN )
    {
        common->pos_x = (int32_t)bact->_old_pos.x / 2;
        common->pos_y = (int32_t)bact->_old_pos.y / 2;
        common->pos_z = (int32_t)bact->_old_pos.z / 2;

        common->specialinfo |= vhcldata::SI_YPAGUN;
    }
    else
    {
        common->specialinfo &= ~vhcldata::SI_YPAGUN;
    }

    vec3d out = bact->_rotation.GetEuler();

    common->roll = out.x * C_127_2PI;
    common->pitch = out.y * C_127_2PI;
    common->yaw = out.z * C_127_2PI;

    common->specialinfo &= ~vhcldata::SI_UNK;
    common->ident = bact->_gid;

    if ( bact->_status_flg & BACT_STFLAG_NORENDER )
        common->specialinfo |= vhcldata::SI_NORENDER;
    else
        common->specialinfo &= ~vhcldata::SI_NORENDER;

    if ( bact->_status_flg & BACT_STFLAG_LAND )
        common->specialinfo |= vhcldata::SI_LAND;
    else
        common->specialinfo &= ~vhcldata::SI_LAND;

    if ( bact->_bact_type == BACT_TYPES_ROBO )
        common->specialinfo |= vhcldata::SI_ROBO;
    else
        common->specialinfo &= ~vhcldata::SI_ROBO;

    if ( bact->_status_flg & BACT_STFLAG_DSETTED )
        common->specialinfo |= vhcldata::SI_DSETTED;
    else
        common->specialinfo &= ~vhcldata::SI_DSETTED;

    bact->_status_flg &= ~BACT_STFLAG_DSETTED;

    common->energy = bact->_energy;
    common->vp = 0;
}

bool yw_prepareVHCLData(NC_STACK_ypaworld *yw, uamessage_vhclData *dat)
{
    NC_STACK_ypabact *fndRobo = nullptr;

    for( NC_STACK_ypabact* &robo : yw->_unitsList)
    {
        if ( yw->_userRobo == robo )
        {
            fndRobo = robo;
            break;
        }
    }

    if ( !fndRobo )
    {
        log_netlog("CollectVehicleData: My Robo doesn't exist!\n");
        return false;
    }

    yw_netBakeVhcl(fndRobo, dat, 0, yw->_netInterpolate);
    dat->owner = fndRobo->_owner;

    int num = 1;

    for( NC_STACK_ypabact* &comm : fndRobo->_kidList )
    {
        if (num >= 1023)
            break;

        yw_netBakeVhcl(comm, dat, num, yw->_netInterpolate);
        num++;

        for( NC_STACK_ypabact* &unit : comm->_kidList )
        {
            if ( num >= 1023 )
                break;
            yw_netBakeVhcl(unit, dat, num, yw->_netInterpolate);

            num++;
        }
    }

    dat->hdr.number = num;

    if (yw->_netInterpolate )
    {
        uamessage_vhclDataI *datI = static_cast<uamessage_vhclDataI *>(dat);
        for(int i = 0; i < datI->hdr.number; i++)
        {
            if ( datI->data[i].ident < 0xFFFF )
                log_netlog("\n+++ CVD: i send nonsens! (ident %d)\n", datI->data[i].ident);
        }
    }
    else
        log_netlog("\n+++ CVD: Extrapolating ????\n");

    return true;
}

void yw_cleanPlayer(NC_STACK_ypaworld *yw, const std::string &name, uint8_t owner, uint8_t mode)
{
    uint8_t own;
    if ( mode )
    {
        own = owner;
    }
    else
    {
        own = 0;

        while (true)
        {
            if (own >= 8)
            {
                log_netlog("destroy player: robo of player %s not found!\n", name.c_str());
                log_netlog("In cases of trouble with other players this is no problem\n");
                return;
            }

            if ( !StriCmp(yw->_GameShell->netPlayers[own].Name, name) && yw->_GameShell->netPlayers[own].DestroyFlags == 0 )
                break;

            own++;
        }
    }

    NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(own);
    if ( bhost )
    {
        yw->NetRemove(bhost);
        yw->_GameShell->netPlayers[own].DestroyFlags = 3;
    }
}

void NC_STACK_ypaworld::yw_netApplyVhclDataI(NC_STACK_ypabact *bact, uamessage_vhclDataI *dat, int id, uint32_t timestamp)
{
    if ( id < dat->hdr.number )
    {
        vec3d v49;
        v49.x = 2 * dat->data[id].pos_x;
        v49.y = 2 * dat->data[id].pos_y;
        v49.z = 2 * dat->data[id].pos_z;

        if ( v49.x < 0.0 || v49.x > bact->_wrldSize.x || v49.z > 0.0 || v49.z < bact->_wrldSize.y )
            log_netlog(
                "\n+++ EVD: impossible position x %7.2f(%d) z %7.2f(%d) of object %d\n",
                v49.x,
                dat->data[id].pos_x,
                v49.z,
                dat->data[id].pos_z,
                bact->_gid);

        float dtime = dat->hdr.diffTime * 0.001;

        vec3d tmp = (v49 - bact->_old_pos) / (dtime * 6.0);

        bact->_fly_dir_length = tmp.normalise();

        if ( bact->_fly_dir_length > 0.0001 )
            bact->_fly_dir = tmp;

        bact->_position = bact->_old_pos;
        bact->_old_pos = v49;

        if ( dat->data[id].specialinfo & vhcldata::SI_DSETTED )
        {
            bact->_position = bact->_old_pos;
            bact->_fly_dir_length = 0;
        }

        vec3d v47 = vec3d(dat->data[id].roll, dat->data[id].pitch, dat->data[id].yaw)  *  C_2PI_127;

        mat3x3 out = mat3x3::Euler(v47);

        bact->_netDRot = (out - bact->_netRotation) / dtime;

        bact->_rotation = bact->_netRotation;
        bact->_netRotation = out;

        if ( dat->data[id].specialinfo & vhcldata::SI_NORENDER )
            bact->_status_flg |= BACT_STFLAG_NORENDER;

        if ( dat->data[id].specialinfo & vhcldata::SI_LAND )
            bact->_status_flg |= BACT_STFLAG_LAND;
        else
            bact->_status_flg &= ~BACT_STFLAG_LAND;

        bact->_lastFrmStamp = timestamp;
        bact->_energy = dat->data[id].energy;
    }
}

void NC_STACK_ypaworld::yw_netApplyVhclDataE(NC_STACK_ypabact *bact, uamessage_vhclDataE *dat, int id, uint32_t timestamp)
{
    if ( dat->hdr.number > id )
    {
        int32_t tmstmp = timestamp - bact->_lastFrmStamp;
        if ( tmstmp > 2 )
        {
            bact->_old_pos = bact->_position;

            bact->_position.x = 2 * dat->data[id].pos_x;
            bact->_position.y = 2 * dat->data[id].pos_y;
            bact->_position.z = 2 * dat->data[id].pos_z;

            vec3d v73 = dat->data[id].speed;

            float dtime = tmstmp * 0.001;

            bact->_netDSpeed = (v73 - bact->_fly_dir * bact->_fly_dir_length) / dtime;

            float spd = bact->_netDSpeed.length();

            if ( spd > maxSpeed )
            {
                if ( bact->_bact_type != BACT_TYPES_MISSLE )
                {
                    log_netlog("d_speed max: %10.5f / class %d dof.v old %10.5f with net_time %4.3f\n", spd, bact->_bact_type, bact->_fly_dir_length, dtime);
                    maxSpeed = spd;
                }
            }

            if ( spd > 400.0 )
            {
                bact->_netDSpeed *= 4.0 / spd;
            }

            if ( bact->_bact_type != BACT_TYPES_GUN && bact->_bact_type != BACT_TYPES_ROBO )
            {
                bact->_fly_dir_length = v73.length();

                if ( bact->_fly_dir_length > 0.001 )
                {
                    bact->_fly_dir = v73 / bact->_fly_dir_length;
                }
            }
            else
            {
                bact->_fly_dir = (bact->_position - bact->_old_pos) / (dtime * 6.0);

                bact->_fly_dir_length = bact->_fly_dir.length();
                if ( bact->_fly_dir_length > 0.001 )
                {
                    bact->_fly_dir = bact->_fly_dir / bact->_fly_dir_length;
                }

                if ( bact->_bact_type == BACT_TYPES_ROBO )
                {
                    bact->_fly_dir.z = 0;
                    bact->_fly_dir.x = 0;
                }

                bact->_netDSpeed = vec3d(0.0, 0.0, 0.0);
            }

            if ( dat->data[id].specialinfo & vhcldata::SI_DSETTED )
            {
                bact->_old_pos = bact->_position;
                bact->_fly_dir_length = 0;
            }

            vec3d rot;
            rot.x = dat->data[id].roll * C_2PI_127;
            rot.y = dat->data[id].pitch * C_2PI_127;
            rot.z = dat->data[id].yaw * C_2PI_127;

            mat3x3 out = mat3x3::Euler(rot);

            bact->_netDRot = (out - bact->_netRotation) / dtime;

            bact->_rotation = out;
            bact->_netRotation = out;

            if ( dat->data[id].specialinfo & vhcldata::SI_NORENDER )
                bact->_status_flg |= BACT_STFLAG_NORENDER;

            if ( dat->data[id].specialinfo & vhcldata::SI_LAND )
                bact->_status_flg |= BACT_STFLAG_LAND;
            else
                bact->_status_flg &= ~BACT_STFLAG_LAND;

            bact->_lastFrmStamp = timestamp;

            if ( bact->_status_flg & BACT_STFLAG_LAND )
            {
                ypaworld_arg136 v69;
                v69.stPos = bact->_position;
                v69.vect = bact->_rotation.AxisY() * 200.0;
                v69.flags = 0;

                ypaworld_func136(&v69);

                if ( v69.isect )
                    bact->_position = v69.isectPos - bact->_rotation.AxisY() * bact->_overeof;
            }

            bact->_energy = dat->data[id].energy;
        }
    }
}

void NC_STACK_ypaworld::yw_processVhclDataMsgs(uamessage_vhclData *msg, NC_STACK_ypabact *host_node)
{
    uamessage_vhclDataI *datI = nullptr;
    uamessage_vhclDataE *datE = nullptr;

    if (_netInterpolate)
        datI = static_cast<uamessage_vhclDataI *>(msg);
    else
        datE = static_cast<uamessage_vhclDataE *>(msg);

    if (!datI && !datE)
    {
        log_netlog("yw_processVhclDataMsgs ERROR #1\n");
        return;
    }

    for(int i = msg->hdr.number - 1; i >= 0; i--)
    {
        NC_STACK_ypabact *bact = nullptr;

        uint32_t ident = 0;

        if (datI)
            ident = datI->data[i].ident;
        else
            ident = datE->data[i].ident;

        bact = NetGetBactByID(host_node, ident);

        if ( !bact )
            log_netlog("+++ EVD: Haven't found vehicle ident %d  from owner %d (%dsec)\n", ident, host_node->_owner, _timeStamp / 1000);
        else
        {
            if ( _netInterpolate )
                yw_netApplyVhclDataI(bact, datI, i, _timeStamp);
            else
                yw_netApplyVhclDataE(bact, datE, i, _timeStamp);
        }
    }
}

int yw_netGetUnitsCount(NC_STACK_ypabact *host)
{
    int count = 1 + host->_kidList.size();

    for ( NC_STACK_ypabact* &comm : host->_kidList )
        count += comm->_kidList.size();

    return count;
}

NC_STACK_ypabact * yw_netGetMissileByID(NC_STACK_ypabact *host, uint32_t id)
{
    for (NC_STACK_ypamissile* &miss : host->_missiles_list)
    {
        if ( miss->_gid == id )
            return miss;
    }

    for ( NC_STACK_ypabact* &comm : host->_kidList )
    {
        for (NC_STACK_ypamissile* &miss : comm->_missiles_list)
        {
            if ( miss->_gid == id )
                return miss;
        }

        for ( NC_STACK_ypabact* &unit : comm->_kidList )
        {
            for (NC_STACK_ypamissile* &miss : unit->_missiles_list)
            {
                if ( miss->_gid == id )
                    return miss;
            }
        }
    }

    yw_netReportError(host, id);

    return nullptr;
}

NC_STACK_ypabact * yw_netGetMissileOfBact(NC_STACK_ypabact *host, uint32_t mslId, uint32_t bactId)
{
    if ( bactId == host->_gid )
    {
        for (NC_STACK_ypamissile* &miss : host->_missiles_list)
        {
            if ( mslId == miss->_gid )
                return miss;
        }
    }
    else
    {
        for (NC_STACK_ypabact* &comm : host->_kidList)
        {
            if ( bactId == comm->_gid )
            {
                for (NC_STACK_ypamissile* &miss : comm->_missiles_list)
                {
                    if ( mslId == miss->_gid )
                        return miss;
                }

                goto yw_netGetMissileOfBact_NOTFOUND;
            }

            for (NC_STACK_ypabact* &unit : comm->_kidList )
            {
                if ( unit->_gid == bactId)
                {
                    for (NC_STACK_ypamissile* &miss : unit->_missiles_list)
                    {
                        if ( mslId == miss->_gid )
                            return miss;
                    }

                    goto yw_netGetMissileOfBact_NOTFOUND;
                }
            }
        }
    }

yw_netGetMissileOfBact_NOTFOUND:

    yw_netReportError(host, mslId);

    return nullptr;
}

void yw_netAddVhclUpdData(vhclUpdData *dat, uint8_t type, NC_STACK_ypabact *bact)
{
    dat->type = type;
    dat->pos = bact->_position;
    dat->status = bact->_status;
    dat->status_flg = bact->_status_flg;
    dat->gid = bact->_gid;
    dat->vhclID = bact->_vehicleID;
    dat->engy = bact->_energy;

    vec3d out = bact->_rotation.GetEuler();

    dat->rot_x = out.x * C_127_2PI;
    dat->rot_y = out.y * C_127_2PI;
    dat->rot_z = out.z * C_127_2PI;
}

void yw_netUpdDataVhcl(vhclUpdData *dat, NC_STACK_ypabact *bact, char owner, NC_STACK_yparobo *host_station)
{
    bact->_owner = owner;

    bact->_rotation = mat3x3::Euler( vec3d(dat->rot_x, dat->rot_y, dat->rot_z) * C_2PI_127 );

    bact->_host_station = host_station;
    bact->_gid = dat->gid;
    bact->_energy = dat->engy;
    bact->_status_flg = dat->status_flg;
    bact->_status = dat->status;

    setState_msg sstt;

    if ( bact->_status_flg & BACT_STFLAG_DEATH2 )
    {
        sstt.newStatus = BACT_STATUS_NOPE;
        sstt.unsetFlags = 0;
        sstt.setFlags = BACT_STFLAG_DEATH2;
    }
    else if ( bact->_status_flg & BACT_STFLAG_FIRE )
    {
        sstt.newStatus = BACT_STATUS_NOPE;
        sstt.unsetFlags = 0;
        sstt.setFlags = BACT_STFLAG_FIRE;
    }
    else
    {
        sstt.unsetFlags = 0;
        sstt.setFlags = 0;
        sstt.newStatus = dat->status;
    }

    bact->SetStateInternal(&sstt);
}

void yw_netSendUpdate(NC_STACK_ypaworld *yw, uint8_t owner, const char *recvID)
{
    if ( !owner )
    {
        log_netlog("\n+++ UPD: Owner 0 requested update???\n");
        return;
    }

    if ( !recvID )
    {
        log_netlog("\n+++ UPD: No receiver given for Update\n");
        return;
    }

    static uamessage_update updinf;

    NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(owner);

    if ( !bhost )
    {
        log_netlog("\n+++ UPD:No Robo found for owner %d/receiver %s\n", owner, recvID);
        return;
    }

    int numb = 1;

    yw_netAddVhclUpdData(updinf.data, 1, bhost);

    for(NC_STACK_ypamissile* &miss : bhost->_missiles_list )
    {
        yw_netAddVhclUpdData(&updinf.data[numb], 4, miss);

        numb++;

        if ( numb >= 1023 )
            break;
    }

    for(NC_STACK_ypabact* &comnd : bhost->_kidList)
    {
        bool isrobogun = false;

        if ( comnd->_bact_type == BACT_TYPES_GUN )
        {
            NC_STACK_ypagun *gn = dynamic_cast<NC_STACK_ypagun *>(comnd);
            if ( gn )
                isrobogun = gn->IsRoboGun();
        }

        if ( isrobogun )
            yw_netAddVhclUpdData(&updinf.data[numb], 5, comnd);
        else
            yw_netAddVhclUpdData(&updinf.data[numb], 2, comnd);

        numb++;

        if ( numb >= 1023 )
            break;

        for(NC_STACK_ypamissile* &miss : comnd->_missiles_list)
        {
            yw_netAddVhclUpdData(&updinf.data[numb], 4, miss);

            numb++;

            if ( numb >= 1023 )
                break;
        }

        for(NC_STACK_ypabact* &slv : comnd->_kidList)
        {
            yw_netAddVhclUpdData(&updinf.data[numb], 3, slv);

            numb++;

            if ( numb >= 1023 )
                break;

            for(NC_STACK_ypamissile* &miss : slv->_missiles_list)
            {
                yw_netAddVhclUpdData(&updinf.data[numb], 4, miss);

                numb++;

                if ( numb >= 1023 )
                    break;
            }
        }
    }

    updinf.data[numb].type = 0;
    numb++;

    updinf.owner = owner;
    updinf.sz = ((char *)&updinf.data[numb] - (char *)&updinf);

    updinf.msgID = UAMSG_UPDATE;
    updinf.num = numb;

    if ( yw->NetSendMessage(&updinf, updinf.sz, recvID, true) )
        log_netlog("\n+++ UPD: Ok, sent Update from owner %d to reciever %s\n", owner, recvID);
    else
        log_netlog("\n+++ UPD: Send-Error. Hmmmm...\n");
}

bool yw_netRecvUpdate(NC_STACK_ypaworld *yw, uamessage_update *msg, int owner)
{
    NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(owner);

    if ( bhost )
    {
        yw->NetRemove(bhost);

        int id = 0;

        NC_STACK_yparobo *currHost = nullptr;
        NC_STACK_ypabact *currComm = nullptr;
        World::RefBactList *hostList = nullptr;
        World::RefBactList::iterator hostLstIt;
        NC_STACK_ypabact *lastBct = nullptr;

        while ( msg->data[id].type != 0 )
        {
            ypaworld_arg146 newVhcl;
            ypaworld_arg146 newMiss;

            vhclUpdData *dat = &msg->data[id];

            switch ( dat->type )
            {
            case 1:
            {
                newVhcl.pos = dat->pos;
                newVhcl.vehicle_id = dat->vhclID;

                NC_STACK_ypabact *tmp = yw->ypaworld_func146(&newVhcl);

                currHost = dynamic_cast<NC_STACK_yparobo *>(tmp);

                if ( !currHost )
                {
                    log_netlog("RESTORE: Unable to create robo\n");
                    return false;
                }

                lastBct = currHost;

                hostList = &currHost->_kidList;

                hostLstIt = hostList->begin(); //CheckIT may be it must iterate to first robogun?

                if ( hostLstIt == hostList->end() )
                    hostList = nullptr;

                yw_netUpdDataVhcl(dat, currHost, owner, nullptr);

                yw->ypaworld_func134(currHost);
            }
            break;

            case 5:
            {
                if ( !hostList || hostLstIt == hostList->end())
                    break;

                yw_netUpdDataVhcl(dat, *hostLstIt, owner, currHost);

                //Find next host gun
                for (; hostLstIt != hostList->end(); hostLstIt++)
                {
                    NC_STACK_ypabact *bct = *hostLstIt;
                    if ( bct->_bact_type == BACT_TYPES_GUN )
                    {
                        NC_STACK_ypagun *gn = dynamic_cast<NC_STACK_ypagun *>(bct);

                        if (gn && gn->IsRoboGun())
                            break;
                    }
                }

                if ( hostLstIt == hostList->end() )
                    hostList = nullptr;
            }
            break;

            case 2:
            {
                newVhcl.pos = dat->pos;
                newVhcl.vehicle_id = dat->vhclID;
                currComm = yw->ypaworld_func146(&newVhcl);

                if ( !currComm )
                {
                    log_netlog("RESTORE: Unable to create cmdr\n");
                    return false;
                }

                lastBct = currComm;

                yw_netUpdDataVhcl(dat, currComm, owner, currHost);

                currHost->AddSubject(currComm);
            }
            break;

            case 3:
            {
                newVhcl.pos = dat->pos;
                newVhcl.vehicle_id = dat->vhclID;

                NC_STACK_ypabact *tmp = yw->ypaworld_func146(&newVhcl);
                if ( !tmp )
                {
                    log_netlog("RESTORE: Unable to create slave\n");
                    return false;
                }

                lastBct = tmp;

                yw_netUpdDataVhcl(dat, tmp, owner, currHost);

                currComm->AddSubject(tmp);
            }
            break;

            case 4:
            {
                newMiss.pos = dat->pos;
                newMiss.vehicle_id = dat->vhclID;
                NC_STACK_ypamissile *tmp = yw->ypaworld_func147(&newMiss);

                if ( !tmp )
                {
                    log_netlog("RESTORE: Unable to create weapon\n");
                    return false;
                }

                yw_netUpdDataVhcl(dat, tmp, owner, currHost);

                tmp->_kidRef.Detach();
                tmp->_parent = nullptr;

                lastBct->_missiles_list.push_back(tmp);

                tmp->SetLauncherBact(lastBct);
            }
            break;

            default:
                break;
            }

            id++;
        }
    }
    return true;
}

NC_STACK_ypabact * yw_netFindReorderUnit(NC_STACK_ypabact *bact_host, uint32_t ID)
{
    if ( ID == bact_host->_gid )
        return bact_host;

    for ( NC_STACK_ypabact* &comm : bact_host->_kidList )
    {
        if ( ID == comm->_gid )
            return comm;

        for ( NC_STACK_ypabact* &unit : comm->_kidList )
        {
            if ( ID == unit->_gid )
                return unit;

            for ( NC_STACK_ypabact* &uniunit : unit->_kidList )
            {
                if ( ID == uniunit->_gid )
                    return uniunit;
            }
        }
    }

    yw_netReportError(bact_host, ID);
    return nullptr;
}

std::string yw_corruptionCheck(UserData *usr)
{
    NC_STACK_ypaworld *ywo = usr->p_YW;
    NC_STACK_ypabact *found = nullptr;

    if ( ywo->_timeStamp - usr->deadCheckTime >= 100000 )
    {
        usr->deadCheckTime = ywo->_timeStamp;

        for ( NC_STACK_ypabact* &station : ywo->_unitsList )
        {
            if ( station->_owner != 0 && station->_owner != usr->netPlayerOwner )
            {
                for ( NC_STACK_ypabact* &comm : station->_kidList )
                {
                    for ( NC_STACK_ypabact* &unit : comm->_kidList )
                    {
                        if ( ywo->_timeStamp - unit->_lastFrmStamp > 180000 )
                        {
                            found = unit;
                            break;
                        }
                    }

                    if ( found )
                        break;

                    if ( ywo->_timeStamp - comm->_lastFrmStamp > 180000 )
                    {
                        found = comm;
                        break;
                    }
                }

                if ( found )
                    break;

                if ( ywo->_timeStamp - station->_lastFrmStamp > 180000 )
                {
                    found = station;
                    break;
                }
            }

        }

        if ( found )
        {
            log_netlog("\n+++ CC: found old vehicle id %d, class %d, owner %d at time %d. Request update\n", found->_gid, found->_bact_type, found->_owner, ywo->_timeStamp / 1000);
            return usr->netPlayers[found->_owner].Name;
        }
    }
    return "";
}

void yw_HandleNetMsg(NC_STACK_ypaworld *yw)
{
    UserData *usr = yw->_GameShell;

    uint32_t upd_time;

    if ( SPEED_DOWN_NET )
        upd_time = 1400;
    else
        upd_time = usr->update_time_norm;

    if ( yw->_timeStamp - yw->_netUpdateTimeStamp > upd_time && usr->netProblem != 1 )
    {
        uamessage_vhclData *vhcldata;
        if ( yw->_netInterpolate )
        {
            vhcldata = &vhcldata_interpolate;
            vhcldata_interpolate.msgID = UAMSG_VHCLDATA_I;
        }
        else
        {
            vhcldata = &vhcldata_exact;
            vhcldata_exact.msgID = UAMSG_VHCLDATA_E;
        }

        vhcldata->tstamp = yw->_timeStamp;

        if ( yw_prepareVHCLData(yw, vhcldata) )
        {
            if ( yw->_netInterpolate )
                vhcldata->hdr.size = ((char *)&vhcldata_interpolate.data[ vhcldata->hdr.number ]) - ((char *)vhcldata);
            else
                vhcldata->hdr.size = ((char *)&vhcldata_exact.data[ vhcldata->hdr.number ]) - ((char *)vhcldata);

            vhcldata->hdr.diffTime = yw->_timeStamp - yw->_netUpdateTimeStamp;

            yw->NetBroadcastMessage(vhcldata, vhcldata->hdr.size, false);
        }

        yw->_netUpdateTimeStamp = yw->_timeStamp;
    }

    if ( usr->isHost )
    {
        if ( yw->_isNetGameStarted )
        {
            if ( usr->sendScoreCountDown < 0 )
            {
                uamessage_score scoreMsg;
                scoreMsg.owner = usr->netPlayerOwner;
                scoreMsg.msgID = UAMSG_SCORE;

                for(int i = 0; i < 8; i++)
                    scoreMsg.status[i] = yw->_gameplayStats[i];

                yw->NetBroadcastMessage(&scoreMsg, sizeof(scoreMsg), false);

                usr->sendScoreCountDown = 1500;
            }
            else
            {
                usr->sendScoreCountDown -= usr->DTime;
            }

        }
    }

    uint32_t msgcount = 0;
    std::string err_sender;

    windp_recvMsg recvMsg;

    while ( yw->_netDriver->Recv(&recvMsg) )
    {
        if (recvMsg.msgType != RECVMSG_NONE)
        {
            usr->netrecv_count += recvMsg._data.size();

            msgcount++;

            if ( yw->_levelInfo.State != TLevelInfo::STATE_ABORTED || !yw->_isNetGameStarted )
            {
                if ( yw->_netDriver->GetPlayerCount() * 10 >= msgcount )
                {
                    yw->_netInfoOverkill = false;
                }
                else
                {
                    yw->_netInfoOverkill = true;
                    log_netlog("Info overkill !!! (msg-count %d at %ds)\n", msgcount, yw->_timeStamp / 1000);
                    usr->problemTimer = 4000;
                }

                err_sender[0] = 0;

                switch ( recvMsg.msgType )
                {
                case RECVMSG_CREATEPLAYER:
                {

                    if ( usr->isHost && usr->remoteMode && usr->netSelMode == UserData::NETSCREEN_INSESSION )
                    {
                        if ( usr->netLevelID > 0 && usr->netLevelID < 256 )
                        {
                            uamessage_lobbyInit lbyMsg;
                            strncpy(lbyMsg.hostName, usr->netPlayerName.c_str(), sizeof(lbyMsg.hostName) - 1); // Always NUL-terminated.
                            lbyMsg.hostName[sizeof(lbyMsg.hostName) - 1] = 0;
                            lbyMsg.msgID = UAMSG_LOBBYINIT;
                            lbyMsg.lvlID = usr->netLevelID;
                            lbyMsg.owner = 0;

                            yw->NetBroadcastMessage(&lbyMsg, sizeof(lbyMsg), true);
                        }
                    }

                    uamessage_welcome wlcmMsg;
                    wlcmMsg.owner = 0;
                    wlcmMsg.msgID = UAMSG_WELCOME;
                    wlcmMsg.fraction = usr->SelectedFraction;
                    wlcmMsg.rdy = usr->rdyStart;

                    yw->NetSendMessage(&wlcmMsg, sizeof(wlcmMsg), recvMsg.senderName, true);

                    if ( usr->netLevelID )
                        yw->SendCRC(usr->netLevelID);

                    // Not simply the last row: when two players join at the same moment, both
                    // are in the list before the first of them is announced here.
                    const int32_t row = yw->_netDriver->GetPlayerIndex(recvMsg.senderName);

                    if ( row >= 0 && (size_t)row < usr->lobbyPlayers.size() )
                    {
                        usr->lobbyPlayers[row].Name = recvMsg.senderName;
                        usr->lobbyPlayers[row].Welcomed = true;
                    }
                }
                break;

                case RECVMSG_DESTROYPLAYER:
                {
                    bool itisI = false;
                    bool plFound = false;

                    if ( !StriCmp(usr->netPlayerName, recvMsg.senderName) )
                    {
                        itisI = true;
                        yw->_levelInfo.State = TLevelInfo::STATE_ABORTED;
                    }

                    for(size_t i = 0; i < usr->lobbyPlayers.size(); i++)
                    {
                        if ( !StriCmp(usr->lobbyPlayers[i].Name, recvMsg.senderName) )
                        {
                            for (size_t j = i; j < usr->lobbyPlayers.size() - 1; j++)
                                usr->lobbyPlayers[j] = usr->lobbyPlayers[ j + 1 ];

                            plFound = true;
                            break;
                        }
                    }

                    log_netlog(">>> Received a destroy player for %s at %d\n", recvMsg.senderName.c_str(), yw->_timeStamp / 1000);

                    if ( !usr->HasInited && plFound)
                    {
                        for ( UserData::TNetPlayerData &pl : usr->netPlayers )
                        {
                            if ( !StriCmp(pl.Name, recvMsg.senderName) )
                            {
                                if ( pl.Status != 3 )
                                    pl.Status = 4;
                                break;
                            }
                        }

                        if ( !yw->_isNetGameStarted && !itisI )
                        {
                            if ( usr->netProblem != 3 )
                            {
                                usr->netProblem = 4;
                                usr->netProblemCountDown = 15000;
                            }
                        }

                        yw_cleanPlayer(yw, recvMsg.senderName, 0, 0);
                    }
                    else
                    {
                        if ( plFound )
                            log_netlog("    but netgame was not startet!\n");
                        else
                            log_netlog("    but the player doesn't exist anymore!\n");
                    }
                }
                break;

                case RECVMSG_HOST:
                    usr->isHost = true;
                    if ( !yw->_isNetGameStarted )
                    {
                        int v70 = 0;
                        yw->_netDriver->LockSession(&v70);

                        usr->rdyStart = true;
                        usr->blocked = false;

                        int32_t index = yw->_netDriver->GetMyIndex();
                        if ( index != -1 )
                            usr->lobbyPlayers[index].Ready = true;
                    }
                    break;

                case RECVMSG_NORMAL:
                {
                    size_t msgSizes = 0;
                    uint32_t msgcnt = 0;

                    while ( 1 )
                    {
                        msgcnt++;

                        if ( msgcnt > 100 )
                        {
                            log_netlog("Strange Number of Messages (>100)\n");
                            break;
                        }

                        if ( msgSizes > recvMsg._data.size() )
                        {
                            log_netlog("    invalid message offset %zu beyond packet size %zu\n",
                                       msgSizes, recvMsg._data.size());
                            break;
                        }

                        const size_t remaining = recvMsg._data.size() - msgSizes;
                        if ( remaining < sizeof(uamessage_base) )
                        {
                            log_netlog("    truncated network message header: %zu byte(s) remain\n", remaining);
                            break;
                        }

                        uamessage_base baseHeader;
                        memcpy(&baseHeader, recvMsg.data, sizeof(baseHeader));
                        const uint32_t msgID = baseHeader.msgID;
                        HNDL_MSG[ msgcnt ] = msgID;

                        size_t msg_size = yw_handleNormMsg(yw, &recvMsg, remaining, &err_sender);

                        if ( !msg_size )
                        {
                            log_netlog("    rejected message was number %d and message before was type %d\n", msgcnt, HNDL_MSG[ msgcnt - 1 ]);
                            log_netlog("    current offset is %zu, size is %zu\n", msgSizes, recvMsg._data.size());
                            break;
                        }

                        if ( msg_size < sizeof(uamessage_base) )
                        {
                            log_netlog("Error: Message %d has strange size %d!\n", msgID, msg_size);
                            break;
                        }

                        msgSizes += msg_size;

                        if ( msgSizes >= recvMsg._data.size() )
                            break;
                        else
                            recvMsg.data = (char *)recvMsg.data + msg_size;
                    }
                    if (msgcnt == 1)
                        printf("RECVMSG_NORMAL ID %d\n", HNDL_MSG[1]);
                    printf("RECVMSG_NORMAL msgcnt %d\n", msgcnt);

                    std::string crpt = yw_corruptionCheck(usr);
                    if ( !crpt.empty() )
                        err_sender = crpt;
                }
                break;

                default:
                    break;
                }

                if ( !err_sender.empty() )
                {
                    // One REQUPDATE per peer while its update is pending and
                    // per World::NetUpdate::RequestIntervalMs, however many
                    // errors this frame's messages reported.
                    const uint32_t netNow = static_cast<uint32_t>(yw->_timeStamp);
                    for (UserData::TNetPlayerLobbyData &pl : usr->lobbyPlayers)
                    {
                        if (StriCmp(pl.Name, err_sender) == 0)
                        {
                            if ( pl.Update.MayRequest(netNow) )
                            {
                                log_netlog("Drastic Error: Request Update from %s\n", err_sender.c_str());

                                uamessage_requpdate updMsg;
                                updMsg.msgID = UAMSG_REQUPDATE;
                                updMsg.owner = usr->netPlayerOwner;

                                yw->NetSendMessage(&updMsg, sizeof(updMsg), err_sender, true);

                                pl.Update.Requested(netNow);
                            }
                            break;
                        }
                    }
                }
            }
        }
    }

    usr->netrecv_time += yw->_updateMessage.frameTime;

    if ( usr->netrecv_time > 3000 )
    {
        if ( usr->netrecv_time )
        {
            usr->netrecv_speed = 1000 * usr->netrecv_count / usr->netrecv_time;
            usr->netsend_speed = 1000 * usr->netsend_count / usr->netrecv_time;
        }

        if ( usr->netrecv_bpsMin )
        {
            if ( usr->netrecv_bpsMin > usr->netrecv_speed )
                usr->netrecv_bpsMin = usr->netrecv_speed;
        }
        else
        {
            usr->netrecv_bpsMin = usr->netrecv_speed;
        }

        if ( usr->netsend_bpsMin )
        {
            if ( usr->netsend_bpsMin > usr->netsend_speed )
                usr->netsend_bpsMin = usr->netsend_speed;
        }
        else
        {
            usr->netsend_bpsMin = usr->netsend_speed;
        }

        if ( usr->netrecv_bpsMax < usr->netrecv_speed )
            usr->netrecv_bpsMax = usr->netrecv_speed;

        if ( usr->netsend_bpsMax < usr->netsend_speed )
            usr->netsend_bpsMax = usr->netsend_speed;

        usr->netsend_bpsAvr = (usr->netsend_bpsAvr * usr->net_gcnt + usr->netsend_speed) / (usr->net_gcnt + 1);
        usr->netrecv_bpsAvr = (usr->netrecv_bpsAvr * usr->net_gcnt + usr->netrecv_speed) / (usr->net_gcnt + 1);

        if ( usr->net_packet_cnt )
            usr->net_packet_size = usr->netsend_count / usr->net_packet_cnt;

        usr->net_packet_avr = (usr->net_packet_avr * usr->net_gcnt + usr->net_packet_size) / (usr->net_gcnt + 1);

        usr->net_gcnt++;

        usr->netrecv_count = 0;
        usr->netsend_count = 0;
        usr->net_packet_cnt = 0;
        usr->netrecv_time = 0;
    }
}

