// Network session upkeep: host station setup, player checks, connection problems and the stats overlay.
// Multiplayer game logic: message handling and synchronisation of units and sectors.
#include <cstdlib>
#include <cstring>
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


bool NC_STACK_ypaworld::yw_NetSetHostStations(const std::vector<MapRobo> &Robos)
{
    _levelInfo.OwnerMask = 0;
    _levelInfo.UserMask = 0;

    for (size_t i = 0; i < _GameShell->netPlayers.size(); i++)
    {
        UserData::TNetPlayerData &pl = _GameShell->netPlayers[i];
        pl.Ready = false;
        pl.Owner = i;
    }

    const MapRobo *selHost = nullptr;

    int owner = 0;

    for ( const TDPPlayerData &plData :  _netDriver->GetPlayersData() )
    {
        if ( (size_t)plData.Index >= Robos.size() )
        {
            log_netlog("No Robo declared for player %d\n", Robos.size());
            return false;
        }

        int selFraction;

        if ( plData.IsItMe() )
        {
            selFraction = _GameShell->SelectedFraction;
        }
        else
        {
            selFraction = _GameShell->lobbyPlayers[plData.Index].NetFraction;
        }

        if ( selFraction == 0 )
        {
            log_netlog("Error no race for robo %s found\n", plData.name.c_str());
            return false;
        }

        switch ( selFraction )
        {
        case World::OWNER_RESIST_BIT:
            owner = 1;
            break;
        case World::OWNER_GHOR_BIT:
            owner = 6;
            break;
        case World::OWNER_MYKO_BIT:
            owner = 3;
            break;
        case World::OWNER_TAER_BIT:
            owner = 4;
            break;
        default:
            break;
        }

        selHost = nullptr;
        _GameShell->lobbyPlayers[plData.Index].Owner = owner;

        for ( const MapRobo &host: Robos )
        {
            if ( owner == host.Owner )
            {
                selHost = &host;
                break;
            }
        }

        if ( !selHost )
        {
            log_netlog("Oh! No owner %d specified in LDF, but somebody wanted to play it!\n", owner);
            return false;
        }

        vec3d place(selHost->Pos);

        _GameShell->netPlayers[owner].Name = plData.name;

        ypaworld_arg136 arg136;
        arg136.stPos = place.X0Z() - vec3d::OY(30000.0);
        arg136.vect = vec3d::OY(50000.0);
        arg136.flags = 0;

        ypaworld_func136(&arg136);

        if ( arg136.isect )
            place.y += arg136.isectPos.y;
        else
            log_netlog("Warning: Robo placed without y-correction\n");

        ypaworld_arg146 arg146;
        switch ( selFraction )
        {
        case World::OWNER_RESIST_BIT:
            arg146.vehicle_id = 56;
            break;
        case World::OWNER_GHOR_BIT:
            arg146.vehicle_id = 57;
            break;
        case World::OWNER_MYKO_BIT:
            arg146.vehicle_id = 58;
            break;
        case World::OWNER_TAER_BIT:
            arg146.vehicle_id = 60;
            break;
        default:
            break;
        }
        arg146.pos = place;

        NC_STACK_ypabact *hostObj = ypaworld_func146(&arg146);

        if ( !hostObj )
        {
            log_netlog("NetPlaceRobos: Unable to create robo (owner %d, type %d)\n", plData.Index + 1, arg146.vehicle_id);
            return false;
        }

        hostObj->_owner = owner;
        hostObj->_gid |= owner << 24;

        _levelInfo.OwnerMask |= 1 << owner;

        for (NC_STACK_ypabact* &bct :  hostObj->_kidList)
        {
            bct->_gid |= owner << 24;
            bct->_owner = owner;
        }

        if ( plData.IsItMe() )
        {
            hostObj->setBACT_viewer(true);
            hostObj->setBACT_inputting(true);
            _GameShell->netPlayerOwner = owner;
            _levelInfo.UserMask |= 1 << owner;
        }

        ypaworld_func134(hostObj);

        hostObj->setBACT_bactCollisions(true);

        NC_STACK_yparobo *robo = static_cast<NC_STACK_yparobo *>(hostObj);
        robo->setROBO_fillMode(15);

        int enrg = selHost->Energy / 4;

        robo->setROBO_battVehicle(enrg);
        robo->setROBO_battBeam(enrg);
        robo->setROBO_viewAngle(selHost->ViewAngle);

        hostObj->_energy = enrg;
        hostObj->_energy_max = enrg;

        if ( selHost->ReloadConst )
            hostObj->_reload_const = selHost->ReloadConst;
        else
            hostObj->_reload_const = hostObj->_energy_max;
    }
    return true;
}

size_t NC_STACK_ypaworld::ypaworld_func179(yw_arg161 *arg)
{
    bact_id = 0x10000;

    _particles.Clear();

    TLevelDescription proto;
    bool loadOK = false;

    if ( LevelCommonLoader(&proto, arg->lvlID, arg->field_4) )
    {
        if ( LoadTypeMap(proto.TypStr) )
        {
            if ( LoadOwnerMap(proto.OwnStr) )
            {
                if ( LoadHightMap(proto.HgtStr) )
                {
                    if ( yw_NetSetHostStations(proto.Robos) )
                    {
                        if ( LoadBlgMap(proto.BlgStr) )
                        {
                            for (int y = 0; y < _mapSize.y; y++)
                            {
                                for (int x = 0; x < _mapSize.x; x++)
                                {
                                    CellCheckHealth(&_cells(x, y), World::OWNER_RECALC, nullptr);
                                }
                            }

                            yw_InitTechUpgradeBuildings();
                            InitGates();
                            InitSuperItems();
                            UpdatePowerEnergy();

                            PrepareAllFillers();

                            if ( sb_0x451034(this) )
                                loadOK = true;
                        }
                    }
                }
            }
        }
    }

    if ( !loadOK )
    {
        log_netlog("Unable to init network level (1)\n");
        DeleteLevel();
        return 0;
    }

    // Multiplayer follows the same fresh-level tactical-map zoom as single-player.
    SetFreshLevelTacticalMapZoom();

    _lvlPrimevalTypeMap = _lvlTypeMap;
    _lvlPrimevalOwnMap = _lvlOwnMap;

    _GameShell->msgcount = 0;

    for (UserData::TNetPlayerLobbyData &pl : _GameShell->lobbyPlayers)
    {
        pl.Msg.clear();
        pl.IsTrouble = false;
        pl.UpdateCountDown = 0;
    }

    for (UserData::TNetPlayerData &pl : _GameShell->netPlayers)
    {
        pl.DestroyFlags = 0;
        pl.Ready = false;
        pl.LastMessageTime = _timeStamp + 1000;
        pl.TimeStamp = 0;
        pl.Status = 0;
        pl.ProblemCountDown = 0;
    }

    for ( NC_STACK_ypabact* &bct : _unitsList )
        _GameShell->netPlayers[ bct->_owner ].Status = 1;

    NC_STACK_ypabact *fndHost = nullptr;
    for ( NC_STACK_ypabact* &host : _unitsList )
    {
        if (host->_owner == _GameShell->netPlayerOwner)
        {
            fndHost = host;
            break;
        }
    }

    _GameShell->netPlayers[ _GameShell->netPlayerOwner ].Ready = true;
    _isNetGameStarted = false;

    _netStartTimer = System::IniConf::NetWaitStart.Get<int>();
    _GameShell->kickTime = System::IniConf::NetKickoff.Get<int>();

    log_netlog("netstarttime was initialized with %d sec\n", _netStartTimer / 1000);
    log_netlog("kickoff was initialized with      %d sec\n", _GameShell->kickTime / 1000);

    if ( fndHost )
    {
        uamessage_syncgame syncMsg;
        syncMsg.owner = _GameShell->netPlayerOwner;
        syncMsg.msgID = UAMSG_SYNCGM;
        syncMsg.hostID = fndHost->_gid;

        int gn = 0;
        for(NC_STACK_ypabact* &bct : fndHost->_kidList)
        {
            if (gn >= 8)
                break;

            int rbgun = 0;
            if (bct->_bact_type == BACT_TYPES_GUN)
                rbgun = (static_cast<NC_STACK_ypagun *>(bct))->IsRoboGun();

            if (rbgun)
            {
                syncMsg.gun[gn] = bct->_gid;
                gn++;
            }
        }

        NetBroadcastMessage(&syncMsg, sizeof(syncMsg), true);

        _netDriver->FlushBroadcastBuffer();

        log_netlog("Sent a READY TO PLAY to all for my Owner %d\n", _GameShell->netPlayerOwner);

        fndHost->setBACT_viewer(true);
    }

    _GameShell->netsend_count = 0;
    _GameShell->netrecv_count = 0;
    _GameShell->netrecv_time = 0;
    _GameShell->netsend_speed = 0;
    _GameShell->netrecv_speed = 0;
    _GameShell->netrecv_bpsMin = 0;
    _GameShell->netrecv_bpsMax = 0;
    _GameShell->netrecv_bpsAvr = 0;
    _GameShell->netsend_bpsMin = 0;
    _GameShell->netsend_bpsMax = 0;
    _GameShell->netsend_bpsAvr = 0;
    _GameShell->net_gcnt = 0;
    _GameShell->net_packet_size = 0;
    _GameShell->net_packet_min = 0;
    _GameShell->net_packet_max = 0;
    _GameShell->net_packet_cnt = 0;
    _GameShell->net_packet_avr = 0;
    _GameShell->deadCheckTime = _timeStamp + 300000;
    _GameShell->sendScoreCountDown = 3000;

    _playersStats.fill(World::TPlayerStatus());

    return 1;
}

void yw_NetHandleProblems(NC_STACK_ypaworld *yw)
{
    UserData *usr = yw->_GameShell;
    switch ( usr->netProblem )
    {
    case 1:
        usr->ResetInputPeriod = true;
        usr->netProblemCountDown--;

        if ( usr->netProblemCountDown <= 0 )
        {
            usr->netProblem = 0;
            usr->netAllOk = 3;
            usr->netAllOkCountDown = 0;

            for (UserData::TNetPlayerData &pl : usr->netPlayers)
                pl.Latency = 0;

            if ( usr->isHost )
            {
                uamessage_endproblem eProblm;
                eProblm.owner = usr->netPlayerOwner;
                eProblm.msgID = UAMSG_ENDPROBLEM;
                eProblm.solved = 3;

                yw->NetBroadcastMessage(&eProblm, sizeof(eProblm), true);
            }
        }
        break;

    case 3:
        usr->netProblemCountDown -= yw->_updateMessage.frameTime;
        if ( usr->netProblemCountDown < 0 )
        {
            yw->_levelInfo.State = TLevelInfo::STATE_ABORTED;
            usr->netProblem = 0;
        }
        break;

    case 4:
        usr->netProblemCountDown -= yw->_updateMessage.frameTime;

        if ( usr->netProblemCountDown < 0 )
        {
            usr->netProblem = 0;
            for (int i = 0; i < 8; i++)
                usr->netPlayers[i].DestroyFlags &= ~2;
        }
        break;

    default:
        break;
    }
}

int yw_NetCheckPlayers(NC_STACK_ypaworld *yw)
{
    int v2 = 0;
    UserData *usr = yw->_GameShell;

    for ( const TDPPlayerData &plData : yw->_netDriver->GetPlayersData() )
    {
        if ( !plData.IsItMe() )
        {
            UserData::TNetPlayerData *plr = nullptr;

            for ( UserData::TNetPlayerData &pl : usr->netPlayers )
            {
                if ( StriCmp(pl.Name, plData.name) == 0 )
                {
                    plr = &pl;
                    break;
                }
            }

            if ( plr )
            {
                if ( plr->ProblemCountDown > 0 )
                {
                    plr->ProblemCountDown -= yw->_updateMessage.frameTime;
                    if ( plr->ProblemCountDown <= 0 )
                        plr->Status = 1;
                }

                int tm = yw->_updateMessage.gTime - plr->LastMessageTime;

                if ( yw->_isNetGameStarted && tm > 7000 )
                {
                    SPEED_DOWN_NET = true;

                    if ( tm / 1000 != (tm - yw->_updateMessage.frameTime) / 1000 )
                    {
                        log_netlog("Waiting for player %s. (time %ds at %ds)\n", plData.name.c_str(), tm / 1000, yw->_timeStamp / 1000);
                        log_netlog("    Reduce data transfer rate\n");
                    }

                    usr->problemTimer = 4000;

                    plr->Status = 2;
                    plr->ProblemCountDown = 5000;

                    if ( (yw->_updateMessage.gTime - (int)plr->LastMessageTime) > usr->kickTime )
                    {
                        if ( usr->isHost )
                        {
                            uamessage_kick msgKk;
                            msgKk.owner = plr->Owner;
                            msgKk.msgID = UAMSG_KICK;
                            std::snprintf(msgKk.text, sizeof(msgKk.text), "%s", plr->Name.c_str());

                            yw_cleanPlayer(yw, plr->Name, 0, 0);

                            if ( usr->netProblem != 3 )
                            {
                                usr->netProblemName = msgKk.text;
                                usr->netProblem = 4;
                                usr->netProblemCountDown = 15000;
                            }

                            v2 = 1;

                            yw->NetBroadcastMessage(&msgKk, sizeof(msgKk), true);

                            yw_DestroyPlayer(yw, msgKk.text);

                            log_netlog(">>> I have kicked off %s because I haven't heard anything for %d sec (at time %d)\n", msgKk.text, usr->kickTime / 1000, yw->_timeStamp / 1000);
                        }
                    }

                    if ( (yw->_updateMessage.gTime - plr->LastMessageTime) > 20000 )
                    {
                        if ( !usr->isHost )
                        {
                            if ( usr->netProblem != 4 && usr->netProblem != 3 )
                            {
                                usr->netProblem = 5;
                                usr->netProblemCountDown = 10;
                                v2 = 1;
                            }
                        }
                    }

                    plr->ConnectionProblem = true;
                }
                else
                {
                    plr->ConnectionProblem = false;
                }
            }
            else
            {
                log_netlog("Warning: No Playerdata for player %s in PlayersOK() (%ds)\n", plData.name.c_str(), yw->_timeStamp / 1000);
            }
        }
    }

    if ( usr->netProblem == 5 && !v2 )
        usr->netProblem = 0;

    return 1;
}

int yw_NetCheckPlayersInGame(NC_STACK_ypaworld *yw)
{
    UserData *usr = yw->_GameShell;

    int numpl = yw->_netDriver->GetPlayerCount();

    if ( yw->_isNetGameStarted )
        return 1;

    int rdypl = 0;
    std::vector<UserData::TNetPlayerData*> wting;
    wting.reserve(World::CVMaxNetPlayers);

    for(UserData::TNetPlayerData &pl : usr->netPlayers)
    {
        if (!pl.Name.empty())
        {
            if ( pl.Ready )
                rdypl++;
            else if (pl.Owner != 0)
                wting.push_back(&pl);
        }
    }

    if ( rdypl == numpl )
    {
        yw->_isNetGameStarted = true;
        return 1;
    }

    SDL_Delay(50);

    TInputState inpt;
    Input::Engine.QueryInput(&inpt);

    CmdStream buf;
    buf.reserve(1024);

    FontUA::select_tileset(&buf, 0);
    FontUA::set_xpos(&buf, 0);
    FontUA::set_ypos(&buf, 0);
    FontUA::copy_position(&buf);
    FontUA::add_txt(&buf, 2 * yw->_screenSize.x / 3 - 1, 1,  Locale::Text::Get(Locale::LBL_WAITINGFOR, Locale::DefaultStrings::WaitingForPlayers) );
    FontUA::next_line(&buf);

    yw->_netStartTimer -= inpt.Period;
    if ( yw->_netStartTimer > 0 )
    {
        std::string timeStr = fmt::sprintf("(%d)", yw->_netStartTimer / 1000);

        FontUA::copy_position(&buf);
        FontUA::add_txt(&buf, yw->_screenSize.x / 3 - 1, 1, timeStr);
        FontUA::next_line(&buf);
    }

    for(UserData::TNetPlayerData *pl : wting)
    {
        if ( yw->_netStartTimer <= 0 && usr->isHost )
        {
            uamessage_kick msgKk;
            std::snprintf(msgKk.text, sizeof(msgKk.text), "%s", pl->Name.c_str());
            msgKk.msgID = UAMSG_KICK;
            msgKk.owner = pl->Owner;

            yw_cleanPlayer(yw, pl->Name, 0, 0);

            yw->NetBroadcastMessage(&msgKk, sizeof(msgKk), true);

            yw_DestroyPlayer(yw, msgKk.text);

            if ( usr->netProblem != 3 )
            {
                usr->netProblemName = msgKk.text;

                yw->_GameShell->netProblem = 4;
                yw->_GameShell->netProblemCountDown = 15000;
            }
            log_netlog(">>> I have kicked off %s because I didn't heard anything after loading (time %d)\n", msgKk.text, yw->_timeStamp / 1000);
            log_netlog("    netstarttime was %d\n", yw->_netStartTimer);
        }
        else
        {
            std::string tmpstr = "   ";
            tmpstr += pl->Name;

            FontUA::copy_position(&buf);
            FontUA::add_txt(&buf, yw->_screenSize.x - 1, 1, tmpstr);
            FontUA::next_line(&buf);
        }
    }

    if ( yw->_netStartTimer <= 0 )
    {
        if ( yw->_GameShell->isHost )
            return 1;

        FontUA::copy_position(&buf);
        FontUA::add_txt(&buf, yw->_screenSize.x - 1, 1,
                        Locale::Text::OpenUA(Locale::OUA_WAITING_FOR_HOST));
        FontUA::next_line(&buf);
    }

    FontUA::set_end(&buf);

    GFX::Engine.BeginFrame();

    GFX::Engine.ProcessDrawSeq(buf);

    GFX::Engine.EndFrame();

    return 0;
}

void yw_NetCheckPing(NC_STACK_ypaworld *yw)
{
    UserData *usr = yw->_GameShell;

    if ( usr->latencyCheck <= 0 && usr->isHost && (usr->netProblem == 0 || usr->netProblem == 1) )
    {
        if ( usr->netProblem == 1 )
            usr->latencyCheck = 5;
        else
            usr->latencyCheck = 2000;

        uamessage_ping rPing;
        rPing.owner = usr->netPlayerOwner;
        rPing.msgID = UAMSG_REQPING;
        rPing.timestamp = yw->_timeStamp;

        yw->NetBroadcastMessage(&rPing, sizeof(rPing), true);

        if ( yw->_updateMessage.frameTime < 3 )
        {
            yw->_netDriver->FlushBroadcastBuffer();
        }
    }
    else
    {
        usr->latencyCheck -= yw->_updateMessage.frameTime;
    }
}

void yw_NetMsgHndlLoop(NC_STACK_ypaworld *yw)
{
    while ( true )
    {
        if ( yw->_GameShell->netProblem != 0 )
            yw_NetHandleProblems(yw);

        yw->_GameShell->netAllOkCountDown -= yw->_updateMessage.frameTime;

        yw_HandleNetMsg(yw);

        if ( yw->_levelInfo.State == TLevelInfo::STATE_ABORTED )
            break;

        SPEED_DOWN_NET = false;

        if ( yw_NetCheckPlayers(yw) && yw_NetCheckPlayersInGame(yw) )
        {
            yw_NetCheckPing(yw);

            if ( yw->_GameShell->problemTimer > 0 )
                yw->_GameShell->problemTimer -= yw->_updateMessage.frameTime;
            break;
        }
    }
}

void yw_NetDrawStats(NC_STACK_ypaworld *yw)
{
    bool toDraw = false;

    std::string t[16];

    UserData *usr = yw->_GameShell;

    TileMap *font29 = yw->_guiTiles[29].get();
    CmdStream drawbuf;
    drawbuf.reserve(2000);

    FontUA::select_tileset(&drawbuf, 29);
    FontUA::set_center_xpos(&drawbuf, font29->h - (yw->_screenSize.x / 2) );
    FontUA::set_center_ypos(&drawbuf, font29->h - (yw->_screenSize.y / 2) );

    if ( usr->disconnected == false && usr->problemTimer > 0 )
    {
        if ( (yw->_updateMessage.gTime / 300) & 1 )
        {
            FontUA::store_u8(&drawbuf, 65);
        }
    }

    FontUA::set_end(&drawbuf);

    GFX::Engine.ProcessDrawSeq(drawbuf);

    int numelm = 0;

    if ( usr->netProblem )
    {
        toDraw = true;

        switch ( usr->netProblem )
        {
        case 1:
            if ( usr->isHost )
            {
                t[0] = Locale::Text::Advanced(Locale::ADV_HOSTLATENCY);
                t[1] = fmt::sprintf("%s %d", Locale::Text::Advanced(Locale::ADV_WAIT1), usr->netProblemCountDown);
                numelm = 2;
            }
            else
            {
                t[0] = Locale::Text::Advanced(Locale::ADV_CLILATENCY);
                t[1] = fmt::sprintf("%s %d", Locale::Text::Advanced(Locale::ADV_WAIT2), usr->netProblemCountDown);
                numelm = 2;
            }
            break;

        case 3:
            t[0] = Locale::Text::Advanced(Locale::ADV_KICKEDPROBLEM);
            t[1] = fmt::sprintf("%s %d", Locale::Text::Advanced(Locale::ADV_LVLAUTOFINISH), usr->netProblemCountDown / 1000);
            numelm = 2;
            break;

        case 4:
            t[0] = Locale::Text::Advanced(Locale::ADV_PLREMOVED);
            t[1] = fmt::sprintf(Locale::Text::Advanced(Locale::ADV_COZNETPROBLEM));
            numelm = 2;

            for(UserData::TNetPlayerData &pl : usr->netPlayers)
            {
                if (pl.DestroyFlags & 2)
                {
                    t[numelm] = pl.Name;
                    numelm++;
                }
            }
            break;

        case 5:
            t[0] = Locale::Text::Advanced(Locale::ADV_NOCONNTOPL);
            t[1] = fmt::sprintf(Locale::Text::Advanced(Locale::ADV_FINISHIFNOT));
            numelm = 2;

            for(UserData::TNetPlayerData &pl : usr->netPlayers)
            {
                if ( (yw->_updateMessage.gTime - pl.LastMessageTime) > 20000 )
                {
                    if ( pl.Ready )
                    {
                        if ( StriCmp(pl.Name, usr->netPlayerName) )
                        {
                            t[numelm] = pl.Name;
                            numelm++;
                        }
                    }
                }
            }
            break;

        default:
            break;
        }
    }
    else
    {
        if ( usr->netAllOkCountDown > 0 )
        {
            numelm = 1;
            toDraw = true;

            if ( usr->netAllOk == 1 )
            {
                t[0] = Locale::Text::Advanced(Locale::ADV_NETISOK);
            }
            else if ( usr->netAllOk == 2 )
            {
                t[0] = Locale::Text::Advanced(Locale::ADV_UNRESPROBLM);
            }
            else if ( usr->netAllOk == 3 )
            {
                t[0] = "   ";
                toDraw = false;
            }
            else
            {
                t[0] = "???";
            }
        }
    }

    if ( toDraw )
    {
        TileMap *font0 = yw->_guiTiles[0].get();
        drawbuf.clear();

        FontUA::select_tileset(&drawbuf, 0);
        FontUA::set_center_xpos(&drawbuf, yw->_screenSize.x / 4 - yw->_screenSize.x / 2);
        FontUA::set_center_ypos(&drawbuf, 12 - yw->_screenSize.y / 2);

        GuiBase::FormateTitle(yw, yw->_screenSize.x / 4 - yw->_screenSize.x / 2,
                                    12 - yw->_screenSize.y / 2,
                                    yw->_screenSize.x / 2,
                                    Locale::Text::Advanced(Locale::ADV_NETSTATUS),
                                    &drawbuf, 0, 0);

        FontUA::next_line(&drawbuf);

        FontUA::select_tileset(&drawbuf, 0);

        for(int i = 0; i < numelm; i++)
        {
            FontUA::store_u8(&drawbuf, '{');

            FontUA::copy_position(&drawbuf);
            FontUA::op17(&drawbuf, yw->_screenSize.x / 2 - font0->map['}'].w);

            FontUA::store_u8(&drawbuf, ' ');
            FontUA::store_u8(&drawbuf, '}');

            FontUA::add_txt(&drawbuf, yw->_screenSize.x / 2 - 2 * font0->map['W'].w, 4, t[i] );

            FontUA::next_line(&drawbuf);
        }

        FontUA::set_yoff(&drawbuf, font0->h - 1);

        FontUA::store_u8(&drawbuf, 'x');
        FontUA::op17(&drawbuf, yw->_screenSize.y / 2 - font0->map['z'].w);
        FontUA::store_u8(&drawbuf, 'y');
        FontUA::store_u8(&drawbuf, 'z');

        FontUA::set_end(&drawbuf);

        GFX::Engine.ProcessDrawSeq(drawbuf);
    }
}
