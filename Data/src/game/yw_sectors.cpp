// Sector state, building health, Wunderstein activation and sector accessors.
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
#include "game/ypabact_internal.h"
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

void sub_47C1EC(NC_STACK_ypaworld *yw, TMapGem *gemProt, int *a3, int *a4)
{
    switch ( yw->_GameShell->netPlayerOwner )
    {
    case 1:
        *a3 = gemProt->NwVprotoNum1;
        *a4 = gemProt->NwBprotoNum1;
        break;

    case 6:
        *a3 = gemProt->NwVprotoNum2;
        *a4 = gemProt->NwBprotoNum2;
        break;

    case 3:
        *a3 = gemProt->NwVprotoNum3;
        *a4 = gemProt->NwBprotoNum3;
        break;

    case 4:
        *a3 = gemProt->NwVprotoNum4;
        *a4 = gemProt->NwBprotoNum4;
        break;

    default:
        *a3 = 0;
        *a4 = 0;
        break;
    }
}

void sub_47C29C(NC_STACK_ypaworld *yw, cellArea *cell, int a3)
{
    TMapGem &gem = yw->_techUpgrades[a3];

    int a3a, a4;
    sub_47C1EC(yw, &gem, &a3a, &a4);

    yw->_upgradeId = a3;
    yw->_upgradeTimeStamp = yw->_timeStamp;
    yw->_upgradeVehicleId = a3a;
    yw->_upgradeWeaponId = 0;
    yw->_upgradeBuildId = a4;
    yw->_upgradeMaxActiveVehicleId = 0;
    yw->_upgradeAbilityId = 0;

    if ( a3a )
    {
        yw->_vhclProtos[a3a].disable_enable_bitmask = 0;
        yw->_vhclProtos[a3a].disable_enable_bitmask |= 1 << yw->_GameShell->netPlayerOwner;
    }

    if ( a4 )
    {
        yw->_buildProtos[a4].EnableMask = 0;
        yw->_buildProtos[a4].EnableMask |= 1 << yw->_GameShell->netPlayerOwner;
    }

    yw_arg159 v14;
    v14.txt = Locale::Text::Feedback(Locale::FEEDBACK_TECHUP);
    v14.unit = nullptr;
    v14.Priority = 48;

    if ( gem.Type )
        v14.MsgID = World::Log::GetUpgradeLogID(gem.Type);
    else
        v14.MsgID = 0;

    v14.IgnoreAudioTimeScale = true;
    yw->ypaworld_func159(&v14);
    yw->PlayConfiguredGemUnlockSound();

    if ( yw->_isNetGame && yw->_netExclusiveGem )
    {
        uamessage_upgrade upMsg;
        upMsg.msgID = UAMSG_UPGRADE;
        upMsg.owner = yw->_GameShell->netPlayerOwner;
        upMsg.enable = 1;
        upMsg.upgradeID = a3;

        yw->NetBroadcastMessage(&upMsg, sizeof(upMsg), true);
    }

    cell->PurposeType = cellArea::PT_TECHDEACTIVE;
}

void ypaworld_func129__sub1(NC_STACK_ypaworld *yw, cellArea *cell, int a3)
{
    TMapGem &gem = yw->_techUpgrades[a3];

    int a3a;
    int a4;

    sub_47C1EC(yw, &gem, &a3a, &a4);

    if ( a3a )
        yw->_vhclProtos[a3a].disable_enable_bitmask = 0;

    if ( a4 )
        yw->_buildProtos[a4].EnableMask = 0;

    std::string v13 = Locale::Text::Feedback(Locale::FEEDBACK_TECHDOWN) + gem.MsgDefault;

    yw_arg159 arg159;
    arg159.unit = nullptr;
    arg159.Priority = 80;
    arg159.txt = v13;
    arg159.MsgID = 29;

    yw->ypaworld_func159(&arg159);

    if ( yw->_isNetGame )
    {
        uamessage_upgrade upMsg;
        upMsg.msgID = UAMSG_UPGRADE;
        upMsg.owner = yw->_GameShell->netPlayerOwner;
        upMsg.enable = 0;
        upMsg.upgradeID = a3;

        yw->NetBroadcastMessage(&upMsg, sizeof(upMsg), true);
    }

    cell->PurposeIndex = 0;
    cell->PurposeType = cellArea::PT_NONE;
}

void NC_STACK_ypaworld::yw_ActivateWunderstein(cellArea *cell, int gemid)
{
    _upgradeVehicleId = 0;
    _upgradeBuildId = 0;
    _upgradeMaxActiveVehicleId = 0;
    _upgradeAbilityId = 0;
    _upgradeWeaponId = 0;

    // Compared after the actions, to name in the popup the ability this GEM unlocked.
    std::set<int32_t> knownAbilities;
    for (const World::TSpecialAbilityProfile *ability : GetSpecialAbilitiesFor(cell->owner))
        knownAbilities.insert(ability->id);

    _upgradeId = gemid;
    _upgradeTimeStamp = _timeStamp;

    TMapGem &gem = _techUpgrades[gemid];
    bool parseSuccessful = false;

    if ( !gem.ScriptFile.empty() )
    {
        parseSuccessful = LoadProtosScript(gem.ScriptFile);
        if ( !parseSuccessful )
            ypa_log_out("yw_ActivateWunderstein: ERROR parsing script %s.\n", gem.ScriptFile.c_str());
    }
    else
    {
        std::string tmp = Common::Env.SetPrefix("rsrc", "data:");

        ScriptParser::HandlersList parsers {
            new World::Parsers::BuffProfileParser(&_buffProfiles),
            new World::Parsers::DebuffProfileParser(&_debuffProfiles),
            new World::Parsers::SpecialAbilityProfileParser(&_specialAbilityDefs),
            new World::Parsers::VhclProtoParser(this),
            new World::Parsers::WeaponProtoParser(this),
            new World::Parsers::BuildProtoParser(this)
        };

        parseSuccessful = ScriptParser::ParseStringList(gem.ActionsList, parsers, ScriptParser::FLAG_NO_SCOPE_SKIP);
        Common::Env.SetPrefix("rsrc", tmp);
        if ( parseSuccessful )
            ResolveStatusProfileLinks();
    }

    for (const World::TSpecialAbilityProfile *ability : GetSpecialAbilitiesFor(cell->owner))
    {
        if ( !knownAbilities.count(ability->id) )
        {
            _upgradeAbilityId = ability->id;
            break;
        }
    }

    yw_arg159 arg159;
    arg159.unit = nullptr;
    arg159.Priority = 48;
    arg159.txt = Locale::Text::Feedback(Locale::FEEDBACK_TECHUP);

    if ( gem.Type )
        arg159.MsgID = World::Log::GetUpgradeLogID(gem.Type);
    else
        arg159.MsgID = 0;

    arg159.IgnoreAudioTimeScale = true;
    ypaworld_func159(&arg159);

    if ( parseSuccessful )
        PlayConfiguredGemUnlockSound();

    cell->PurposeType = cellArea::PT_TECHDEACTIVE;
}

void sub_44FD6C(NC_STACK_ypaworld *yw, const cellArea &cell, int bldX, int bldY)
{
    Common::Point dist = yw->_viewerBact->_cellId.AbsDistance( cell.CellId );

    if ( dist.x + dist.y <= (yw->_renderSectors - 1) / 2 )
    {
        const TLego &v10 = yw->_legoArray[  yw->GetLegoBld(&cell, bldX, bldY) ];

        vec3d ttt = World::SectorIDToCenterPos3( cell.CellId );
        ttt.y = cell.height;

        if ( cell.SectorType != 1 )
        {
            ttt.x += (bldX - 1) * 300.0;
            ttt.z += (bldY - 1) * 300.0;
        }

        for (const TLego::ExFX &fx : v10.Explosions)
        {
            if ( fx.Index >= yw->_fxLimit )
                break;

            ypaworld_arg146 arg146;
            arg146.vehicle_id = fx.ObjectID;
            arg146.pos = fx.Position + ttt;

            BruchEmission emission;
            emission.position = arg146.pos;
            emission.visualPosition = arg146.pos;
            const vec3d direction(fx.Position.x, -150.0, fx.Position.z);
            emission.launch = direction / direction.length() * 30.0;
            NC_STACK_ypabact *boom = yw->SpawnBruchEffect(&arg146, emission);

            if ( boom && !boom->_inlinePhysicalFX )
            {
                boom->_owner = 0;

                setState_msg arg78;
                arg78.newStatus = BACT_STATUS_DEAD;
                arg78.setFlags = BACT_STFLAG_DEATH1;
                arg78.unsetFlags = 0;
                boom->SetState(&arg78);

                // Building LEGO explosion objects are spawned directly in the
                // going-down state, which only starts SND_GODOWN. The dedicated
                // building sound objects define SND_EXPLODE instead, so trigger
                // that existing slot at creation time. Objects without an
                // explode sample remain silent through the normal sound fallback.
                SFXEngine::SFXe.startSound(&boom->_soundcarrier,
                                           World::TVhclProto::SND_EXPLODE);

                yw->ypaworld_func134(boom);

                bact_arg83 arg83;
                arg83.pos = arg146.pos;
                arg83.energ = 40000;
                arg83.pos2.x = fx.Position.x;
                arg83.pos2.y = -150.0;
                arg83.pos2.z = fx.Position.z;

                float tmp = arg83.pos2.length();

                if ( tmp > 0.1 )
                    arg83.pos2 /= tmp;

                arg83.force = 30.0;
                arg83.mass = 50.0;

                boom->ApplyImpulse(&arg83);
            }
        }
    }
}

void ypaworld_func129__sub0(NC_STACK_ypaworld *yw, const cellArea &cell, yw_arg129 *arg)
{
    if ( cell.PurposeType == cellArea::PT_POWERSTATION )
    {
        if ( cell.owner == yw->_userRobo->_owner )
        {
            if ( arg->unit )
            {
                if ( yw->_userRobo->_owner != arg->unit->_owner && yw->_timeStamp - yw->_msgTimestampPSUnderAtk > 5000 )
                {
                    yw->_msgTimestampPSUnderAtk = yw->_timeStamp;

                    yw_arg159 arg159;
                    arg159.unit = nullptr;
                    arg159.Priority = 77;
                    arg159.MsgID = 33;

                    yw->ypaworld_func159(&arg159);
                }
            }
        }
    }
}

void NC_STACK_ypaworld::ApplyBuildingHealthChange(cellArea *cell, int bldX, int bldY,
                                                   int targetHealth, yw_arg129 *arg)
{
    if ( !cell || !arg )
        return;

    targetHealth = std::max(0, std::min(targetHealth, 255));
    int currentHealth = cell->buildings_health.At(bldX, bldY);
    int currentModel = _buildHealthModelId[currentHealth];
    int targetModel = _buildHealthModelId[targetHealth];

    if ( currentModel > targetModel )
    {
        while ( currentModel > targetModel )
        {
            sub_44FD6C(this, *cell, bldX, bldY);
            --currentModel;
        }
    }
    else if ( currentModel < targetModel )
    {
        while ( currentModel < targetModel )
        {
            sub_44FD6C(this, *cell, bldX, bldY);
            ++currentModel;
        }
    }

    cell->buildings_health.At(bldX, bldY) = targetHealth;
    if ( currentHealth > 0 && targetHealth == 0 )
        ClearBuildingImpactFX(cell->CellId, bldX + 3 * bldY);
    ypaworld_func129__sub0(this, *cell, arg);
    CellCheckHealth(cell, arg->OwnerID, arg->unit);

    if ( cell->PurposeType == cellArea::PT_TECHUPGRADE )
    {
        if ( _userRobo && _userRobo->_owner == cell->owner )
        {
            if ( _isNetGame )
                sub_47C29C(this, cell, cell->PurposeIndex);
            else
            {
                yw_ActivateWunderstein(cell, cell->PurposeIndex);
                if ( IsPlasmaCurrencyEnabled() && _userRobo->_owner == WorkshopResistanceOwner )
                    WorkshopCollectOwned();
            }

            HistoryEventAdd(World::History::Upgrade(cell->CellId.x, cell->CellId.y,
                                                    cell->owner, _techUpgrades[_upgradeId].Type,
                                                    _upgradeVehicleId, _upgradeWeaponId,
                                                    _upgradeBuildId, _upgradeAbilityId));
        }
    }
    else if ( cell->PurposeType == cellArea::PT_TECHDEACTIVE && _isNetGame )
    {
        int totalHealth = 0;
        for (auto health : cell->buildings_health)
            totalHealth += health;

        if ( !totalHealth )
            ypaworld_func129__sub1(this, cell, cell->PurposeIndex);
    }
}

vec3d cellArea::GetBuildingSlotCenter(int x, int y) const
{
    vec3d pos = World::SectorIDToCenterPos3(CellId);
    pos.y = height;
    if ( SectorType != 1 )
    {
        pos.x += (x - 1) * 300.0;
        pos.z += (y - 1) * 300.0;
    }
    return pos;
}

void NC_STACK_ypaworld::ApplyBuildingEnergyDamage(cellArea &cell, int bldX, int bldY, yw_arg129 *arg)
{
    const int shield = _legoArray[GetLegoBld(&cell, bldX, bldY)].Shield;
    const int64_t damage = int64_t(arg->field_10) * (100 - shield) / 40000;
    const int64_t health = cell.buildings_health.At(bldX, bldY);
    const int targetHealth = std::clamp<int64_t>(health - damage, 0, 255);
    ApplyBuildingHealthChange(&cell, bldX, bldY, targetHealth, arg);
}

void NC_STACK_ypaworld::ApplyBuildingContinuousEnergyDamage(cellArea &cell, int bldX, int bldY,
                                                            double rawDamage, double *remainder,
                                                            yw_arg129 *arg)
{
    if ( !remainder || !arg || !std::isfinite(rawDamage) || rawDamage <= 0.0 )
        return;
    const int health = cell.buildings_health.At(bldX, bldY);
    if ( health <= 0 )
        return;

    const int shield = std::clamp((int)_legoArray[GetLegoBld(&cell, bldX, bldY)].Shield, 0, 100);
    const int damage = ypabact_AccumulateContinuousDamage(
        remainder, rawDamage * (100 - shield) / 40000.0);
    if ( damage <= 0 )
        return;

    arg->OwnerID = World::OWNER_RECALC;
    const int targetHealth = std::clamp<int64_t>((int64_t)health - damage, 0, 255);
    ApplyBuildingHealthChange(&cell, bldX, bldY, targetHealth, arg);

    if ( _isNetGame && arg->unit )
    {
        uamessage_sectorEnergy seMsg{};
        seMsg.msgID = UAMSG_SECTORENERGY;
        seMsg.owner = arg->unit->_owner;
        seMsg.pos = arg->pos;
        const int divisor = std::max(1, 100 - shield);
        seMsg.energy = (int)(((int64_t)damage * 40000 + divisor - 1) / divisor);
        seMsg.sectOwner = cell.owner;
        seMsg.whoHit = arg->unit->_gid;
        NetBroadcastMessage(&seMsg, sizeof(seMsg), true);
    }
}

void NC_STACK_ypaworld::ypaworld_func129(yw_arg129 *arg)
{
    if ( arg->unit && IsSpectatorBact(arg->unit) )
        return;

    Common::Point sec = World::PositionToSectorID( arg->pos );
    cellArea &cell = _cells.At(sec);

    if ( cell.IsGamePlaySector() && cell.PurposeType != cellArea::PT_CONSTRUCTING )
    {
        int v8 = (int)(arg->pos.x / 150.0) % 8;

        int v10;

        if ( v8 < 3 )
            v10 = 1;
        else if ( v8 < 5)
            v10 = 2;
        else
            v10 = 3;

        v8 = (int)(-arg->pos.z / 150.0) % 8;

        int v14;

        if ( v8 < 3 )
            v14 = 1;
        else if ( v8 < 5)
            v14 = 2;
        else
            v14 = 3;

        if ( v10 && v14 )
        {
            int bldY;
            int bldX;

            if ( cell.SectorType == 1 )
            {
                bldY = 0;
                bldX = 0;
            }
            else
            {
                bldX = v10 - 1;
                bldY = 2 - (v14 - 1);
            }

            ApplyBuildingEnergyDamage(cell, bldX, bldY, arg);
        }
    }
}

size_t NC_STACK_ypaworld::GetSectorInfo(yw_130arg *arg)
{
    arg->CellId = World::PositionToSectorID( arg->pos_x, arg->pos_z );

    if ( !IsSector( arg->CellId ) )
    {
        ypa_log_out("YWM_GETSECTORINFO %d %d max: %d %d\n", arg->CellId.x, arg->CellId.y, _mapSize.x, _mapSize.y);
        ypa_log_out("YWM_GETSECTORINFO ausserhalb!!!\n");

        arg->pcell = nullptr;

        return 0;
    }

    arg->pcell = &_cells(arg->CellId);
    return 1;
}

void NC_STACK_ypaworld::ypaworld_func131(NC_STACK_ypabact *bact)
{
    _viewerBact = bact;

    setYW_userVehicle(bact);
}

void NC_STACK_ypaworld::ypaworld_func132(void *arg)
{
    dprintf("MAKE ME %s\n","ypaworld_func132");
}

void NC_STACK_ypaworld::ypaworld_func133(void *arg)
{
    dprintf("MAKE ME %s\n","ypaworld_func133");
}

void NC_STACK_ypaworld::ypaworld_func134(NC_STACK_ypabact *bact)
{
    newMaster_msg arg73;

    arg73.bact = nullptr;
    arg73.list = &_unitsList;

    bact->SetNewMaster(&arg73);
}

void NC_STACK_ypaworld::ypaworld_func135(void *arg)
{
    dprintf("MAKE ME %s\n","ypaworld_func135");
}

SDL_Color NC_STACK_ypaworld::GetColor(int colorID)
{
    return _iniColors.at(colorID);
}

SDL_Color NC_STACK_ypaworld::GetFactionBoxTextColor() const
{
    if ( _userRobo && _userRobo->_owner == World::OWNER_RESIST )
        return _iniColors[World::COLOR_TEXT_TOOLTIP];

    return GFX::Engine.Color(255, 255, 255);
}

cellArea *NC_STACK_ypaworld::GetSector(int32_t x, int32_t y)
{
    if (_cells.empty())
        return nullptr;

    if (x >= 0 && x < _mapSize.x
    &&  y >= 0 && y < _mapSize.y)
        return &_cells(x, y);
    return nullptr;
}

cellArea *NC_STACK_ypaworld::GetSector(const Common::Point &sec)
{
    return GetSector(sec.x, sec.y);
}

cellArea &NC_STACK_ypaworld::SectorAt(int32_t x, int32_t y)
{
    return _cells(x, y);
}

cellArea &NC_STACK_ypaworld::SectorAt(const Common::Point &sec)
{
    return _cells.At(sec);
}

cellArea &NC_STACK_ypaworld::SectorAt(size_t id)
{
    return _cells.At(id);
}

void NC_STACK_ypaworld::SetMapSize(const Common::Point &sz)
{
    _mapSize = sz;

    _mapLength = vec2d( _mapSize.x * World::CVSectorLength, _mapSize.y * World::CVSectorLength );

    _cells.Clear();
    _cells.Resize(sz);

    int32_t id = 0;
    for (int y = 0; y < sz.y; y++)
    {
        for (int x = 0; x < sz.x; x++)
        {
            cellArea &cell = _cells(x, y);
            cell.Id = id;
            cell.CellId = Common::Point(x, y);

            if (x == 0 || y == 0 || x == sz.x - 1 || y == sz.y - 1)
                cell.Flags |= cellArea::CF_BORDER;

            id++;
        }
    }

    _cellsVFCache.Clear();
    _cellsVFCache.Resize(sz.x, sz.y);

    _cellsHFCache.Clear();
    _cellsHFCache.Resize(sz.x, sz.y);

    _energyAccumMap.Clear();
    _energyAccumMap.Resize(sz);
}

bool NC_STACK_ypaworld::IsGamePlaySector(const Common::Point &sz) const
{
    return sz.x > 0 && sz.x < (_mapSize.x - 1) && sz.y > 0 && sz.y < (_mapSize.y - 1);
}

bool NC_STACK_ypaworld::IsSectorBorder(const Common::Point &sz, int border) const
{
    return sz.x < border || sz.x >= (_mapSize.x - border) || sz.y < border || sz.y >= (_mapSize.y - border);
}

bool NC_STACK_ypaworld::IsSector(const Common::Point &sz) const
{
    return sz.x >= 0 && sz.x < _mapSize.x  && sz.y >= 0 && sz.y < _mapSize.y;
}

Common::PlaneVector<cellArea> &NC_STACK_ypaworld::Sectors()
{
    return _cells;
}

int32_t NC_STACK_ypaworld::GetLegoBld(const cellArea *cell, int bldX, int bldY)
{
    TSubSectorDesc *ssec = _secTypeArray[ cell->type_id ].SubSectors.At(bldX, bldY);
    if (_workshopBenchmark && !ssec)
        return 0;
    int32_t hlth = cell->buildings_health.Get(bldX, bldY);
    return ssec->HPModels[ _buildHealthModelId[ hlth ] ];
}

TCellFillerCh::~TCellFillerCh()
{
    FreeVBO();
}

void TCellFillerCh::FreeVBO()
{
    for (GFX::TMesh &msh : Meshes)
        GFX::Engine.MeshFreeVBO( &msh );
}

void TCellFillerCh::MakeVBO()
{
    for (GFX::TMesh &msh : Meshes)
        GFX::Engine.MeshMakeVBO( &msh );
}
