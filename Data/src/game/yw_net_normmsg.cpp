// Network game messages: validation and handling of every in-game (normal) message type.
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


static bool yw_netValidateNormMsg(NC_STACK_ypaworld *yw, const void *data, size_t remaining,
                                  size_t *messageSize, const char **validationError)
{
    auto fail = [validationError](const char *reason)
    {
        if ( validationError )
            *validationError = reason;
        return false;
    };

    if ( !yw || !yw->_GameShell || !data || remaining < sizeof(uamessage_base) )
        return fail("truncated base header");

    uamessage_base baseMsg;
    memcpy(&baseMsg, data, sizeof(baseMsg));

    if ( baseMsg.owner >= yw->_GameShell->netPlayers.size() )
        return fail("invalid owner");

    const uint8_t *bytes = static_cast<const uint8_t *>(data);
    size_t required = 0;

    switch ( baseMsg.msgID )
    {
    case UAMSG_LOAD:          required = sizeof(uamessage_load); break;
    case UAMSG_NEWVHCL:       required = sizeof(uamessage_newVhcl); break;
    case UAMSG_DESTROYVHCL:   required = sizeof(uamessage_destroyVhcl); break;
    case UAMSG_NEWLEADER:     required = sizeof(uamessage_newLeader); break;
    case UAMSG_NEWWEAPON:     required = sizeof(uamessage_newWeapon); break;
    case UAMSG_SETSTATE:      required = sizeof(uamessage_setState); break;
    case UAMSG_DEAD:          required = sizeof(uamessage_dead); break;
    case UAMSG_VHCLENERGY:    required = sizeof(uamessage_vhclEnergy); break;
    case UAMSG_SECTORENERGY:  required = sizeof(uamessage_sectorEnergy); break;
    case UAMSG_STARTBUILD:    required = sizeof(uamessage_startBuild); break;
    case UAMSG_BUILDINGVHCL:  required = sizeof(uamessage_bldVhcl); break;
    case UAMSG_VIEWER:        required = sizeof(uamessage_viewer); break;
    case UAMSG_SYNCGM:        required = sizeof(uamessage_syncgame); break;
    case UAMSG_HOSTDIE:       required = sizeof(uamessage_hostDie); break;
    case UAMSG_MESSAGE:       required = sizeof(uamessage_message); break;
    case UAMSG_KICK:          required = sizeof(uamessage_kick); break;
    case UAMSG_UPGRADE:       required = sizeof(uamessage_upgrade); break;
    case UAMSG_FRACTION:      required = sizeof(uamessage_fraction); break;
    case UAMSG_WELCOME:       required = sizeof(uamessage_welcome); break;
    case UAMSG_READY:         required = sizeof(uamessage_ready); break;
    case UAMSG_REQUPDATE:     required = sizeof(uamessage_requpdate); break;
    case UAMSG_IMPULSE:       required = sizeof(uamessage_impulse); break;
    case UAMSG_LOGMSG:        required = sizeof(uamessage_logmsg); break;
    case UAMSG_LOBBYINIT:     required = sizeof(uamessage_lobbyInit); break;
    case UAMSG_STARTPLASMA:   required = sizeof(uamessage_startPlasma); break;
    case UAMSG_ENDPLASMA:     required = sizeof(uamessage_endPlasma); break;
    case UAMSG_STARTBEAM:     required = sizeof(uamessage_startBeam); break;
    case UAMSG_ENDBEAM:       required = sizeof(uamessage_endBeam); break;
    case UAMSG_EXIT:          required = sizeof(uamessage_exit); break;
    case UAMSG_SETLEVEL:      required = sizeof(uamessage_setLevel); break;
    case UAMSG_CRC:           required = sizeof(uamessage_crc); break;
    case UAMSG_REQPING:
    case UAMSG_PONG:          required = sizeof(uamessage_ping); break;
    case UAMSG_STARTPROBLEM:  required = sizeof(uamessage_startproblem); break;
    case UAMSG_ENDPROBLEM:    required = sizeof(uamessage_endproblem); break;
    case UAMSG_SCORE:         required = sizeof(uamessage_score); break;

    case UAMSG_VHCLDATA_I:
    case UAMSG_VHCLDATA_E:
    {
        const size_t headerSize = sizeof(uamessage_vhclData);
        if ( remaining < headerSize )
            return fail("truncated vehicle-data header");

        vhcldatahdr header;
        memcpy(&header, bytes + sizeof(uamessage_base), sizeof(header));

        const size_t capacity = baseMsg.msgID == UAMSG_VHCLDATA_I
                                ? sizeof(((uamessage_vhclDataI *)nullptr)->data) / sizeof(vhcldata)
                                : sizeof(((uamessage_vhclDataE *)nullptr)->data) / sizeof(vhcldataE);
        if ( header.number > capacity )
            return fail("vehicle-data count exceeds capacity");

        const size_t elementSize = baseMsg.msgID == UAMSG_VHCLDATA_I ? sizeof(vhcldata) : sizeof(vhcldataE);
        required = headerSize + static_cast<size_t>(header.number) * elementSize;

        if ( header.size != required )
            return fail("vehicle-data size mismatch");
        break;
    }

    case UAMSG_UPDATE:
    {
        const size_t capacity = sizeof(((uamessage_update *)nullptr)->data) / sizeof(vhclUpdData);
        const size_t headerSize = sizeof(uamessage_update) - capacity * sizeof(vhclUpdData);
        if ( remaining < headerSize )
            return fail("truncated update header");

        uint32_t declaredSize = 0;
        uint32_t count = 0;
        memcpy(&declaredSize, bytes + sizeof(uamessage_base), sizeof(declaredSize));
        memcpy(&count, bytes + sizeof(uamessage_base) + sizeof(declaredSize), sizeof(count));

        if ( count == 0 || count > capacity )
            return fail("invalid update count");

        required = headerSize + static_cast<size_t>(count) * sizeof(vhclUpdData);
        if ( declaredSize != required )
            return fail("update size mismatch");
        if ( required > remaining )
            return fail("truncated update payload");

        const uint8_t *records = bytes + headerSize;
        for (uint32_t i = 0; i + 1 < count; i++)
        {
            if ( records[static_cast<size_t>(i) * sizeof(vhclUpdData)] == 0 )
                return fail("early update terminator");
        }

        if ( records[static_cast<size_t>(count - 1) * sizeof(vhclUpdData)] != 0 )
            return fail("missing update terminator");
        break;
    }

    case UAMSG_REORDER:
    {
        const size_t capacity = sizeof(((uamessage_reorder *)nullptr)->units) / sizeof(uint32_t);
        const size_t headerSize = sizeof(uamessage_reorder) - capacity * sizeof(uint32_t);
        if ( remaining < headerSize )
            return fail("truncated reorder header");

        uint32_t count = 0;
        uint32_t declaredSize = 0;
        memcpy(&count, bytes + sizeof(uamessage_base) + 3 * sizeof(uint32_t), sizeof(count));
        memcpy(&declaredSize, bytes + sizeof(uamessage_base) + 4 * sizeof(uint32_t), sizeof(declaredSize));

        if ( count > capacity )
            return fail("reorder count exceeds capacity");

        required = headerSize + static_cast<size_t>(count) * sizeof(uint32_t);
        if ( declaredSize != required )
            return fail("reorder size mismatch");
        break;
    }

    default:
        return fail("unknown message id");
    }

    if ( required > remaining )
        return fail("truncated message payload");

    // Checks against the loaded level run only while one is loaded. Without
    // a level these messages are consumed unapplied (yw_handleNormMsg), so
    // their framing is all that matters, and rejecting them here would drop
    // the rest of the packet.
    const bool levelLoaded = yw_netLevelLoaded(yw);

    switch ( baseMsg.msgID )
    {
    case UAMSG_STARTBUILD:
    {
        if ( !levelLoaded )
            break;

        const uamessage_startBuild *buildMsg = static_cast<const uamessage_startBuild *>(data);
        if ( buildMsg->bproto >= yw->GetBuildProtos().size() )
            return fail("invalid building prototype");

        if ( !yw->IsSector(Common::Point(buildMsg->sec_x, buildMsg->sec_y)) )
            return fail("invalid building sector");
        break;
    }

    case UAMSG_UPGRADE:
    {
        if ( !levelLoaded )
            break;

        const uamessage_upgrade *upgradeMsg = static_cast<const uamessage_upgrade *>(data);
        if ( upgradeMsg->upgradeID < 0 ||
                (size_t)upgradeMsg->upgradeID >= yw->_techUpgrades.size() )
            return fail("invalid upgrade id");
        break;
    }

    case UAMSG_MESSAGE:
        if ( !memchr(static_cast<const uamessage_message *>(data)->message, 0,
                     sizeof(static_cast<const uamessage_message *>(data)->message)) )
            return fail("unterminated chat message");
        break;

    case UAMSG_KICK:
        if ( !memchr(static_cast<const uamessage_kick *>(data)->text, 0,
                     sizeof(static_cast<const uamessage_kick *>(data)->text)) )
            return fail("unterminated kick name");
        break;

    case UAMSG_LOAD:
        if ( static_cast<const uamessage_load *>(data)->level >= yw->_globalMapRegions.MapRegions.size() )
            return fail("invalid load level");
        break;

    case UAMSG_LOBBYINIT:
    case UAMSG_SETLEVEL:
    {
        const uamessage_setLevel *levelMsg = static_cast<const uamessage_setLevel *>(data);
        if ( !memchr(levelMsg->hostName, 0, sizeof(levelMsg->hostName)) )
            return fail("unterminated host name");
        if ( levelMsg->lvlID >= yw->_globalMapRegions.MapRegions.size() )
            return fail("invalid network level");
        break;
    }

    default:
        break;
    }

    if ( messageSize )
        *messageSize = required;
    if ( validationError )
        *validationError = nullptr;
    return true;
}

// Logs a message that is consumed without being applied. There can be many of
// them, so lines are written for the 1st, 2nd, 4th, 8th... only.
static void yw_netLogIgnored(uint32_t msgID, const std::string &sender, const char *why)
{
    static uint32_t ignored = 0;
    ++ignored;
    if ( (ignored & (ignored - 1)) == 0 )
        log_netlog("Ignored message %u from %s: %s (%u ignored so far)\n",
                   msgID, sender.c_str(), why, ignored);
}

size_t yw_handleNormMsg(NC_STACK_ypaworld *yw, windp_recvMsg *msg, size_t remaining, std::string *err)
{
    size_t validatedSize = 0;
    const char *validationError = nullptr;
    if ( !yw_netValidateNormMsg(yw, msg ? msg->data : nullptr, remaining, &validatedSize, &validationError) )
    {
        log_netlog("Rejected malformed network message from %s: %s (remaining %zu)\n",
                   msg ? msg->senderName.c_str() : "<unknown>",
                   validationError ? validationError : "invalid data", remaining);
        return 0;
    }

    uamessage_base *bMsg = (uamessage_base *)msg->data;
    uint32_t msgID = bMsg->msgID;
    uint8_t owner = bMsg->owner;
    uint32_t tstamp = bMsg->tstamp;
    uint32_t msgcnt = bMsg->msgCnt;

    int tv481 = 0;

    if (owner > 0 && owner < 8)
    {
        UserData::TNetPlayerData &pl = yw->_GameShell->netPlayers[owner];
        pl.LastMessageTime = yw->_updateMessage.gTime;

        if ( msgID != UAMSG_VHCLENERGY && msgID != UAMSG_ENDPLASMA && msg->cast == 2 )
        {
            if ( tstamp >= pl.TimeStamp )
            {
                if ( tstamp - pl.TimeStamp > 6000 )
                    log_netlog(" Message %d from owner %d at %d sec is too fast...\n", msgID, owner, tstamp / 1000);

                pl.TimeStamp = tstamp;
                tv481 = 0;
            }
            else
            {
                tv481 = 1;
                log_netlog("Warning, Msg %d from owner %d is too old!\n", msgID, owner);
                log_netlog("         old: at %d sec  new: at %d sec\n", pl.TimeStamp, tstamp);
            }

            if ( msgcnt == pl.MessageCount )
            {
                pl.MessageCount++;
            }
            else
            {
                if ( msgcnt <= pl.MessageCount )
                {
                    log_netlog("HMM !!!  Late message received with count %d\n", msgcnt);
                    log_netlog("         from owner %d, id %d at time %d\n", owner, msgID, tstamp / 1000);
                }
                else
                {
                    log_netlog("PANIC!!! Msg lost! Last msg has count %d\n", pl.MessageCount - 1);
                    log_netlog("         Msg now (%d) has count %d\n", msgID, msgcnt);
                    log_netlog("         From Owner %d at time %d\n\n", owner, tstamp / 1000);
                }
                pl.MessageCount = msgcnt + 1;
            }
        }
    }
    else
    {
        if ( msgID != UAMSG_FRACTION && msgID != UAMSG_MESSAGE && msgID != UAMSG_WELCOME && msgID != UAMSG_READY && msgID != UAMSG_LOAD )
            log_netlog("Warning, no or false owner (%d) specified for msg %d\n", owner, msgID);
        tv481 = 0;
    }

    UserData::TNetPlayerLobbyData *plr = nullptr;

    for(UserData::TNetPlayerLobbyData &pl : yw->_GameShell->lobbyPlayers)
    {
        if (StriCmp(pl.Name, msg->senderName) == 0)
        {
            plr = &pl;
            break;
        }
    }

    // While an UPDATE requested from this sender is pending, its unit events
    // are ignored: the update replaces the tree they would apply to. The
    // sender's own traffic never ends the hold (World::NetUpdate::PeerGate).
    const uint32_t netNow = static_cast<uint32_t>(yw->_timeStamp);
    const bool updatePending = plr && plr->Update.HoldsEvents(netNow);

    // Lobby messages mean nothing once the level is loaded (the stations are
    // seated), and level messages cannot be applied without one: SECTORENERGY
    // on an empty sector grid throws, and a null _userRobo crashes at power
    // station cells. Either kind is consumed and logged, so the rest of the
    // packet still runs.
    const bool levelLoaded = yw_netLevelLoaded(yw);
    const NetMsgScope scope = NetMsgScopeOf(msgID);
    if ( scope == NetMsgScope::Lobby && levelLoaded )
    {
        yw_netLogIgnored(msgID, msg->senderName, "lobby message during the match");
        return validatedSize;
    }
    if ( scope == NetMsgScope::Level && !levelLoaded )
    {
        yw_netLogIgnored(msgID, msg->senderName, "no level is loaded");
        return validatedSize;
    }

    size_t szmsg = validatedSize;

    switch (msgID)
    {
    case UAMSG_LOAD:
    {
        szmsg = sizeof(uamessage_load);

        if (yw->_GameShell->netPlayers[owner].DestroyFlags)
            break;

        uamessage_load *ldMsg = (uamessage_load *)msg->data;
        yw->_GameShell->envAction.action = EnvAction::ACTION_NETPLAY;
        yw->_GameShell->envAction.params[0] = ldMsg->level;
        yw->_GameShell->envAction.params[1] = ldMsg->level;

        yw->_isNetGame = true;
        yw->_GameShell->yw_NetPrintStartInfo();
    }
    break;

    case UAMSG_NEWVHCL:
    {
        szmsg = sizeof(uamessage_newVhcl);
        uamessage_newVhcl *nvMsg = (uamessage_newVhcl *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        if ( updatePending )
            break;

        ypaworld_arg146 newVhcl;
        newVhcl.pos = nvMsg->pos;
        newVhcl.vehicle_id = nvMsg->type;

        NC_STACK_ypabact *bacto = yw->ypaworld_func146(&newVhcl);

        if ( !bacto )
            break;

        setState_msg sstate;
        sstate.newStatus = BACT_STATUS_CREATE;
        sstate.setFlags = 0;
        sstate.unsetFlags = 0;

        bacto->SetStateInternal(&sstate);
        bacto->_scale_time = bacto->GetCreationTime(0);

        NC_STACK_ypabact *host_node = yw->yw_getHostByOwner(nvMsg->owner);

        if ( !host_node )
        {
            log_netlog("\n+++ NV: Robo Owner %d not found (%ds)\n", nvMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        if ( nvMsg->kind == 0 )
        {
            yw->ypaworld_func134(bacto);
        }
        else if ( nvMsg->kind == 1 )
        {
            host_node->AddSubject(bacto);
        }
        else if ( nvMsg->kind == 2 )
        {
            NC_STACK_ypabact *lstobj = nullptr;

            for( NC_STACK_ypabact* &ob : host_node->_kidList )
            {
                if ( nvMsg->parent == ob->_gid )
                {
                    lstobj = ob;
                    break;
                }
            }

            if ( !lstobj )
            {
                log_netlog("NV: No master for created shadow object!\n");
                yw->ypaworld_func144(bacto);
                *err = msg->senderName;

                break;
            }

            lstobj->AddSubject(bacto);
        }

        bacto->_owner = nvMsg->owner;
        bacto->_gid = nvMsg->id;
        bacto->_commandID = nvMsg->commandID;
        bacto->_lastFrmStamp = yw->_timeStamp;
        bacto->_host_station = dynamic_cast<NC_STACK_yparobo *>(host_node);

        yw->HistoryAktCreate( bacto );
        netDebug_AddCreated(host_node->_owner, nvMsg->id);
        break;
    }
    break;

    case UAMSG_DESTROYVHCL:
    {
        szmsg = sizeof(uamessage_destroyVhcl);
        uamessage_destroyVhcl *dvMsg = (uamessage_destroyVhcl *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || updatePending )
            break;

        NC_STACK_ypabact *host_node = yw->yw_getHostByOwner(dvMsg->owner);

        if ( !host_node )
        {
            log_netlog("\n+++ DV:Havent found robo with owner %d (%ds)\n", dvMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        NC_STACK_ypabact *bctt = NetGetBactByID(host_node, dvMsg->id);

        if ( !bctt )
        {
            log_netlog("\n+++ DV: Havent found vehicle %d (%ds)\n", dvMsg->id, yw->_timeStamp / 1000);
            *err = msg->senderName;
            break;
        }

        if ( !(bctt->_status_flg & BACT_STFLAG_DEATH1) )
        {
            log_netlog("+++ DV: Release a non-logic-dead vehicle %d! (%ds)\n", dvMsg->id, yw->_timeStamp / 1000);
            *err = msg->senderName;
            break;
        }

        int vnumb = yw_netGetUnitsCount(host_node);

        while( !bctt->_kidList.empty() )
        {
            yw->ypaworld_func144(bctt->_kidList.front());
            log_netlog("+++ DV: Released vehicle with slave! (%ds)\n", yw->_timeStamp / 1000);
            *err = msg->senderName;
        }

        while(bctt->_missiles_list.begin() != bctt->_missiles_list.end())
        {
            NC_STACK_ypamissile * misl = bctt->_missiles_list.front();
            bctt->_missiles_list.pop_front(); //CHECKIT? why only first missile detach and others will be processed by NetReleaseMissiles

            misl->_parent = nullptr;

            yw->NetReleaseMissiles(bctt);

            log_netlog("+++ DV: Released vehicle with weapons! (%ds)\n", yw->_timeStamp / 1000);
            *err = msg->senderName;
        }

        yw->ypaworld_func144(bctt);

        netDebug_addDestroyed(host_node->_owner, dvMsg->id);

        if ( dvMsg->type != BACT_TYPES_MISSLE && yw_netGetUnitsCount(host_node) != (vnumb - 1) )
        {
            log_netlog("\n+++ DV: Vehiclecount changed more than 1! (%ds)\n", yw->_timeStamp / 1000);
            *err = msg->senderName;
            break;
        }
    }
    break;

    case UAMSG_NEWLEADER:
    {
        szmsg = sizeof(uamessage_newLeader);
        uamessage_newLeader *nlMsg = (uamessage_newLeader *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || updatePending )
            break;

        NC_STACK_ypabact *host_node = yw->yw_getHostByOwner(nlMsg->owner);

        if ( !host_node )
        {
            log_netlog("\n+++ NC:Havent found robo with owner %d (%ds)\n", nlMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        int unitscnt = yw_netGetUnitsCount(host_node);

        NC_STACK_ypabact *oldLeader = NetGetBactByID(host_node, nlMsg->id);

        if ( !oldLeader )
        {
            log_netlog("\n+++ NC: Havent found vehicle %d (%ds)\n", nlMsg->id, yw->_timeStamp / 1000);
            *err = msg->senderName;
            break;
        }

        if ( nlMsg->newLeader )
        {
            NC_STACK_ypabact *newLeader = NetGetBactByID(host_node, nlMsg->newLeader);

            if ( newLeader )
            {
                host_node->AddSubject(newLeader);

                while (!oldLeader->_kidList.empty())
                    newLeader->AddSubject( oldLeader->_kidList.front() );

                newLeader->AddSubject( oldLeader );
            }
        }

        if ( yw_netGetUnitsCount(host_node) != unitscnt )
        {
            log_netlog("\n+++ NC: Vehiclecount changed! (%ds)\n", yw->_timeStamp / 1000);
            *err = msg->senderName;
            break;
        }
    }
    break;

    case UAMSG_NEWWEAPON:
    {
        szmsg = sizeof(uamessage_newWeapon);
        uamessage_newWeapon *nwMsg = (uamessage_newWeapon *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || updatePending )
            break;

        NC_STACK_ypabact *host_node = yw->yw_getHostByOwner(nwMsg->owner);

        if ( !host_node )
        {
            log_netlog("\n+++ NW: Havent found robo with owner %d (%ds)\n", nwMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        ypaworld_arg146 newWpn;
        newWpn.pos = nwMsg->pos;
        newWpn.vehicle_id = nwMsg->type;
        newWpn.weapon_sound_events_enabled =
            (nwMsg->flags & UAMSG_NEWWEAPON_FLAG_SILENT_SOUND_EVENTS) == 0;

        NC_STACK_ypamissile *weapo = yw->ypaworld_func147(&newWpn);

        if ( !weapo )
        {
            log_netlog("\n+++ NW: Was not able to create weapon %d for owner %d\n", nwMsg->type, nwMsg->owner);
            break;
        }

        NC_STACK_ypabact *weapLauncher = NetGetBactByID(host_node, nwMsg->launcher);
        if ( !weapLauncher )
        {
            log_netlog("\n+++ NW: Havent found vehicle %d (%ds)\n", nwMsg->id, yw->_timeStamp / 1000);
            yw->ypaworld_func144(weapo);
            *err = msg->senderName;
            break;
        }

        weapo->_kidRef.Detach();
        weapo->_parent = nullptr;

        weapLauncher->_missiles_list.push_back(weapo);

        weapo->SetLauncherBact(weapLauncher);

        weapo->_owner = nwMsg->owner;
        weapo->_gid = nwMsg->id;
        weapo->_lastFrmStamp = yw->_timeStamp;

        netDebug_AddCreated(host_node->_owner, nwMsg->id);

        weapo->_fly_dir_length = nwMsg->dir.length();
        weapo->_fly_dir = nwMsg->dir;

        if ( weapo->_fly_dir_length > 0.001 )
        {
            weapo->_fly_dir /= weapo->_fly_dir_length;
        }

        weapo->AlignMissile();

        int wpnType = weapo->GetMissileType();

        World::TWeapProto &netWproto = yw->GetWeaponsProtos().at(nwMsg->type);
        if ( netWproto.IsArcGrenade() )
            weapo->SetupArcGrenadeVelocity(nwMsg->dir, netWproto.grenade_arc_gravity);
        bool guidedBomb = netWproto.IsGuidedBomb();

        if ( wpnType == NC_STACK_ypamissile::MISL_TARGETED || guidedBomb )
        {
            setTarget_msg stargt;
            stargt.tgt_pos = nwMsg->targetPos;
            stargt.priority = 0;
            stargt.tgt_type = nwMsg->targetType;

            if ( stargt.tgt_type == BACT_TGT_TYPE_UNIT )
            {
                NC_STACK_ypabact *ownerhost = yw->yw_getHostByOwner(nwMsg->targetOwner);

                if ( !ownerhost )
                {
                    log_netlog("\n+++ NW: false targetowner %d for weapon\n", nwMsg->targetOwner);
                    *err = msg->senderName;
                    break;
                }

                stargt.tgt.pbact = NetGetBactByID(ownerhost, nwMsg->target);

                if ( !stargt.tgt.pbact )
                    stargt.tgt_type = BACT_TGT_TYPE_NONE;
            }

            weapo->SetTarget(&stargt);

            if ( nwMsg->targetType == BACT_TGT_TYPE_CELL )
                weapo->_primTpos.y = nwMsg->targetPos.y;
        }

        if ( wpnType == 2 )
        {
            weapo->_primTtype = BACT_TGT_TYPE_DRCT;
            weapo->_target_dir = weapo->_fly_dir;
        }

        weapo->_host_station = dynamic_cast<NC_STACK_yparobo*>(host_node);

        if ( nwMsg->targetType == BACT_TGT_TYPE_UNIT )
            break;

        int weapLifeTime = yw->GetWeaponsProtos().at(nwMsg->type).RollLifeTimeNt();

        if ( weapLifeTime )
            weapo->SetLifeTime(weapLifeTime);

    }
    break;

    case UAMSG_SETSTATE:
    {
        szmsg = sizeof(uamessage_setState);
        uamessage_setState *ssMsg = (uamessage_setState *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || updatePending )
            break;

        NC_STACK_ypabact *host_node = yw->yw_getHostByOwner(ssMsg->owner);
        if ( !host_node )
        {
            log_netlog("\n+++ SS: Havent found robo with owner %d (%ds)\n", ssMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        NC_STACK_ypabact *bct = NetGetBactByID(host_node, ssMsg->id);
        if ( !bct )
        {
            log_netlog("\n+++ SS: Havent found vehicle %d (%ds)\n", ssMsg->id, yw->_timeStamp / 1000);
            *err = msg->senderName;
            break;
        }

        setState_msg ststate;
        ststate.newStatus = ssMsg->newStatus;
        ststate.setFlags = ssMsg->setFlags;
        ststate.unsetFlags = ssMsg->unsetFlags;
        bct->SetStateInternal(&ststate);
    }
    break;

    case UAMSG_VHCLDATA_I:
    {
        uamessage_vhclData *vdMsg = (uamessage_vhclData *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || updatePending || tv481 )
            break;

        if ( yw->_netInterpolate )
        {
            NC_STACK_ypabact *host_node = yw->yw_getHostByOwner(vdMsg->owner);

            if ( host_node )
                yw->yw_processVhclDataMsgs(vdMsg, host_node);
            else
                log_netlog("\n+++ VD: Havent found robo with owner %d (%ds)\n", vdMsg->owner, yw->_timeStamp / 1000);
        }
        else
        {
            log_netlog("\n+++ VD: An extrapolate-Program gets interpolate data!!!\n");
        }
    }
    break;

    case UAMSG_VHCLDATA_E:
    {
        uamessage_vhclData *vdMsg = (uamessage_vhclData *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || updatePending || tv481 )
            break;

        if ( yw->_netInterpolate )
        {
            log_netlog("\n+++ VD: An interpolate-Program gets extrapolate data!!!\n");
        }
        else
        {
            NC_STACK_ypabact *host_node = yw->yw_getHostByOwner(vdMsg->owner);

            if ( host_node )
                yw->yw_processVhclDataMsgs(vdMsg, host_node);
            else
                log_netlog("\n+++ VD: Havent found robo with owner %d (%ds)\n", vdMsg->owner, yw->_timeStamp / 1000);
        }
    }
    break;

    case UAMSG_DEAD:
    {
        szmsg = sizeof(uamessage_dead);
        uamessage_dead *ddMsg = (uamessage_dead *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || updatePending )
            break;

        NC_STACK_ypabact *host_node = yw->yw_getHostByOwner(ddMsg->owner);

        if ( !host_node )
        {
            log_netlog("\n+++ D: Havent found robo with owner %d (%ds)\n", ddMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        NC_STACK_ypabact *fndBact = nullptr;

        if ( ddMsg->classID == BACT_TYPES_MISSLE )
        {
            fndBact = yw_netGetMissileByID(host_node, ddMsg->id);

            if ( !fndBact )
            {
                log_netlog("\n+++ D: Havent found weapon %d (%ds)\n", ddMsg->id, yw->_timeStamp / 1000);
                *err = msg->senderName;
                break;
            }

        }
        else
        {
            fndBact = NetGetBactByID(host_node, ddMsg->id);

            if ( !fndBact )
            {
                log_netlog("\n+++ D: Havent found vehicle %d (%ds)\n", ddMsg->id, yw->_timeStamp / 1000);
                *err = msg->senderName;
                break;
            }
        }

        for ( World::RefBactList::iterator it = fndBact->_kidList.begin(); it != fndBact->_kidList.end(); )
        {
            NC_STACK_ypabact *nd = *it;
            it++;

            if ( nd->_status == BACT_STATUS_DEAD )
            {
                if ( fndBact->_parent )
                    fndBact->_parent->AddSubject(nd);
                else
                    yw->ypaworld_func134(nd);

                nd->_status_flg |= BACT_STFLAG_NOMSG;
            }
        }

        if ( ddMsg->newParent == 0 && fndBact->_kidList.empty() )
        {
            NC_STACK_ypabact *hst = yw->getYW_userHostStation();

            int sft = 0;
            if ( fndBact->_bact_type == BACT_TYPES_GUN )
                sft = fndBact->_host_station->getROBO_epSafety();

            if ( hst->_owner == ddMsg->killerOwner && fndBact->IsParentMyRobo() && !sft && !(fndBact->_status_flg & BACT_STFLAG_NOMSG) )
            {
                robo_arg134 rarg134;
                rarg134.unit = fndBact->_killer;
                rarg134.field_4 = 5;
                rarg134.field_8 = sft;
                rarg134.field_C = sft;
                rarg134.field_10 = sft;
                rarg134.field_14 = 36;

                NC_STACK_yparobo *hstt = dynamic_cast<NC_STACK_yparobo *>(host_node);
                if (hstt)
                    hstt->placeMessage(&rarg134);
            }
        }
        else
        {
            NC_STACK_ypabact *np = nullptr;

            if ( ddMsg->newParent )
                np = NetGetBactByID(host_node, ddMsg->newParent);

            if ( np != nullptr )
            {
                host_node->AddSubject(np);

                while (!fndBact->_kidList.empty())
                {
                    np->AddSubject(fndBact->_kidList.front());
                }
            }
            else
            {
                if ( ddMsg->newParent )
                    log_netlog("\n+++ D: No master (%d) found for my slaves (%ds)\n", ddMsg->newParent, yw->_timeStamp / 1000);
                else
                    log_netlog("\n+++ D: No master given for my slaves (%ds)\n", yw->_timeStamp / 1000);

                *err = msg->senderName;
            }
        }

        if ( fndBact->_parent )
        {
            while ( !fndBact->_missiles_list.empty() )
            {
                NC_STACK_ypamissile* miss = fndBact->_missiles_list.front();
                fndBact->_missiles_list.pop_front();

                fndBact->_parent->_missiles_list.push_back(miss);
                miss->SetLauncherBact(fndBact->_parent);
            }
        }
        else
        {
            yw->NetReleaseMissiles(fndBact);
        }

        fndBact->_status = BACT_STATUS_DEAD;

        if ( ddMsg->landed )
        {
            setState_msg sst;
            sst.unsetFlags = 0;
            sst.newStatus = BACT_STATUS_NOPE;
            sst.setFlags = BACT_STFLAG_DEATH2;
            fndBact->SetStateInternal(&sst);
        }

        fndBact->CleanAttackersTarget();

        for ( NC_STACK_ypabact* &k : fndBact->_kidList )
            log_netlog("+++ D: I am dead, but I have slave ident %d class %d with state %d (%ds)\n", k->_gid, k->_bact_type, k->_status, yw->_timeStamp / 1000);

        fndBact->_status_flg |= BACT_STFLAG_DEATH1;

        if ( ddMsg->killerOwner )
        {
            NC_STACK_ypabact *v134 = yw->yw_getHostByOwner(ddMsg->killerOwner);

            if ( v134 )
                fndBact->_killer = NetGetBactByID(v134, ddMsg->killer);
            else
                fndBact->_killer = nullptr;
        }

        yw->HistoryAktKill(fndBact);

        fndBact->_status_flg |= BACT_STFLAG_DEATH1;
    }
    break;

    case UAMSG_VHCLENERGY:
    {
        szmsg = sizeof(uamessage_vhclEnergy);
        uamessage_vhclEnergy *veMsg = (uamessage_vhclEnergy *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        NC_STACK_ypabact *host_node = yw->yw_getHostByOwner(veMsg->owner);
        if ( !host_node )
        {
            log_netlog("\n+++ VE: Havent found robo with owner %d (%ds)\n", veMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        if ( host_node != yw->_userRobo )
            break;

        NC_STACK_ypabact *fbact = NetGetBactByID(host_node, veMsg->id);

        if ( !fbact )
            break;

        fbact->_energy += veMsg->energy;
        fbact->_killer_owner = veMsg->killerOwner;

        if ( fbact->_energy >= 0 )
            break;

        if ( veMsg->killer )
        {
            NC_STACK_ypabact *khost = yw->yw_getHostByOwner(veMsg->killerOwner);

            if ( !khost )
            {
                log_netlog("\n+++ VE: No robo with owner %d found\n", veMsg->killerOwner);
                break;
            }

            NC_STACK_ypabact *kbact = NetGetBactByID(khost, veMsg->killer);

            fbact->_killer = kbact;

            if ( !kbact )
                log_netlog("\n+++ VE: False killer %d (owner %d) given\n", veMsg->killer, veMsg->killerOwner);
        }
        else
        {
            fbact->_killer = nullptr;
        }

        setState_msg v410;
        v410.newStatus = BACT_STATUS_DEAD;
        v410.setFlags = 0;
        v410.unsetFlags = 0;

        fbact->SetState(&v410);
    }
    break;

    case UAMSG_SECTORENERGY:
    {
        szmsg = sizeof(uamessage_sectorEnergy);
        uamessage_sectorEnergy *seMsg = (uamessage_sectorEnergy *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        // ypaworld_func129 indexes the sector grid with this position, and a
        // position off the map throws in PlaneVector::At or wraps into
        // another row. Such a message is skipped alone: it is well framed, so
        // the rest of its packet still runs.
        const Common::Point mapSize = yw->GetMapSize();
        if ( !NetPositionOnMap(seMsg->pos.x, seMsg->pos.y, seMsg->pos.z, mapSize.x, mapSize.y) )
        {
            yw_netLogIgnored(msgID, msg->senderName, "sector energy position off the map");
            break;
        }

        NC_STACK_ypabact *host_node = yw->yw_getHostByOwner(seMsg->owner);

        yw_arg129 arg129;
        if ( host_node )
        {
            arg129.unit = NetGetBactByID(host_node, seMsg->whoHit);
        }
        else
        {
            log_netlog("\n+++ VE: Havent found robo with owner %d (%ds)\n", seMsg->owner, yw->_timeStamp / 1000);
            arg129.unit = 0;
        }

        arg129.pos = seMsg->pos;
        arg129.field_10 = seMsg->energy;
        arg129.OwnerID = seMsg->sectOwner;

        yw->ypaworld_func129(&arg129);
    }
    break;

    case UAMSG_STARTBUILD:
    {
        szmsg = sizeof(uamessage_startBuild);
        uamessage_startBuild *sbMsg = (uamessage_startBuild *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        if ( yw->yw_getHostByOwner(sbMsg->owner) )
        {
            ypaworld_arg148 arg148;
            arg148.owner = sbMsg->owner;
            arg148.blg_ID = sbMsg->bproto;
            arg148.field_C = 0;
            arg148.CellId = {sbMsg->sec_x, sbMsg->sec_y};
            arg148.field_18 = 0;

            yw->ypaworld_func148(&arg148);
        }
        else
        {
            log_netlog("\n+++ SB: Havent found robo with owner %d (%ds)\n", sbMsg->owner, yw->_timeStamp / 1000);
        }
    }
    break;

    case UAMSG_BUILDINGVHCL:
    {
        uamessage_bldVhcl *bvMsg = (uamessage_bldVhcl *)msg->data;
        szmsg = sizeof(uamessage_bldVhcl);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || updatePending || !bvMsg->vhcl[0].protoID )
            break;

        NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(bvMsg->owner);

        if ( bhost )
        {
            // The first record is the leader of the others. A zero ends the list,
            // unless all eight places are taken.
            NC_STACK_ypabact *kmnd = nullptr;

            for (const uamessage_bldVhcl::bldVhcl &record : bvMsg->vhcl)
            {
                if ( !record.protoID )
                    break;

                ypaworld_arg146 newVhcl;
                newVhcl.vehicle_id = record.protoID;
                newVhcl.pos = record.pos;

                NC_STACK_ypabact *unit = yw->ypaworld_func146(&newVhcl);

                if ( !unit )
                {
                    if ( !kmnd )
                        break;
                    continue;
                }

                NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>(unit);

                if ( gun )
                    gun->ypagun_func128(record.base, false);

                setState_msg ssms;
                ssms.newStatus = BACT_STATUS_CREATE;
                ssms.setFlags = 0;
                ssms.unsetFlags = 0;
                unit->SetStateInternal(&ssms);
                unit->_scale_time = unit->GetCreationTime(0);

                unit->_gid = record.id;
                unit->_owner = bvMsg->owner;
                unit->_host_station = dynamic_cast<NC_STACK_yparobo *>(bhost);

                if ( kmnd )
                    kmnd->AddSubject(unit);
                else
                {
                    kmnd = unit;
                    bhost->AddSubject(unit);
                }

                netDebug_AddCreated(bhost->_owner, unit->_gid);
            }
        }
        else
            log_netlog("\n+++ BV: Havent found robo with owner %d (%ds)\n", bvMsg->owner, yw->_timeStamp / 1000);
    }
    break;

    case UAMSG_VIEWER:
    {
        szmsg = sizeof(uamessage_viewer);
        uamessage_viewer *vwMsg = (uamessage_viewer *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || updatePending )
            break;

        NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(vwMsg->owner);
        if ( !bhost )
        {
            log_netlog("\n+++ V: Havent found robo with owner %d (%ds)\n", vwMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        NC_STACK_ypabact *fndbct = nullptr;

        if ( vwMsg->classID == BACT_TYPES_MISSLE )
        {
            fndbct = yw_netGetMissileOfBact(bhost, vwMsg->id, vwMsg->launcher);
            if ( !fndbct )
            {
                log_netlog("\n+++ V: Havent found weapon %d of rifleman %d (%ds)\n", vwMsg->id, vwMsg->launcher, yw->_timeStamp / 1000);
                *err = msg->senderName;
                break;
            }
        }
        else
        {
            fndbct = NetGetBactByID(bhost, vwMsg->id);
            if ( !fndbct )
            {
                log_netlog("\n+++ V: Havent found vehicle %d (%ds)\n", vwMsg->id, yw->_timeStamp / 1000);
                *err = msg->senderName;
                break;
            }
        }

        if ( vwMsg->view )
            fndbct->_status_flg |= BACT_STFLAG_ISVIEW;
        else
            fndbct->_status_flg &= ~BACT_STFLAG_ISVIEW;
    }
    break;

    case UAMSG_SYNCGM:
    {
        szmsg = sizeof(uamessage_syncgame);
        uamessage_syncgame *sgMsg = (uamessage_syncgame *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
        {
            log_netlog("\n+++SG: received sync of a dead player %s\n", msg->senderName.c_str());
            break;
        }

        NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(sgMsg->owner);
        if ( !bhost )
        {
            log_netlog("\n+++ SG: Havent found robo with owner %d (%ds)\n", sgMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        bhost->_gid = sgMsg->hostID;
        int nmb = 0;

        for(NC_STACK_ypabact* &comm : bhost->_kidList)
        {
            bool rbgun = false;
            if ( comm->_bact_type == BACT_TYPES_GUN )
            {
                NC_STACK_ypagun *gno = dynamic_cast<NC_STACK_ypagun *>(comm);
                if (gno)
                    rbgun = gno->IsRoboGun();
            }

            if ( rbgun )
            {
                comm->_gid = sgMsg->gun[nmb];;
                nmb++;
            }
        }

        yw->_GameShell->netPlayers[sgMsg->owner].Ready = true;

        log_netlog("received READY TO PLAY from owner %d\n", sgMsg->owner);
    }
    break;

    case UAMSG_HOSTDIE:
    {
        uamessage_hostDie *hdMsg = (uamessage_hostDie *)msg->data;
        szmsg = sizeof(uamessage_hostDie);

        // Not held while an update is pending: the sector hand-over to the
        // killer is not part of any UPDATE, and a dead station sends none.
        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(hdMsg->owner);

        if ( !bhost )
        {
            log_netlog("\n+++ RD: Havent found robo with owner %d (%ds)\n", hdMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        int last = bhost->getBACT_yourLastSeconds();
        setState_msg stm;

        for ( NC_STACK_ypabact* &cm : bhost->_kidList )
        {
            for ( NC_STACK_ypabact* &un : cm->_kidList )
            {
                un->CleanAttackersTarget();
                yw->NetReleaseMissiles(un);

                stm.newStatus = BACT_STATUS_CREATE;
                stm.unsetFlags = 0;
                stm.setFlags = 0;

                un->SetStateInternal(&stm);
                un->_status = BACT_STATUS_DEAD;

                SFXEngine::SFXe.sub_424000(&un->_soundcarrier, 3);
                SFXEngine::SFXe.startSound(&un->_soundcarrier, 7);

                un->_soundFlags &= 0xFFFFFFF7;
                un->_soundFlags |= 0x80;

                un->setBACT_yourLastSeconds(last);
                un->_status_flg |= BACT_STFLAG_DEATH1;
            }

            cm->CleanAttackersTarget();
            yw->NetReleaseMissiles(cm);

            stm.newStatus = BACT_STATUS_CREATE;
            stm.unsetFlags = 0;
            stm.setFlags = 0;

            cm->SetStateInternal(&stm);
            cm->_status = BACT_STATUS_DEAD;

            SFXEngine::SFXe.sub_424000(&cm->_soundcarrier, 3);
            SFXEngine::SFXe.startSound(&cm->_soundcarrier, 7);

            cm->_soundFlags &= 0xFFFFFFF7;
            cm->_soundFlags |= 0x80;

            cm->setBACT_yourLastSeconds(last);
            cm->_status_flg |= BACT_STFLAG_DEATH1;
        }

        bhost->CleanAttackersTarget();
        yw->NetReleaseMissiles(bhost);

        bhost->_status_flg |= BACT_STFLAG_DEATH1;

        if ( yw->_GameShell->netPlayerOwner != bhost->_owner )
        {
            int nwee = 0;
            int wee = 0;
            for ( NC_STACK_ypabact* &bnd : yw->_unitsList )
            {
                if ( bnd->_bact_type == BACT_TYPES_ROBO &&
                        yw->_GameShell->netPlayerOwner == bnd->_owner &&
                        bnd->_status != BACT_STATUS_DEAD )
                    wee = 1;

                if ( bnd->_bact_type == BACT_TYPES_ROBO &&
                        yw->_GameShell->netPlayerOwner != bnd->_owner &&
                        bnd->_status != BACT_STATUS_DEAD )
                    nwee = 1;
            }

            if ( wee == 1 && nwee == 0 )
            {
                yw_arg159 arg159;
                arg159.Priority = 10;
                arg159.MsgID = 91;
                arg159.unit = 0;
                yw->ypaworld_func159(&arg159);

                yw->_netEvent.EventType = 1;
                yw->_netEvent.TimeStamp = yw->_timeStamp;
            }
            else
            {
                if ( !hdMsg->killerOwner )
                {
                    yw->_netEvent.EventType = 4;
                    yw->_netEvent.TimeStamp = yw->_timeStamp;

                    yw->_netEvent.PlayerName = msg->senderName;
                }
                else if ( hdMsg->killerOwner == yw->_GameShell->netPlayerOwner )
                {
                    yw->_netEvent.EventType = 2;
                    yw->_netEvent.TimeStamp = yw->_timeStamp;
                    yw->_netEvent.PlayerName = msg->senderName;
                }
                else
                {
                    yw->_netEvent.EventType = 3;
                    yw->_netEvent.TimeStamp = yw->_timeStamp;
                    yw->_netEvent.PlayerName = msg->senderName;

                    yw->_netEvent.Player2Name = yw->_GameShell->netPlayers[hdMsg->killerOwner].Name;
                }

                yw_arg159 arg159;
                arg159.unit = 0;
                arg159.Priority = 50;
                switch ( hdMsg->owner)
                {
                case 3:
                    arg159.MsgID = 90;
                    break;
                case 4:
                    arg159.MsgID = 89;
                    break;
                case 6:
                    arg159.MsgID = 88;
                    break;
                case 1:
                    arg159.MsgID = 87;
                    break;
                case 2:
                case 5:
                    break;
                }
                yw->ypaworld_func159(&arg159);
            }
        }

        if ( hdMsg->killerOwner )
        {
            NC_STACK_ypabact *tmp = yw->yw_getHostByOwner(hdMsg->killerOwner);
            if ( tmp )
                bhost->_killer = NetGetBactByID(tmp, hdMsg->killer);
            else
                bhost->_killer = nullptr;
        }

        yw->HistoryAktKill(bhost);

        if ( hdMsg->killer && hdMsg->killerOwner == yw->_userRobo->_owner )
        {
            NC_STACK_ypabact *nde = yw->yw_getHostByOwner(hdMsg->killerOwner);

            if ( nde )
            {
                if ( !NetGetBactByID(nde, hdMsg->killer) )
                    log_netlog("\n+++ RD: unknown ID %d for owner %d\n", hdMsg->killer, hdMsg->killerOwner);
            }
            else
            {
                log_netlog("\n+++ RD: false owner %d for killer %d\n", hdMsg->killerOwner, hdMsg->killer);
            }
        }
        else
        {
        }

        yw_arg177 arg177;
        arg177.field_4 = hdMsg->killerOwner;
        arg177.bact = bhost;
        yw->ypaworld_func177(&arg177);
    }
    break;

    case UAMSG_MESSAGE:
    {
        uamessage_message *msgMsg = (uamessage_message *)msg->data;
        szmsg = sizeof(uamessage_message);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        if ( yw->_netDriver->IsPlayer( msg->senderName ) )
        {
            int nmb = strtol(msgMsg->message, 0, 0);

            if (nmb > 0)
            {
                sub_4D9550(yw, nmb);
            }
            else
            {
                if ( yw->_isNetGameStarted )
                {
                    std::string bff = fmt::sprintf("%s: %s", msg->senderName, msgMsg->message);

                    yw_arg159 arg159;
                    arg159.txt = bff;
                    arg159.MsgID = 93;
                    arg159.Priority = 10;
                    arg159.unit = nullptr;

                    yw->ypaworld_func159(&arg159);
                }
                else
                {
                    sub_4D0C24(yw, msg->senderName, msgMsg->message);
                }
            }

            break;
        }
    }
    break;

    case UAMSG_KICK:
    {
        uamessage_kick *kcMsg = (uamessage_kick *)msg->data;
        szmsg = sizeof(uamessage_kick);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        yw->_GameShell->netProblemOwner = kcMsg->owner;

        yw->_GameShell->netProblemName = kcMsg->text;

        if ( !StriCmp(kcMsg->text, yw->_GameShell->netPlayerName) )
        {
            yw->_GameShell->netPlayers[owner].DestroyFlags = 1;
            yw->_GameShell->noSent = true;
            yw->_GameShell->netProblem = 3;
            yw->_GameShell->netProblemCountDown = 10000;
        }
        else
        {
            yw_cleanPlayer(yw, "", kcMsg->owner, 1);
            yw_DestroyPlayer(yw, kcMsg->text);

            if ( yw->_GameShell->netProblem != 3 )
            {
                yw->_GameShell->netProblem = 4;
                yw->_GameShell->netProblemCountDown = 15000;
            }
        }

        if ( !StriCmp(kcMsg->text, yw->_GameShell->netPlayerName) )
        {
            log_netlog(">>> I was kicked off by the host! (time %d)\n", yw->_timeStamp / 1000);
        }
        else
        {
            log_netlog(">>> Host told me he has kicked off %s (time %d)\n", kcMsg->text, yw->_timeStamp / 1000);
        }
    }
    break;

    case UAMSG_UPGRADE:
    {
        uamessage_upgrade *upMsg = (uamessage_upgrade *)msg->data;
        szmsg = sizeof(uamessage_upgrade);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        TMapGem &gemProt = yw->_techUpgrades[upMsg->upgradeID];
        cellArea &cl = yw->SectorAt(gemProt.CellId);

        int vhcl, bld;
        sub_47C1EC(yw, &gemProt, &vhcl, &bld);

        if ( vhcl )
            yw->_vhclProtos[vhcl].disable_enable_bitmask = 0;

        if ( bld )
            yw->_buildProtos[bld].EnableMask = 0;

        uint16_t lastVhcl = 0;
        uint16_t lastBuild = 0;

        switch ( yw->_GameShell->netPlayerOwner )
        {
        case 1:
            lastVhcl = gemProt.NwVprotoNum1;
            lastBuild = gemProt.NwBprotoNum1;
            break;
        case 6:
            lastVhcl = gemProt.NwVprotoNum2;
            lastBuild = gemProt.NwBprotoNum2;
            break;
        case 3:
            lastVhcl = gemProt.NwVprotoNum3;
            lastBuild = gemProt.NwBprotoNum3;
            break;
        case 4:
            lastVhcl = gemProt.NwVprotoNum4;
            lastBuild = gemProt.NwBprotoNum4;
            break;
        case 2:
        case 5:
            lastBuild = 0;
            lastVhcl = 0;
            break;
        }

        yw->HistoryEventAdd( World::History::Upgrade(gemProt.CellId.x, gemProt.CellId.y, owner, gemProt.Type, lastVhcl, 0, lastBuild) );

        if ( cl.PurposeType != cellArea::PT_TECHUPGRADE )
        {
            std::string bff = Locale::Text::Feedback(Locale::FEEDBACK_TECHDOWN);
            bff += gemProt.MsgDefault;

            yw_arg159 arg159;
            arg159.Priority = 80;
            arg159.txt = bff;
            arg159.MsgID = 29;
            arg159.unit = nullptr;

            yw->ypaworld_func159(&arg159);

        }

        if ( upMsg->enable )
        {
            cl.PurposeType = cellArea::PT_TECHUPGRADE;
            cl.PurposeIndex = upMsg->upgradeID;
        }
        else
        {
            cl.PurposeIndex = 0;
            cl.PurposeType = cellArea::PT_NONE;
        }
    }
    break;

    case UAMSG_FRACTION:
    {
        szmsg = sizeof(uamessage_fraction);
        uamessage_fraction *frMsg = (uamessage_fraction *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        yw->_GameShell->FreeFraction &= ~frMsg->newfrac;
        yw->_GameShell->FreeFraction |= frMsg->freefrac;

        int32_t indx = yw->_netDriver->GetPlayerIndex( msg->senderName );
        if ( indx != -1 )
        {
            yw->_GameShell->lobbyPlayers[indx].NetFraction = frMsg->newfrac;
            break;
        }
    }
    break;

    case UAMSG_WELCOME:
    {
        szmsg = sizeof(uamessage_welcome);
        uamessage_welcome *wmMsg = (uamessage_welcome *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        int32_t indx = yw->_netDriver->GetPlayerIndex( msg->senderName );
        if ( indx != -1 )
        {
            if ( yw->_GameShell->remoteMode )
                yw->_GameShell->FreeFraction |= yw->_GameShell->lobbyPlayers[indx].NetFraction;

            yw->_GameShell->lobbyPlayers[indx].NetFraction = wmMsg->fraction;
            yw->_GameShell->lobbyPlayers[indx].Ready = wmMsg->rdy;
            yw->_GameShell->lobbyPlayers[indx].Welcomed = true;
        }

        yw->_GameShell->FreeFraction &= ~wmMsg->fraction;

        if ( yw->_GameShell->SelectedFraction == wmMsg->fraction )
        {
            if ( yw->_GameShell->FreeFraction & World::OWNER_RESIST_BIT )
            {
                yw->_GameShell->SelectedFraction = World::OWNER_RESIST_BIT;
            }
            else if ( yw->_GameShell->FreeFraction & World::OWNER_GHOR_BIT )
            {
                yw->_GameShell->SelectedFraction = World::OWNER_GHOR_BIT;
            }
            else if ( yw->_GameShell->FreeFraction & World::OWNER_MYKO_BIT )
            {
                yw->_GameShell->SelectedFraction = World::OWNER_MYKO_BIT;
            }
            else if ( yw->_GameShell->FreeFraction & World::OWNER_TAER_BIT )
            {
                yw->_GameShell->SelectedFraction = World::OWNER_TAER_BIT;
            }
        }

        yw->_GameShell->FreeFraction &= ~yw->_GameShell->SelectedFraction;

        uamessage_fraction frMsg;
        frMsg.msgID = UAMSG_FRACTION;
        frMsg.freefrac = 0;
        frMsg.newfrac = yw->_GameShell->SelectedFraction;
        frMsg.owner = yw->_GameShell->netPlayerOwner;

        yw->NetBroadcastMessage(&frMsg, sizeof(frMsg), true);
    }
    break;

    case UAMSG_READY:
    {
        uamessage_ready *rdMsg = (uamessage_ready *)msg->data;
        szmsg = sizeof(uamessage_ready);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        int32_t index = yw->_netDriver->GetPlayerIndex( msg->senderName );
        if ( index != -1 )
        {
            yw->_GameShell->lobbyPlayers[index].Ready = rdMsg->rdy;
            break;
        }
    }
    break;

    case UAMSG_REQUPDATE:
    {
        szmsg = sizeof(uamessage_requpdate);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        // An UPDATE is up to 49 176 bytes: answer each peer at most once per
        // World::NetUpdate::AnswerIntervalMs, however often it asks.
        if ( plr && !plr->Update.MayAnswer(netNow) )
        {
            log_netlog("\n+++ UPD: REQUPDATE from %s within %u ms of the last answer: ignored\n",
                       msg->senderName.c_str(), World::NetUpdate::AnswerIntervalMs);
            break;
        }
        if ( plr )
            plr->Update.Answered(netNow);

        yw_netSendUpdate(yw, yw->_GameShell->netPlayerOwner, msg->senderName.c_str());
    }
    break;

    case UAMSG_UPDATE:
    {
        uamessage_update *updMsg = (uamessage_update *)msg->data;
        szmsg = updMsg->sz;

        // Whatever it holds, the update ends the hold on this sender's events.
        if ( plr )
            plr->Update.UpdateArrived();

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
        {
            log_netlog("\n+++UPD: got update from DEAD %s (%d)", msg->senderName.c_str(), yw->_timeStamp / 1000);
        }
        else
        {
            if ( yw_netRecvUpdate(yw, updMsg, updMsg->owner) )
            {
                log_netlog("Received Update, tried successfully to restore vehicle structure\n");
            }
            else
            {
                log_netlog("DRAMATIC RESTORE ERROR. Couldn't restore data from owner %d\n", updMsg->owner);
            }
        }
    }
    break;

    case UAMSG_IMPULSE:
    {
        szmsg = sizeof(uamessage_impulse);
        uamessage_impulse *impMsg = (uamessage_impulse *)msg->data;

        // Not held while an update is pending: the impulse pushes this
        // process's own units, which the sender's UPDATE does not carry.
        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        yw_130arg secInfo;
        secInfo.pos_x = impMsg->pos.x;
        secInfo.pos_z = impMsg->pos.z;

        if ( !yw->GetSectorInfo(&secInfo) )
            break;

        bact_arg83 impls;
        impls.pos = impMsg->pos;
        impls.energ = impMsg->impulse;
        impls.pos2 = impMsg->dir;
        impls.force = impMsg->dir_len;
        impls.mass = impMsg->mass;

        for( NC_STACK_ypabact* &curUnit : secInfo.pcell->unitsList )
        {
            if (curUnit->_bact_type != BACT_TYPES_MISSLE &&
                    curUnit->_bact_type != BACT_TYPES_ROBO &&
                    curUnit->_bact_type != BACT_TYPES_TANK &&
                    curUnit->_bact_type != BACT_TYPES_CAR &&
                    curUnit->_bact_type != BACT_TYPES_GUN &&
                    !(curUnit->_status_flg & BACT_STFLAG_DEATH2) &&
                    curUnit->_owner == yw->_userRobo->_owner &&
                    !(impMsg->p[0] && curUnit->CanReceiveConfiguredPush()))
                curUnit->ApplyImpulse(&impls);
        }
    }
    break;

    case UAMSG_LOGMSG:
    {
        szmsg = sizeof(uamessage_logmsg);
        uamessage_logmsg *lgMsg = (uamessage_logmsg *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(lgMsg->senderOwner);
        if ( !bhost )
        {
            log_netlog("\n+++ RD: Havent found robo with owner %d (%ds)\n", lgMsg->senderOwner, yw->_timeStamp / 1000);
            break;
        }

        if ( bhost != yw->_userRobo )
            break;

        robo_arg134 rarg134;
        if ( lgMsg->sender )
        {
            rarg134.unit = NetGetBactByID(bhost, lgMsg->sender);

            if ( !rarg134.unit )
                log_netlog("\n+++ LM: sender %d of owner %d not found (message %d)\n", lgMsg->sender, lgMsg->senderOwner, lgMsg->id);
        }
        else
        {
            rarg134.unit = nullptr;
        }

        rarg134.field_14 = lgMsg->pri;
        rarg134.field_4 = lgMsg->id;
        rarg134.field_8 = lgMsg->pr1;
        rarg134.field_C = lgMsg->pr2;
        rarg134.field_10 = lgMsg->pr3;

        NC_STACK_yparobo *rbo = dynamic_cast<NC_STACK_yparobo *>(bhost);
        if (rbo)
            rbo->placeMessage(&rarg134);
    }
    break;

    case UAMSG_REORDER:
    {
        uamessage_reorder *ordMsg = (uamessage_reorder *)msg->data;
        szmsg = ordMsg->sz;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || updatePending )
            break;

        NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(ordMsg->owner);

        if ( !bhost )
        {
            log_netlog("\n+++ NORG: Havent found robo with owner %d (%ds)\n", ordMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        //yw_netGetUnitsCount(bhost->bact); // Not used

        NC_STACK_ypabact *fnd = yw_netFindReorderUnit(bhost, ordMsg->comm);
        if ( !fnd )
        {
            log_netlog("\n+++ NORG: Commander %d of owner %d not found (%ds)\n", ordMsg->comm, owner, yw->_timeStamp / 1000);
            break;
        }

        fnd->_commandID = ordMsg->commID;
        bhost->AddSubject(fnd);

        for (uint32_t i = 0; i < ordMsg->num; i++)
        {
            NC_STACK_ypabact *fnds = yw_netFindReorderUnit(bhost, ordMsg->units[i]);
            if ( fnds )
            {
                fnd->AddSubject(fnds);
            }
            else
            {
                log_netlog("\n+++ NORG: Slave %d of Owner %d not found (%ds)\n", ordMsg->units[i], owner, yw->_timeStamp / 1000);
            }
        }
    }
    break;

    case UAMSG_LOBBYINIT:
    {
        uamessage_lobbyInit *lobbyMsg = (uamessage_lobbyInit *)msg->data;
        szmsg = sizeof(uamessage_lobbyInit);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        yw->_GameShell->netLevelID = lobbyMsg->lvlID;
        yw->_GameShell->netLevelName = yw->GetLevelName(lobbyMsg->lvlID);

        int32_t index = yw->_netDriver->GetPlayerIndex( lobbyMsg->hostName );
        if ( index != -1 )
        {
            yw->_GameShell->lobbyPlayers[index].Ready = true;
            break;
        }

        TMapRegionInfo &minf = yw->_globalMapRegions.MapRegions[lobbyMsg->lvlID];
        int plCount = yw->_netDriver->GetPlayerCount();

        index = 0;

        if ( minf.IsFraction(World::OWNER_RESIST) )
        {
            if ( plCount > 0 )
            {
                yw->_GameShell->FreeFraction &= ~World::OWNER_RESIST_BIT;
                yw->_GameShell->lobbyPlayers[index].NetFraction = World::OWNER_RESIST_BIT;

                if ( index == yw->_netDriver->GetMyIndex() )
                    yw->_GameShell->SelectedFraction = World::OWNER_RESIST_BIT;

                plCount--;
                index++;
            }
        }
        else
        {
            yw->_GameShell->FreeFraction &= ~World::OWNER_RESIST_BIT;
        }

        if ( minf.IsFraction(World::OWNER_GHOR) )
        {
            if ( plCount > 0 )
            {
                yw->_GameShell->FreeFraction &= ~World::OWNER_GHOR_BIT;
                yw->_GameShell->lobbyPlayers[index].NetFraction = World::OWNER_GHOR_BIT;

                if ( index == yw->_netDriver->GetMyIndex() )
                    yw->_GameShell->SelectedFraction = World::OWNER_GHOR_BIT;

                plCount--;
                index++;
            }
        }
        else
        {
            yw->_GameShell->FreeFraction &= ~World::OWNER_GHOR_BIT;
        }

        if ( minf.IsFraction(World::OWNER_MYKO) )
        {
            if ( plCount > 0 )
            {
                yw->_GameShell->FreeFraction &= ~World::OWNER_MYKO_BIT;
                yw->_GameShell->lobbyPlayers[index].NetFraction = World::OWNER_MYKO_BIT;

                if ( index == yw->_netDriver->GetMyIndex() )
                    yw->_GameShell->SelectedFraction = World::OWNER_MYKO_BIT;

                plCount--;
                index++;
            }
        }
        else
        {
            yw->_GameShell->FreeFraction &= ~World::OWNER_MYKO_BIT;
        }

        if ( minf.IsFraction(World::OWNER_TAER) )
        {
            if ( plCount > 0 )
            {
                yw->_GameShell->FreeFraction &= ~World::OWNER_TAER_BIT;
                yw->_GameShell->lobbyPlayers[index].NetFraction = World::OWNER_TAER_BIT;

                if ( index == yw->_netDriver->GetMyIndex() )
                    yw->_GameShell->SelectedFraction = World::OWNER_TAER_BIT;

                plCount--;
                index++;
            }
        }
        else
        {
            yw->_GameShell->FreeFraction &= ~World::OWNER_TAER_BIT;
        }

        yw->SendCRC(yw->_GameShell->netLevelID);
    }
    break;

    case UAMSG_SETLEVEL:
    {
        uamessage_setLevel *stlvlMsg = (uamessage_setLevel *)msg->data;
        szmsg = sizeof(uamessage_setLevel);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        yw->_GameShell->netLevelID = stlvlMsg->lvlID;
        yw->_GameShell->netLevelName = yw->GetLevelName(stlvlMsg->lvlID);

        for (UserData::TNetPlayerLobbyData &pl : yw->_GameShell->lobbyPlayers)
            pl.DataChecksum = 0;

        TMapRegionInfo &minf = yw->_globalMapRegions.MapRegions[stlvlMsg->lvlID];

        int plCount = yw->_netDriver->GetPlayerCount();
        int32_t index = 0;

        if ( minf.IsFraction(World::OWNER_RESIST) )
        {
            if ( plCount )
            {
                yw->_GameShell->FreeFraction &= ~World::OWNER_RESIST_BIT;
                yw->_GameShell->lobbyPlayers[index].NetFraction = World::OWNER_RESIST_BIT;

                if ( index == yw->_netDriver->GetMyIndex() )
                    yw->_GameShell->SelectedFraction = World::OWNER_RESIST_BIT;

                plCount--;
                index++;
            }
        }
        else
        {
            yw->_GameShell->FreeFraction &= ~World::OWNER_RESIST_BIT;
        }

        if ( minf.IsFraction(World::OWNER_GHOR) )
        {
            if ( plCount )
            {
                yw->_GameShell->FreeFraction &= ~World::OWNER_GHOR_BIT;
                yw->_GameShell->lobbyPlayers[index].NetFraction = World::OWNER_GHOR_BIT;

                if ( index == yw->_netDriver->GetMyIndex() )
                    yw->_GameShell->SelectedFraction = World::OWNER_GHOR_BIT;

                plCount--;
                index++;
            }
        }
        else
        {
            yw->_GameShell->FreeFraction &= ~World::OWNER_GHOR_BIT;
        }

        if ( minf.IsFraction(World::OWNER_MYKO) )
        {
            if ( plCount )
            {
                yw->_GameShell->FreeFraction &= ~World::OWNER_MYKO_BIT;
                yw->_GameShell->lobbyPlayers[index].NetFraction = World::OWNER_MYKO_BIT;

                if ( index == yw->_netDriver->GetMyIndex() )
                    yw->_GameShell->SelectedFraction = World::OWNER_MYKO_BIT;

                plCount--;
                index++;
            }
        }
        else
        {
            yw->_GameShell->FreeFraction &= ~World::OWNER_MYKO_BIT;
        }

        if ( minf.IsFraction(World::OWNER_TAER) )
        {
            if ( plCount )
            {
                yw->_GameShell->FreeFraction &= ~World::OWNER_TAER_BIT;
                yw->_GameShell->lobbyPlayers[index].NetFraction = World::OWNER_TAER_BIT;

                if ( index == yw->_netDriver->GetMyIndex() )
                    yw->_GameShell->SelectedFraction = World::OWNER_TAER_BIT;

                plCount--;
                index++;
            }
        }
        else
        {
            yw->_GameShell->FreeFraction &= ~World::OWNER_TAER_BIT;
        }

        yw->SendCRC(yw->_GameShell->netLevelID);
    }
    break;

    case UAMSG_STARTPLASMA:
    {
        szmsg = sizeof(uamessage_startPlasma);
        uamessage_startPlasma *plasmaMsg = (uamessage_startPlasma *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags || updatePending )
            break;

        NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(plasmaMsg->owner);
        if ( !bhost )
        {
            log_netlog("\n+++ SP: Havent found robo with owner %d (%ds)\n", plasmaMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        NC_STACK_ypabact *bbact = NetGetBactByID(bhost, plasmaMsg->id);
        if ( !bbact )
        {
            log_netlog("\n+++ SP: vehicle %d doesn't exist\n", plasmaMsg->id);
            break;
        }

        bbact->_scale_time = plasmaMsg->time;
        bbact->_vp_extra[0].scale = plasmaMsg->scale;
        bbact->_vp_extra[0].pos = plasmaMsg->pos;
        bbact->_vp_extra[0].rotate = plasmaMsg->dir;
        bbact->_vp_extra[0].pos = plasmaMsg->pos;

        bbact->_vp_extra[0].SetVP(bbact->_vp_genesis);
        bbact->_vp_extra[0].flags |= EVPROTO_FLAG_ACTIVE | EVPROTO_FLAG_SCALE;

        bbact->_vp_extra_mode = 1;
    }
    break;

    case UAMSG_ENDPLASMA:
    {
        szmsg = sizeof(uamessage_endPlasma);
        uamessage_endPlasma *endpMsg = (uamessage_endPlasma *)msg->data;

        // Not held while an update is pending: it ends plasma on this
        // process's own unit, which the sender's UPDATE does not carry.
        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(endpMsg->owner);

        if ( !bhost )
        {
            log_netlog("\n+++ EP: Havent found robo with owner %d (%ds)\n", endpMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        if ( bhost != yw->_userRobo )
            break;

        NC_STACK_ypabact *bbact = NetGetBactByID(bhost, endpMsg->id);
        if ( !bbact )
        {
            log_netlog("\n+++ EP: vehicle %d doesn't exist\n", endpMsg->id);
            break;
        }

        bbact->_vp_extra_mode = 0;
        bbact->_scale_time = -1;
    }
    break;

    case UAMSG_STARTBEAM:
    {
        szmsg = sizeof(uamessage_startBeam);
        uamessage_startBeam *stbmMsg = (uamessage_startBeam *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(stbmMsg->owner);
        if ( !bhost )
        {
            log_netlog("\n+++ STB: Havent found robo with owner %d (%ds)\n", stbmMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        NC_STACK_yparobo *orobo = dynamic_cast<NC_STACK_yparobo *>(bhost);
        if (orobo)
        {
            orobo->_roboBeamPos = stbmMsg->pos;
            orobo->_roboBeamTimePre = 1500;

            SFXEngine::SFXe.startSound(&orobo->_soundcarrier, 9);
            orobo->_vp_extra_mode = 2;
        }
    }
    break;

    case UAMSG_ENDBEAM:
    {
        uamessage_endBeam *enbmMsg = (uamessage_endBeam *)msg->data;
        szmsg = sizeof(uamessage_endBeam);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(enbmMsg->owner);
        if ( !bhost )
        {
            log_netlog("\n+++ EP: Havent found robo with owner %d (%ds)\n", enbmMsg->owner, yw->_timeStamp / 1000);
            break;
        }

        bhost->_vp_extra[0].flags = 0;
        bhost->_vp_extra[1].flags = 0;
        bhost->_vp_extra_mode = 0;
    }
    break;

    case UAMSG_EXIT:
    {
        szmsg = sizeof(uamessage_exit);
        uamessage_exit *exitMsg = (uamessage_exit *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags && exitMsg->norm )
            break;

        if ( exitMsg->norm )
        {
            log_netlog(">>> received ANNOUNCEQUIT from %s at %d\n", msg->senderName.c_str(), yw->_timeStamp / 1000);
            yw->_GameShell->netPlayers[owner].Status = 3;
        }

        NC_STACK_ypabact *bhost = yw->yw_getHostByOwner(exitMsg->owner);

        if ( !bhost || bhost->_status == BACT_STATUS_DEAD )
        {
            if ( exitMsg->norm )
                break;
        }

        yw->_netEvent.EventType = 5;
        yw->_netEvent.TimeStamp = yw->_timeStamp;
        yw->_netEvent.PlayerName = msg->senderName;

        yw_arg159 arg159;
        arg159.Priority = 50;
        arg159.unit = nullptr;

        switch ( exitMsg->owner )
        {
        case 3:
            arg159.MsgID = 86;
            break;

        case 4:
            arg159.MsgID = 85;
            break;

        case 6:
            arg159.MsgID = 84;
            break;

        case 1:
            arg159.MsgID = 83;
            break;

        default:
            break;
        }

        yw->ypaworld_func159(&arg159);
    }
    break;

    case UAMSG_CRC:
    {
        szmsg = sizeof(uamessage_crc);
        uamessage_crc *crcMsg = (uamessage_crc *)msg->data;

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        int32_t index = yw->_netDriver->GetPlayerIndex(msg->senderName);
        if ( index != -1 )
            yw->_GameShell->lobbyPlayers[index].DataChecksum = crcMsg->checksum;

        yw->_GameShell->takTime = 0;
    }
    break;

    case UAMSG_REQPING:
    {
        uamessage_ping *pingMsg = (uamessage_ping *)msg->data;
        szmsg = sizeof(uamessage_ping);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        uamessage_ping pongMsg;
        pongMsg.owner = yw->_GameShell->netPlayerOwner;
        pongMsg.msgID = UAMSG_PONG;
        pongMsg.timestamp = pingMsg->timestamp;

        yw->NetSendMessage(&pongMsg, sizeof(pongMsg), msg->senderName, true);

        if ( yw->_updateMessage.frameTime >= 3 )
            break;

        yw->_netDriver->FlushBroadcastBuffer();
    }
    break;

    case UAMSG_PONG:
    {
        uamessage_ping *pongMsg = (uamessage_ping *)msg->data;
        szmsg = sizeof(uamessage_ping);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        int latency = yw->_GameShell->netPlayers[owner].Latency;

        if (latency)
            yw->_GameShell->netPlayers[owner].Latency = (4 * latency + yw->_timeStamp - pongMsg->timestamp) / 5;
        else
            yw->_GameShell->netPlayers[owner].Latency = yw->_timeStamp - pongMsg->timestamp;

        if ( yw->_GameShell->isHost && yw->_GameShell->netProblem != 1 && yw->_GameShell->netPlayers[owner].Latency >= 7000 )
        {
            yw->_GameShell->netProblem = 1;
            yw->_GameShell->netProblemCountDown = 200;
            yw->_GameShell->latencyCheck = 5;

            uamessage_startproblem prblm;
            prblm.owner = yw->_GameShell->netPlayerOwner;
            prblm.msgID = UAMSG_STARTPROBLEM;
            prblm.problem = 1;

            yw->NetBroadcastMessage(&prblm, sizeof(prblm), true);
        }
    }
    break;

    case UAMSG_STARTPROBLEM:
    {
        uamessage_startproblem *prblmMsg = (uamessage_startproblem *)msg->data;
        szmsg = sizeof(uamessage_startproblem);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        yw->_GameShell->netProblem = prblmMsg->problem;

        if ( prblmMsg->problem != 1 )
            break;

        yw->_GameShell->netProblemCountDown = 500;
    }
    break;

    case UAMSG_ENDPROBLEM:
    {
        uamessage_endproblem *eprblmMsg = (uamessage_endproblem *)msg->data;
        szmsg = sizeof(uamessage_endproblem);

        if ( yw->_GameShell->netPlayers[owner].DestroyFlags )
            break;

        yw->_GameShell->netAllOk = eprblmMsg->solved;
        yw->_GameShell->netAllOkCountDown = 3000;

        if ( eprblmMsg->solved == 3 )
            yw->_GameShell->netAllOkCountDown = 0;

        yw->_GameShell->netProblem = 0;
    }
    break;

    case UAMSG_SCORE:
    {
        uamessage_score *scoreMsg = (uamessage_score *)msg->data;
        szmsg = sizeof(uamessage_score);

        yw->_gameplayStats = scoreMsg->status;

    }
    break;

    default:
        printf("Make me yw_handleNormMsg :  UAMSG_BASE + %d\n", msgID - UAMSG_BASE);
        break;
    }

    return szmsg;
}
