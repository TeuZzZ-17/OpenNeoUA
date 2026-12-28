// Special Abilities: Host Station powers (cast, countdown, open effect, waves,
// close, AI use). Data from Scripts/Abilities.cfg, per-level enable from
// begin_enable / ability = <id>. Everything here is skipped while
// game.special_abilities = no and in network games.
#include <filesystem>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <string>
#include <vector>
#include "common/includes.h"
#include "game/yw_internal.h"
#include "game/yw.h"
#include "game/yparobo.h"
#include "game/ypabact_internal.h"
#include "system/inivals.h"
#include "game/yw_game_impl.h"
#include "game/yw_impl.h"

namespace
{
using World::SpecialAbilityMode;

constexpr int ENERGY_UNIT = 100;        // Genesis list shows Host Station energy / 100
constexpr int AI_THINK_MIN = 4000;
constexpr int AI_THINK_MAX = 7000;
constexpr int AI_FIRST_CAST_DELAY = 60000;
constexpr float AI_RESERVE = 0.35f;     // AI keeps this share of its energy after casting
constexpr int AI_MIN_SCORE = 6;
constexpr int CAPTURE_FLASH_MAX = 32;   // capture flashes kept per cast
constexpr int AI_BATTERY_DIVISOR = 4;  // player Host Station gets roboInf.Energy / 4 per battery (yw_game_level.cpp)

enum SoundSlot
{
    SLOT_CAST = 0,
    SLOT_OPEN,
    SLOT_LOOP,
    SLOT_CLOSE,
    SLOT_STRIKE_0,
    SLOT_STRIKE_1,
    SLOT_STRIKE_2,
    SLOT_COUNT
};

std::string DisplayName(const World::TSpecialAbilityProfile &ability)
{
    std::string name = ability.name.empty() ? fmt::sprintf("#%d", ability.id) : ability.name;
    std::replace(name.begin(), name.end(), '_', ' ');
    return name;
}

bool IsLiveUnit(const NC_STACK_ypabact *unit)
{
    return unit && unit->_status != BACT_STATUS_DEAD &&
           !(unit->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2));
}

NC_STACK_yparobo *FindOwnerRobo(NC_STACK_ypaworld *yw, int owner)
{
    return ypabact_FindSpawnAtDeathOwnerRobo(yw, (uint8_t)owner);
}

// Energy pool used to pay: the player's Host Station pays from the vehicle
// battery like the Genesis menu, an AI Host Station from its own energy.
int &EnergyPool(NC_STACK_ypaworld *yw, NC_STACK_yparobo *robo)
{
    if ( robo == yw->_userRobo )
        return robo->_roboEnergyLife;
    return robo->_energy;
}

// Player Host Stations have 1/4 the raw energy of an AI Host Station
// (yw_game_level.cpp), so scale AI energy to the same Genesis-cost units
// before checking whether the AI can afford an ability.
int AvailableEnergy(NC_STACK_ypaworld *yw, NC_STACK_yparobo *robo)
{
    if ( robo == yw->_userRobo )
        return robo->_roboEnergyLife;
    return robo->_energy / AI_BATTERY_DIVISOR;
}

void PlayPhaseFeedback(TSndCarrier &carrier, size_t slot, World::TVhclSound &snd, bool loop)
{
    if ( !snd.MainSample.Name.empty() )
        snd.LoadSamples();
    if ( !snd.MainSample.Sample && !snd.sndPrm.slot && !snd.sndPrm_shk.IsActive() )
        return;

    TSoundSource &sound = carrier.Sounds[slot];
    sound.PSample = snd.MainSample.Sample ? snd.MainSample.Sample->GetSampleData() : nullptr;
    sound.Volume = snd.volume;
    snd.ConfigureSoundSource(sound);
    sound.SetLoop(loop);
    sound.SetFragmented(false);

    sound.PPFx = snd.sndPrm.slot ? &snd.sndPrm : nullptr;
    sound.SetPFx(snd.sndPrm.slot != 0);
    sound.PShkFx = snd.sndPrm_shk.IsActive() ? &snd.sndPrm_shk : nullptr;
    sound.SetShk(snd.sndPrm_shk.IsActive());

    SFXEngine::SFXe.startSound(&carrier, slot);
}
}

bool NC_STACK_ypaworld::SpecialAbilitiesActive() const
{
    return !_isNetGame && System::IniConf::GameSpecialAbilities.Get<bool>();
}

const World::TSpecialAbilityProfile *NC_STACK_ypaworld::FindSpecialAbility(int32_t id) const
{
    auto it = _specialAbilityDefs.find(id);
    return it == _specialAbilityDefs.end() ? nullptr : &it->second;
}

std::vector<const World::TSpecialAbilityProfile *> NC_STACK_ypaworld::GetSpecialAbilitiesFor(int owner) const
{
    std::vector<const World::TSpecialAbilityProfile *> out;
    if ( !SpecialAbilitiesActive() )
        return out;

    for (const auto &entry : _specialAbilityDefs)
    {
        if ( entry.second.EnabledFor(owner) )
            out.push_back(&entry.second);
    }
    return out;
}

int32_t NC_STACK_ypaworld::GetSpecialAbilityCooldown(int owner, int32_t id) const
{
    if ( owner < 0 || owner >= 8 )
        return 0;
    auto it = _specialAbilityCooldowns[owner].find(id);
    return it == _specialAbilityCooldowns[owner].end() ? 0 : std::max(0, it->second);
}

int NC_STACK_ypaworld::GetSpecialAbilityEnergyCost(const World::TSpecialAbilityProfile &ability) const
{
    return ability.energy_cost * ENERGY_UNIT;
}

NC_STACK_ypaworld::SpecialAbilityCastError
NC_STACK_ypaworld::CanCastSpecialAbility(int owner, int32_t id, const vec3d &target)
{
    const World::TSpecialAbilityProfile *ability = FindSpecialAbility(id);
    if ( !SpecialAbilitiesActive() || !ability || !ability->EnabledFor(owner) )
        return ABILITY_CAST_UNAVAILABLE;

    NC_STACK_yparobo *robo = FindOwnerRobo(this, owner);
    if ( !robo )
        return ABILITY_CAST_UNAVAILABLE;

    const Common::Point cellId = World::PositionToSectorID(target);
    if ( !IsSector(cellId) || !IsGamePlaySector(cellId) )
        return ABILITY_CAST_OUTSIDE_MAP;

    if ( GetSpecialAbilityCooldown(owner, id) > 0 )
        return ABILITY_CAST_COOLDOWN;

    const int cost = GetSpecialAbilityEnergyCost(*ability);
    const bool free = robo == _userRobo && IsDebugHostStationCheatEnabled();
    if ( !free && AvailableEnergy(this, robo) < cost )
        return ABILITY_CAST_NO_ENERGY;

    // Only where the caster's radar sees: never into dark sectors.
    if ( !SectorAt(cellId).IsCanSee(owner) )
        return ABILITY_CAST_DARK_SECTOR;

    return ABILITY_CAST_OK;
}

namespace
{
vec3d AbilityGroundPoint(NC_STACK_ypaworld *world, const vec3d &target, SpecialAbilityMode mode)
{
    vec3d ground = target;
    ground.y = world->SectorAt(World::PositionToSectorID(target)).height;
    if ( mode != SpecialAbilityMode::Spawn )
    {
        ypaworld_arg136 ray{};
        ray.stPos = ground - vec3d::OY(4096);
        ray.vect = vec3d::OY(8192);
        world->ypaworld_func136(&ray);
        if ( ray.isect )
            ground.y = ray.isectPos.y;
    }
    return ground;
}
}

bool NC_STACK_ypaworld::CastSpecialAbility(int owner, int32_t id, const vec3d &target)
{
    if ( CanCastSpecialAbility(owner, id, target) != ABILITY_CAST_OK )
        return false;

    World::TSpecialAbilityProfile &ability = _specialAbilityDefs[id];
    if ( ability.debuff.valid )
        ability.debuff.tick_snd.LoadSamples();
    NC_STACK_yparobo *robo = FindOwnerRobo(this, owner);

    if ( !(robo == _userRobo && IsDebugHostStationCheatEnabled()) )
        EnergyPool(this, robo) -= GetSpecialAbilityEnergyCost(ability);
    _specialAbilityCooldowns[owner][id] = ability.cooldown;

    const vec3d ground = AbilityGroundPoint(this, target, ability.mode);

    _specialAbilityCasts.emplace_back();
    TSpecialAbilityCast &cast = _specialAbilityCasts.back();
    cast.abilityId = id;
    cast.owner = (uint8_t)owner;
    cast.serial = ++_specialAbilitySerial;
    cast.pos = ground;
    cast.phase = TSpecialAbilityCast::PHASE_COUNTDOWN;
    cast.timer = ability.countdown;
    cast.carrier.reset(new TSndCarrier());
    cast.carrier->Resize(SLOT_COUNT);
    cast.carrier->Position = ground;
    cast.carrier->Vector = vec3d(0.0, 0.0, 0.0);

    for (const World::TChainFXConfig &chain : ability.chain_fx)
    {
        if ( chain.trigger == World::TChainFXConfig::TRIGGER_ABILITY_CAST )
            for (int i = yw_RandomInRange(chain.count_min, chain.count_max); i > 0; --i)
                SpawnChainFX(chain, ground, mat3x3::Ident());
    }
    PlayPhaseFeedback(*cast.carrier, SLOT_CAST, ability.cast_snd, false);

    // The area stays drawn on the map (radar permitting) until the effect ends.
    AddArtilleryShellMarker(ground, ability.AreaRadius(), owner, 0xA0000000u | cast.serial,
                                ability.marker_path, false,
                                (int)((int64_t)(ability.countdown + ability.duration) * 1000 / 1024));

    // Top-left alert for every side, with the original Host Station voice.
    yw_arg159 msg;
    msg.unit = nullptr;
    msg.Priority = 94;
    msg.MsgID = 0;
    msg.txt = fmt::sprintf("%s: %s (%s)", Locale::Text::OpenUA(Locale::OUA_SPECIAL_ABILITY),
                           DisplayName(ability), yw_OwnerFactionName(owner));
    ypaworld_func159(&msg);
    _specialAbilityVoiceQueue.insert(_specialAbilityVoiceQueue.end(),
                                     ability.voice_cast.begin(), ability.voice_cast.end());

    if ( cast.timer <= 0 )
        cast.timer = 0;
    return true;
}

void NC_STACK_ypaworld::ClearSpecialAbilityRuntime()
{
    for (TSpecialAbilityCast &cast : _specialAbilityCasts)
    {
        if ( cast.carrier )
            SFXEngine::SFXe.StopCarrier(cast.carrier.get());
    }
    _specialAbilityCasts.clear();
    for (auto &cooldowns : _specialAbilityCooldowns)
        cooldowns.clear();
    _specialAbilityAiThink.fill(0);
    _specialAbilityArmed = 0;
    _specialAbilityTargetState = -1;
    _specialAbilityVoiceQueue.clear();
}

namespace
{
void TriggerFX(NC_STACK_ypaworld *yw, const World::TSpecialAbilityProfile &ability,
               World::TChainFXConfig::Trigger trigger, const vec3d &pos)
{
    for (const World::TChainFXConfig &chain : ability.chain_fx)
    {
        if ( chain.trigger == trigger )
            for (int i = yw_RandomInRange(chain.count_min, chain.count_max); i > 0; --i)
                yw->SpawnChainFX(chain, pos, mat3x3::Ident());
    }
}

int CountLive(NC_STACK_ypaworld *yw, std::vector<int32_t> &gids)
{
    gids.erase(std::remove_if(gids.begin(), gids.end(), [yw](int32_t gid)
    {
        return !IsLiveUnit(yw->FindLiveBactByGid(gid));
    }), gids.end());
    return (int)gids.size();
}

int WaveCount(const World::TSpecialAbilityProfile &ability)
{
    const bool laser = ability.mode == SpecialAbilityMode::LaserStorm;
    const bool raid = ability.mode == SpecialAbilityMode::AirRaid || ability.mode == SpecialAbilityMode::ScrapRain;
    const int limit = raid ? 16 : laser ? 32 : 64;
    if (ability.count_max < 0)
        return laser || raid ? 1 : 0;
    return yw_RandomInRange(std::clamp(ability.count_min, 0, limit),
                           std::clamp(ability.count_max, 0, limit));
}

void PlayPulseFeedback(NC_STACK_ypaworld::TSpecialAbilityCast &cast, World::TSpecialAbilityProfile &ability)
{
    const size_t slot = SLOT_STRIKE_0 + (cast.nextStrikeSoundSlot++ % 3);
    PlayPhaseFeedback(*cast.carrier, slot, ability.pulse_snd, false);
}

int ScaleDamage(int energy, double scale)
{
    return std::lround(std::min(energy * scale, double(std::numeric_limits<int>::max())));
}

void ApplyAbilityUnitHit(NC_STACK_yparobo *robo, NC_STACK_ypabact *unit,
                         World::TSpecialAbilityProfile &ability, double falloff)
{
    if ( unit->_owner == robo->_owner )
    {
        if ( ability.buff.valid && ypabact_CanUseGameplayStatusMechanics(unit) )
            unit->ApplyBuff(ability.buff);
        return;
    }

    if (ability.energy > 0 && !(ability.energy_per_second > 0.0f))
    {
        const double hostMult = unit->_bact_type == BACT_TYPES_ROBO ? ability.host_damage_mult : 1.0;
        const int damage = ScaleDamage(ability.energy, falloff * hostMult);
        if (damage > 0)
            ypabact_ApplyConfiguredDamage(robo, unit, damage);
    }
    if (ability.debuff.valid && IsLiveUnit(unit))
        unit->ApplyDebuff(ability.debuff, robo);
}

void DamageAbilityBuildings(NC_STACK_ypaworld *yw, NC_STACK_yparobo *robo,
                            const World::TSpecialAbilityProfile &ability,
                            const vec3d &impact, float radius, const vec3d &target,
                            bool contact = false)
{
    const int rawEnergy = ability.energy_building;
    const int energy = robo->GetEffectiveOutgoingEnergy(rawEnergy);
    // TEMP-DIAG sancta_crux: remove once the building damage is confirmed in game.
    if (ability.mode == SpecialAbilityMode::SanctaCrux)
    {
        const Common::Point under = World::PositionToSectorID(impact);
        ypa_log_out("SC-DIAG tick raw=%d energy=%d radius=%.0f caster=%d impact=%.0f,%.0f,%.0f\n",
                    rawEnergy, energy, radius, int(robo->_owner), impact.x, impact.y, impact.z);
        if (yw->IsSector(under))
        {
            cellArea &cell = yw->SectorAt(under.x, under.y);
            ypa_log_out("SC-DIAG under sec=%d,%d owner=%d secType=%d purpose=%d gameplay=%d hp0=%d\n",
                        under.x, under.y, int(cell.owner), int(cell.SectorType), int(cell.PurposeType),
                        int(cell.IsGamePlaySector()), int(cell.buildings_health.At(0, 0)));
        }
    }
    if (energy <= 0)
        return;

    // Sancta Crux is a column from its emitter to the ground: a building under it is
    // touched whatever its height, and the impact point may be on a tall roof.
    const bool column = ability.mode == SpecialAbilityMode::SanctaCrux;
    const Common::Point center = World::PositionToSectorID(impact);
    const int span = std::min<double>(std::ceil(radius / World::CVSectorLength) + 1,
                                     std::max(yw->_mapSize.x, yw->_mapSize.y));
    for (int sy = std::max(0, center.y - span); sy <= std::min(yw->_mapSize.y - 1, center.y + span); ++sy)
        for (int sx = std::max(0, center.x - span); sx <= std::min(yw->_mapSize.x - 1, center.x + span); ++sx)
        {
            cellArea &cell = yw->SectorAt(sx, sy);
            if (!cell.IsGamePlaySector() || cell.owner == robo->_owner ||
                cell.PurposeType == cellArea::PT_CONSTRUCTING)
                continue;
            const int slots = cell.SectorType == 1 ? 1 : 3;
            // Half side of the footprint of one building tile. A compact building
            // fills its whole sector, which only matters to something that touches it.
            const double half = (contact || column) && cell.SectorType == 1 ? World::CVSectorLength * 0.5 : 150.0;
            for (int by = 0; by < slots; ++by)
                for (int bx = 0; bx < slots; ++bx)
                {
                    if (cell.buildings_health.At(bx, by) <= 0)
                        continue;
                    const vec3d pos = cell.GetBuildingSlotCenter(bx, by);
                    const double dx = std::max(0.0, std::abs(pos.x - impact.x) - half);
                    const double dz = std::max(0.0, std::abs(pos.z - impact.z) - half);
                    // The building the missile stopped on takes the hit whatever its height.
                    const bool touched = contact && dx <= 0.0 && dz <= 0.0;
                    // Height counts in full around the impact; the touched building takes it flat.
                    const double dy = column || touched ? 0.0 : pos.y - impact.y;
                    const double dist = std::hypot(dx, dy, dz);
                    if (dist > radius)
                        continue;

                    if (hypotf(std::max(0.0, std::abs(pos.x - target.x) - half),
                               std::max(0.0, std::abs(pos.z - target.z) - half)) > ability.AreaRadius())
                        continue;

                    yw_arg129 damage{};
                    damage.pos = pos;
                    damage.field_10 = ScaleDamage(energy, 1.0 - 0.55 * dist / radius);
                    damage.OwnerID = World::OWNER_NOCHANGE;
                    damage.unit = robo;
                    const int diagBefore = cell.buildings_health.At(bx, by);
                    const int diagShield = column ? int(yw->_legoArray[yw->GetLegoBld(&cell, bx, by)].Shield) : 0;
                    yw->ApplyBuildingEnergyDamage(cell, bx, by, &damage);
                    if (column) // TEMP-DIAG sancta_crux
                        ypa_log_out("SC-DIAG hit sec=%d,%d slot=%d,%d owner=%d shield=%d dist=%.0f dmg=%d hp %d->%d\n",
                                    sx, sy, bx, by, int(cell.owner), diagShield, dist, damage.field_10,
                                    diagBefore, int(cell.buildings_health.At(bx, by)));
                }
        }
}

void StampAbilityImpact(NC_STACK_ypaworld *yw, const World::TSpecialAbilityProfile &ability,
                        const ypaworld_arg136 &ray, bool onTerrain = false)
{
    const bool always = ability.mode != SpecialAbilityMode::ElectricStorm;
    if (ability.ground_decal_enable && (always || rand() % 100 < 40))
        yw->SpawnGroundDecal(ability.ground_decal, ray, onTerrain);
    if (ability.crater.defined && !ability.crater.invalid && (always || rand() % 100 < 30))
        yw->SpawnTerrainCrater(ability.crater, ray, onTerrain);
}

// One wave: its own squad under the caster's Host Station, sent to the target.
bool IsUsableVehicle(const std::vector<World::TVhclProto> &protos, int16_t id)
{
    return id > 0 && (size_t)id < protos.size() && protos[id].model_id != BACT_TYPES_NOPE;
}

void SpawnWave(NC_STACK_ypaworld *yw, NC_STACK_yparobo *robo,
               const World::TSpecialAbilityProfile &ability,
               NC_STACK_ypaworld::TSpecialAbilityCast &cast)
{
    const std::vector<World::TVhclProto> &protos = yw->GetVhclProtos();
    std::vector<int> candidates;
    if ( ability.spawn_all_vehicles )
    {
        for (size_t id = 1; id < protos.size() && id <= std::numeric_limits<int16_t>::max(); ++id)
        {
            const auto &proto = protos[id];
            switch ( proto.model_id )
            {
            case BACT_TYPES_BACT:
            case BACT_TYPES_TANK:
            case BACT_TYPES_FLYER:
            case BACT_TYPES_UFO:
            case BACT_TYPES_CAR:
                if ( proto.Index >= 0 && proto.energy > 0 )
                    candidates.push_back(static_cast<int>(id));
                break;
            }
        }
    }
    else
    {
        for (int16_t id : ability.spawn_vehicles)
            if ( IsUsableVehicle(protos, id) )
                candidates.push_back(id);
    }
    if ( candidates.empty() )
        return;

    int count = WaveCount(ability);
    if ( ability.spawn_total > 0 )
        count = std::min(count, ability.spawn_total - cast.spawned);
    if ( ability.spawn_max_active > 0 )
        count = std::min(count, ability.spawn_max_active - CountLive(yw, cast.unitGids));
    if ( count <= 0 )
        return;

    NC_STACK_ypabact *leader = nullptr;
    if ( ability.spawn_all_vehicles )
        for (const int32_t gid : cast.unitGids)
        {
            auto *unit = yw->FindLiveBactByGid(gid);
            if ( IsLiveUnit(unit) && unit->_owner == cast.owner && unit->_parent == robo )
            {
                leader = unit;
                break;
            }
        }
    const int commandId = leader ? leader->_commandID : dword_5B1128;
    const bool vortex = ability.mode == SpecialAbilityMode::SporeVortex && ability.spawn_instant;
    const float waveAngle = vortex ? ((float)rand() / (float)RAND_MAX) * 2.0f * C_PI : 0.0f;

    for (int i = 0; i < count; i++)
    {
        vec3d pos = ability.EmitterPosition(cast.pos);
        const float angle = waveAngle + (2.0f * C_PI * i) / count;
        if ( vortex )
        {
            // Stagger the slots so an entire wave can leave the throat at once.
            const float ring = ability.spawn_random_pos * (i % 2 == 0 ? 1.0f : 0.62f);
            pos.x += cosf(angle) * ring;
            pos.z += sinf(angle) * ring;
            pos.y += i % 2 == 0 ? -18.0f : 18.0f;
        }
        else if ( ability.spawn_random_pos > 0.0f )
        {
            const float angle = ((float)rand() / (float)RAND_MAX) * (2.0f * C_PI);
            const float dist = sqrtf((float)rand() / (float)RAND_MAX) * ability.spawn_random_pos;
            pos.x += cosf(angle) * dist;
            pos.z += sinf(angle) * dist;
        }

        const float distance = hypotf(pos.x - cast.pos.x, pos.z - cast.pos.z);
        if (distance > ability.AreaRadius())
        {
            const float scale = ability.AreaRadius() / distance;
            pos.x = cast.pos.x + (pos.x - cast.pos.x) * scale;
            pos.z = cast.pos.z + (pos.z - cast.pos.z) * scale;
        }

        yw_130arg sect;
        sect.pos_x = pos.x;
        sect.pos_z = pos.z;
        if ( !yw->GetSectorInfo(&sect) || !sect.pcell || !sect.pcell->IsGamePlaySector() )
        {
            if ( !ability.spawn_all_vehicles )
                continue;
            pos = ability.EmitterPosition(cast.pos);
        }

        ypaworld_arg146 arg146;
        arg146.vehicle_id = candidates[rand() % candidates.size()];
        if ( ability.spawn_all_vehicles )
        {
            const int type = protos[arg146.vehicle_id].model_id;
            const float ground = static_cast<float>(yw->GetBareTerrainHeight(pos.x, pos.z, cast.pos.y));
            const float height = ability.EmitterHeight();
            const bool aerial = type == BACT_TYPES_BACT || type == BACT_TYPES_FLYER || type == BACT_TYPES_UFO;
            if ( aerial && height > 0.0f && ability.faction == 5 )
            {
                const int total = std::max(1, ability.spawn_total);
                const float fraction = (static_cast<float>(cast.spawned % total) + 0.5f) / static_cast<float>(total);
                const float altitude = std::min(height, std::max(50.0f, fraction * height));
                pos.y = ground - altitude;
            }
            else
            {
                const float altitude = (type == BACT_TYPES_FLYER || type == BACT_TYPES_UFO)
                    ? std::max(100.0f, height) : 0.0f;
                pos.y = ground - altitude;
            }
        }
        arg146.pos = pos;
        NC_STACK_ypabact *unit = yw->ypaworld_func146(&arg146);
        if ( !unit )
            continue;

        unit->_owner = cast.owner;
        yw->ApplyWorkshopUpgrades(unit);
        unit->_host_station = robo;
        unit->setBACT_bactCollisions(robo->getBACT_bactCollisions());
        unit->setBACT_aggression(unit->_bact_type == BACT_TYPES_UFO ? 25 : 60);
        unit->_commandID = commandId;

        if ( vortex && unit->_bact_type == BACT_TYPES_FLYER )
        {
            const float heading = angle + 0.32f;
            const float pitch = -0.42f;
            unit->_rotation = (mat3x3::RotateY(C_PI * 0.5f - heading) * mat3x3::RotateX(pitch)).Transpose();
            unit->_fly_dir = unit->_rotation.AxisZ();
            unit->_fly_dir_length = 32.0f;
        }

        setTarget_msg order;
        order.tgt_type = BACT_TGT_TYPE_CELL;
        order.priority = 0;
        order.tgt_pos = cast.pos;
        unit->SetTarget(&order);

        if ( !ability.spawn_instant )
        {
            setState_msg state;
            state.setFlags = 0;
            state.unsetFlags = 0;
            state.newStatus = BACT_STATUS_CREATE;
            unit->SetState(&state);
            unit->_scale_time = unit->GetCreationTime(unit->_energy_max * 0.2);
        }

        if ( !leader )
        {
            leader = unit;
            robo->AddSubject(leader);
        }
        else
            leader->AddSubject(unit);

        yw->HistoryAktCreate(unit);
        cast.unitGids.push_back(unit->_gid);
        cast.spawned++;
        if ( ability.spawn_all_vehicles )
            TriggerFX(yw, ability, World::TChainFXConfig::TRIGGER_ABILITY_PULSE, pos);
        yw->DebugAddBlastRing(pos, 24.0f, 90, 255, 115);
    }

    if ( leader && commandId == dword_5B1128 )
        dword_5B1128++;
}

bool CanHijack(NC_STACK_ypabact *unit, NC_STACK_yparobo *robo)
{
    return ypabact_CanUseGameplayStatusMechanics(unit) &&
           ypabact_CanBeMindcontrolled(unit, robo);
}

void ApplyAbilityAreaHit(NC_STACK_ypaworld *yw, NC_STACK_yparobo *robo,
                         World::TSpecialAbilityProfile &ability,
                         NC_STACK_ypaworld::TSpecialAbilityCast &cast,
                         const vec3d &hitPos, float blastR)
{
    const bool hijack = ability.mode == SpecialAbilityMode::SignalHijack;
    // These modes reach everything between the emitter and the ground.
    const bool column = hijack || ability.mode == SpecialAbilityMode::SanctaCrux;
    const float emitterY = ability.EmitterPosition(cast.pos).y;
    if ( ability.energy > 0 || ability.debuff.valid || ability.buff.valid )
    {
        std::vector<NC_STACK_ypabact *> victims;
        std::vector<NC_STACK_ypabact *> captured;
        NC_STACK_ypabact *leader = nullptr;
        float leaderDistance = std::numeric_limits<float>::max();
        const Common::Point impactCell = World::PositionToSectorID(hitPos);
        const int blastSpan = std::max(1, (int)std::ceil(blastR / World::CVSectorLength));
        const int bx0 = std::max(0, impactCell.x - blastSpan);
        const int bx1 = std::min(yw->_mapSize.x - 1, impactCell.x + blastSpan);
        const int by0 = std::max(0, impactCell.y - blastSpan);
        const int by1 = std::min(yw->_mapSize.y - 1, impactCell.y + blastSpan);

        for (int sy = by0; sy <= by1; ++sy)
        {
            for (int sx = bx0; sx <= bx1; ++sx)
            {
                for (NC_STACK_ypabact *u : yw->SectorAt(sx, sy).unitsList)
                    victims.push_back(u);
            }
        }

        for (NC_STACK_ypabact *u : victims)
        {
            if ( !IsLiveUnit(u) || u->_owner == 0 ||
                 (u->_owner == cast.owner && !ability.buff.valid) ||
                 u->_bact_type == BACT_TYPES_MISSLE )
                continue;

            if ( hypotf(u->_position.x - cast.pos.x, u->_position.z - cast.pos.z) > ability.AreaRadius() )
                continue;
            auto delta = u->_position - hitPos;
            if ( hijack && u->_owner != cast.owner && !CanHijack(u, robo) )
                continue;
            if ( column )
            {
                if ( u->_position.y < emitterY )
                    continue;
                delta.y = 0;
            }
            const float dist = delta.length();
            if ( dist <= blastR )
            {
                const bool enemy = u->_owner != cast.owner;
                ApplyAbilityUnitHit(robo, u, ability, 1.0 - 0.55 * dist / blastR);
                if ( hijack && enemy && u->_owner == cast.owner )
                {
                    captured.push_back(u);
                    if ( dist < leaderDistance )
                    {
                        leader = u;
                        leaderDistance = dist;
                    }
                    if ( cast.captureFlashes.size() < CAPTURE_FLASH_MAX )
                        cast.captureFlashes.push_back({u->_position, 0});
                }
            }
        }

        for (NC_STACK_ypabact *unit : captured)
        {
            if ( unit == leader )
                continue;
            unit->_commandID = leader->_commandID;
            leader->AddSubject(unit);
        }
    }
}

void ApplyAbilityContinuousDamage(NC_STACK_ypaworld *yw, NC_STACK_yparobo *robo,
                                   World::TSpecialAbilityProfile &ability,
                                   NC_STACK_ypaworld::TSpecialAbilityCast &cast)
{
    if ( !yw || !robo || !(ability.energy_per_second > 0.0f) || !(yw->_frameTime > 0) )
        return;

    const float zoneR = ability.AreaRadius();
    const Common::Point centerCell = World::PositionToSectorID(cast.pos);
    const int zoneSpan = (int)std::ceil(zoneR / World::CVSectorLength) + 1;
    const int zx0 = std::max(0, centerCell.x - zoneSpan);
    const int zx1 = std::min(yw->_mapSize.x - 1, centerCell.x + zoneSpan);
    const int zy0 = std::max(0, centerCell.y - zoneSpan);
    const int zy1 = std::min(yw->_mapSize.y - 1, centerCell.y + zoneSpan);
    const float zoneR2 = zoneR * zoneR;

    // Copy first: a killed unit leaves its sector and may spawn others while we iterate.
    std::vector<NC_STACK_ypabact *> victims;
    for (int sy = zy0; sy <= zy1; ++sy)
    {
        for (int sx = zx0; sx <= zx1; ++sx)
        {
            for (NC_STACK_ypabact *unit : yw->SectorAt(sx, sy).unitsList)
            {
                if ( !unit || !IsLiveUnit(unit) || unit->_owner == cast.owner ||
                     unit->_owner == 0 || unit->_bact_type == BACT_TYPES_MISSLE )
                    continue;

                const float dx = unit->_position.x - cast.pos.x;
                const float dz = unit->_position.z - cast.pos.z;
                if ( dx * dx + dz * dz > zoneR2 )
                    continue;

                victims.push_back(unit);
            }
        }
    }

    for (NC_STACK_ypabact *unit : victims)
    {
        // An earlier death in this frame may already have taken this unit down.
        if ( !IsLiveUnit(unit) )
            continue;
        const double hostMult = unit->_bact_type == BACT_TYPES_ROBO ? ability.host_damage_mult : 1.0;
        const double rawDamage = (double)ability.energy_per_second * (double)yw->_frameTime / 1000.0 * hostMult;
        if ( ypabact_IsConfiguredAreaEffectTarget(robo, unit) && unit->EnergyFlowDamageReaches() )
            unit->MarkEnergyLoss(unit->CalcShieldedActionEnergyCost((float)(ability.energy_per_second * hostMult)));
        ypabact_ApplyConfiguredContinuousDamage(robo, unit, rawDamage,
                                                &cast.continuousDamageRemainders[unit]);
    }

    for (auto it = cast.continuousDamageRemainders.begin(); it != cast.continuousDamageRemainders.end(); )
    {
        if ( std::find(victims.begin(), victims.end(), it->first) == victims.end() )
            it = cast.continuousDamageRemainders.erase(it);
        else
            ++it;
    }
}

vec3d RandomAreaPoint(const vec3d &center, float radius)
{
    const float angle = ((float)rand() / (float)RAND_MAX) * 2.0f * C_PI;
    const float dist = sqrtf((float)rand() / (float)RAND_MAX) * radius;
    return center + vec3d(cosf(angle) * dist, 0.0f, sinf(angle) * dist);
}

ypaworld_arg136 TraceAbilityGround(NC_STACK_ypaworld *yw, const NC_STACK_ypaworld::TSpecialAbilityCast &cast,
                                   const vec3d &from)
{
    ypaworld_arg136 ray{};
    ray.stPos = from;
    ray.vect = vec3d::OY(cast.pos.y + 1200.0f - from.y);
    yw->ypaworld_func136(&ray);
    return ray;
}

// One burn tick of the Sancta Crux beam over the whole target area.
void BurnBeamArea(NC_STACK_ypaworld *yw, NC_STACK_yparobo *robo,
                  World::TSpecialAbilityProfile &ability,
                  NC_STACK_ypaworld::TSpecialAbilityCast &cast)
{
    const float radius = ability.AreaRadius();
    ApplyAbilityAreaHit(yw, robo, ability, cast, cast.pos, radius);
    DamageAbilityBuildings(yw, robo, ability, cast.pos, radius, cast.pos);

    // Every pulse digs. The first one hits the centre and leaves the single mark,
    // the others churn the ground around it: craters stacked on one spot stop
    // getting deeper at the depth cap after a couple of hits. Mark and pits belong
    // to the terrain, also where the ray meets a building on the way down.
    const bool first = cast.lastSpawnWave < 0;
    vec3d spot = cast.pos;
    if ( !first )
    {
        const double angle = (rand() % 360) * 3.14159265358979 / 180.0;
        const double reach = radius * 0.6 * std::sqrt((rand() % 1001) / 1000.0);
        spot.x += std::cos(angle) * reach;
        spot.z += std::sin(angle) * reach;
    }
    const ypaworld_arg136 ray = TraceAbilityGround(yw, cast, ability.EmitterPosition(spot));
    if ( ray.isect )
    {
        if ( first )
            StampAbilityImpact(yw, ability, ray, true);
        else if ( ability.crater.defined && !ability.crater.invalid )
            yw->SpawnTerrainCrater(ability.crater, ray, true);
    }

    yw->DebugAddBlastRing(cast.pos, radius, 255, 225, 45);
    yw->AddFlashLight(cast.pos - vec3d::OY(26.0f), radius * 1.4f, 0.50f, 0.39f, 0.17f, 420);
    PlayPulseFeedback(cast, ability);
}

// Everything one storm strike, wreck or missile does where it lands.
void LandStrike(NC_STACK_ypaworld *yw, NC_STACK_yparobo *robo, World::TSpecialAbilityProfile &ability,
                NC_STACK_ypaworld::TSpecialAbilityCast &cast, const vec3d &hitPos,
                bool airHit, const ypaworld_arg136 &ray, bool contact = false)
{
    const float blastR = ability.BlastRadius();
    ApplyAbilityAreaHit(yw, robo, ability, cast, hitPos, blastR);
    if ( !airHit )
        DamageAbilityBuildings(yw, robo, ability, hitPos, blastR, cast.pos, contact);
    const bool cold = ability.mode != SpecialAbilityMode::LaserStorm;
    yw->DebugAddBlastRing(hitPos, blastR, cold ? 65 : 255, cold ? 190 : 75, cold ? 255 : 45);
    if ( ray.isect && !airHit )
        StampAbilityImpact(yw, ability, ray);
}

// A wreck reaches its target: its own explosion, then the damage of the ability.
// Without a Host Station only the explosion is left.
void LandWreck(NC_STACK_ypaworld *yw, NC_STACK_yparobo *robo, World::TSpecialAbilityProfile &ability,
               NC_STACK_ypaworld::TSpecialAbilityCast &cast,
               const NC_STACK_ypaworld::TSpecialAbilityCast::TLaserStrike &strike)
{
    // A building may have fallen while the wreck was falling.
    const ypaworld_arg136 ray = TraceAbilityGround(yw, cast, strike.end - vec3d::OY(60.0f));
    const vec3d hitPos = !strike.airHit && ray.isect ? ray.isectPos : strike.end;

    const World::TVhclProto &wreck = yw->GetVhclProtos()[strike.vehicle];
    yw->SpawnTransientVisual(wreck.vp_megadeth, wreck.visual_3ds.megadeth, wreck.visual_base.megadeth,
                             hitPos, mat3x3::Ident(), 0);
    if ( cast.scrapImpacts.size() >= 64 )
        cast.scrapImpacts.erase(cast.scrapImpacts.begin());
    cast.scrapImpacts.push_back({hitPos, 0, 900, ability.BlastRadius(), (uint32_t)rand()});
    yw->AddFlashLight(hitPos - vec3d::OY(26.0f), 420.0f, 1.0f, 0.62f, 0.30f, 300);
    PlayPulseFeedback(cast, ability);
    if ( robo )
        LandStrike(yw, robo, ability, cast, hitPos, strike.airHit, ray);
}

// A craft fires its own weapon for real, so the missile meets roofs, slopes and units
// on its way. The weapon only flies and explodes: what gets hurt is the ability's business.
void LaunchAbilityMissile(NC_STACK_ypaworld *yw, NC_STACK_yparobo *robo,
                          const NC_STACK_ypaworld::TSpecialAbilityCast &cast, int weaponId,
                          const NC_STACK_ypaworld::TAbilityCraftPose &craft,
                          const vec3d &target, NC_STACK_ypabact *targetUnit)
{
    const World::TWeapProto *weapon = yw->FindWeaponProto(weaponId);
    if ( !weapon )
        return;

    ypaworld_arg146 spawn{};
    spawn.vehicle_id = weaponId;
    spawn.pos = craft.pos;
    NC_STACK_ypamissile *missile = yw->ypaworld_func147(&spawn);
    if ( !missile )
        return;

    vec3d dir = target - craft.pos;
    const float range = dir.length();
    dir = range > 1.0f ? dir / range : vec3d(craft.rot.AxisZ());

    missile->ConfigureSpawnedProjectileBase(robo, robo, cast.owner, dir);
    missile->_fly_dir_length = weapon->start_speed;
    if ( !(weapon->_weaponFlags & 0x12) )
        missile->_fly_dir_length *= 0.2;
    missile->_rotation.SetZ(dir);
    missile->_rotation.SetX(craft.rot.AxisX());
    missile->_rotation.SetY(missile->_rotation.AxisZ() * missile->_rotation.AxisX());
    missile->StartWeaponTracer();
    missile->_kidRef.Detach();
    missile->_parent = nullptr;
    robo->_missiles_list.push_back(missile);

    const int type = missile->GetMissileType();
    if ( type == NC_STACK_ypamissile::MISL_DIRECT )
    {
        missile->_primTtype = BACT_TGT_TYPE_DRCT;
        missile->_target_dir = dir;
    }
    else if ( type == NC_STACK_ypamissile::MISL_TARGETED )
    {
        setTarget_msg aim{};
        aim.priority = 0;
        if ( targetUnit )
        {
            aim.tgt_type = BACT_TGT_TYPE_UNIT;
            aim.tgt.pbact = targetUnit;
        }
        else
        {
            aim.tgt_type = BACT_TGT_TYPE_CELL;
            aim.tgt_pos = target;
        }
        missile->SetTarget(&aim);
    }

    missile->_abilityStrikeSerial = cast.serial;
    missile->_abilityStrikeFrom = craft.pos;
    // No wobble: the model stays on the line of the trail drawn behind it.
    missile->_chaos_factor = 0.0f;
    missile->_chaos_radius = 0.0f;
    // The ability stamps its own decal where the missile lands.
    missile->_chainFX.erase(std::remove_if(missile->_chainFX.begin(), missile->_chainFX.end(),
                                           [](const World::TChainFXConfig &fx)
                                           { return fx.mode == World::TChainFXConfig::MODE_GROUND_DECAL; }),
                            missile->_chainFX.end());
    missile->_energy = 0;
    missile->SetBlast(0.0f, 0, 0);
    // Long enough to reach the ground from the patrol height.
    missile->SetLifeTime(std::max(missile->GetLifeTime(), 8000));
    SFXEngine::SFXe.startSound(&missile->_soundcarrier, 1);
}

void SpawnStormVolley(NC_STACK_ypaworld *yw, NC_STACK_yparobo *robo,
                           World::TSpecialAbilityProfile &ability,
                           NC_STACK_ypaworld::TSpecialAbilityCast &cast)
{
    const int count = WaveCount(ability);
    if (count == 0)
        return;

    const float zoneR = ability.AreaRadius();
    const float blastR = ability.BlastRadius();
    const bool electric = ability.mode == SpecialAbilityMode::ElectricStorm;
    const bool raid = ability.mode == SpecialAbilityMode::AirRaid;
    const float skyH = ability.EmitterHeight();
    const int craftCount = raid ? yw->GetAbilityCraftCount(ability) : 0;
    if ( raid && craftCount == 0 )
        return;
    const bool scrap = ability.mode == SpecialAbilityMode::ScrapRain;
    const std::vector<int16_t> wrecks = scrap ? yw->GetAbilityWrecks(ability) : std::vector<int16_t>();
    if ( scrap && wrecks.empty() )
        return;

    std::vector<NC_STACK_ypabact *> hostiles;
    const Common::Point centerCell = World::PositionToSectorID(cast.pos);
    const int zoneSpan = (int)std::ceil(zoneR / World::CVSectorLength) + 1;
    const int zx0 = std::max(0, centerCell.x - zoneSpan);
    const int zx1 = std::min(yw->_mapSize.x - 1, centerCell.x + zoneSpan);
    const int zy0 = std::max(0, centerCell.y - zoneSpan);
    const int zy1 = std::min(yw->_mapSize.y - 1, centerCell.y + zoneSpan);
    for (int sy = zy0; sy <= zy1; ++sy)
    {
        for (int sx = zx0; sx <= zx1; ++sx)
        {
            for (NC_STACK_ypabact *u : yw->SectorAt(sx, sy).unitsList)
            {
                if ( !IsLiveUnit(u) || u->_owner == cast.owner || u->_owner == 0 ||
                     u->_bact_type == BACT_TYPES_MISSLE )
                    continue;
                const float dx = u->_position.x - cast.pos.x;
                const float dz = u->_position.z - cast.pos.z;
                if ( dx * dx + dz * dz <= zoneR * zoneR )
                    hostiles.push_back(u);
            }
        }
    }

    bool flashEmitted = false;
    bool firedAny = false;

    for (int i = 0; i < count; ++i)
    {
        float tx = cast.pos.x;
        float tz = cast.pos.z;
        if ( !hostiles.empty() && (rand() % 100) < 58 )
        {
            NC_STACK_ypabact *pick = hostiles[rand() % hostiles.size()];
            const float jAngle = ((float)rand() / (float)RAND_MAX) * 2.0f * C_PI;
            const float jDist = ((float)rand() / (float)RAND_MAX) * std::min(65.0f, blastR * 0.35f);
            tx = pick->_position.x + cosf(jAngle) * jDist;
            tz = pick->_position.z + sinf(jAngle) * jDist;
            const float dx = tx - cast.pos.x;
            const float dz = tz - cast.pos.z;
            const float d2 = dx * dx + dz * dz;
            if ( d2 > zoneR * zoneR && d2 > 1.0f )
            {
                const float inv = zoneR / sqrtf(d2);
                tx = cast.pos.x + dx * inv;
                tz = cast.pos.z + dz * inv;
            }
        }
        else
        {
            const vec3d point = RandomAreaPoint(cast.pos, zoneR);
            tx = point.x;
            tz = point.z;
        }

        const Common::Point hitCell = World::PositionToSectorID(vec3d(tx, 0.0f, tz));
        if ( !yw->IsSector(hitCell) || !yw->IsGamePlaySector(hitCell) )
            continue;

        const float sxJit = (((float)rand() / (float)RAND_MAX) * 2.0f - 1.0f) * 110.0f;
        const float syJit = (((float)rand() / (float)RAND_MAX) * 2.0f - 1.0f) * 60.0f;
        const float szJit = (((float)rand() / (float)RAND_MAX) * 2.0f - 1.0f) * 110.0f;
        // Most lightning crosses from the far half of the cloud. Keep a few
        // steeper strikes in each volley and vary the direction within the cloud.
        const bool steep = (i + cast.nextStrikeSoundSlot) % 4 == 0;
        const float originBias = steep ? 0.36f : -0.38f;
        const float originSpread = zoneR * (steep ? 0.14f : 0.22f) / 110.0f;
        NC_STACK_ypaworld::TAbilityCraftPose craft;
        // The craft fire in turn, once they are down from the portal.
        if ( raid && (!yw->GetAbilityCraftPose(ability, cast, cast.spawned++ % craftCount, &craft) ||
                      craft.amount < 0.7f) )
            continue;
        if ( scrap && ability.spawn_total > 0 && cast.spawned >= ability.spawn_total )
            return;
        // The wrecks drop straight down from the sky gate onto their target.
        const vec3d start = raid ? craft.pos : scrap
            ? vec3d(tx, cast.pos.y - skyH, tz)
            : electric
            ? vec3d(cast.pos.x + (tx - cast.pos.x) * originBias + sxJit * originSpread,
                    cast.pos.y - skyH + syJit * 0.58f,
                    cast.pos.z + (tz - cast.pos.z) * originBias + szJit * originSpread)
            : vec3d(tx + sxJit, cast.pos.y - skyH + syJit, tz + szJit);

        const ypaworld_arg136 ray = TraceAbilityGround(yw, cast, vec3d(tx, start.y, tz));

        vec3d hitPos(tx, yw->SectorAt(hitCell).height, tz);
        if ( ray.isect )
            hitPos = ray.isectPos;
        if ( scrap )
        {
            hitPos.x = tx;
            hitPos.z = tz;
        }

        bool directAirHit = false;
        NC_STACK_ypabact *airTarget = nullptr;
        const float airCatchR2 = (blastR * 0.45f) * (blastR * 0.45f);
        for (NC_STACK_ypabact *u : hostiles)
        {
            if ( !IsLiveUnit(u) )
                continue;
            const float dx = u->_position.x - tx;
            const float dz = u->_position.z - tz;
            if ( dx * dx + dz * dz <= airCatchR2 &&
                 (raid || u->_position.y > start.y + 40.0f) && u->_position.y < hitPos.y - 12.0f )
            {
                hitPos = scrap ? vec3d(tx, u->_position.y, tz) : u->_position;
                directAirHit = true;
                airTarget = u;
                break;
            }
        }

        if ( raid )
        {
            const World::TVhclProto *proto = yw->GetAbilityCraftProto(ability, cast.spawned - 1);
            if ( robo && proto )
                LaunchAbilityMissile(yw, robo, cast, proto->weapon, craft, hitPos, airTarget);
            continue;
        }

        if ( scrap )
        {
            // The bend stays over the target, so the wreck drops straight down.
            const vec3d bend((start.x + hitPos.x) * 0.5f, start.y, (start.z + hitPos.z) * 0.5f);
            cast.laserStrikes.push_back({ start, hitPos, 0, yw_RandomInRange(1250, 1700), 16.0f, (uint32_t)rand(),
                                          bend, directAirHit, wrecks[rand() % wrecks.size()] });
            ++cast.spawned;
            continue;
        }

        if ( cast.laserStrikes.size() >= 64 )
            cast.laserStrikes.erase(cast.laserStrikes.begin());
        cast.laserStrikes.push_back({
            start,
            hitPos,
            0,
            electric ? yw_RandomInRange(410, 580) : yw_RandomInRange(330, 460),
            electric ? (float)yw_RandomInRange(5, 9) : (float)yw_RandomInRange(15, 25),
            (uint32_t)rand()
        });
        firedAny = true;

        LandStrike(yw, robo, ability, cast, hitPos, directAirHit, ray);

        if ( !flashEmitted )
        {
            yw->AddFlashLight(hitPos - vec3d::OY(26.0f), 460.0f, electric ? 0.24f : 1.0f, electric ? 0.70f : 0.26f,
                              electric ? 1.0f : 0.15f, 300);
            flashEmitted = true;
        }
    }

    if ( firedAny )
    {
        if (electric)
            yw->AddFlashLight(ability.EmitterPosition(cast.pos) + vec3d::OY(60.0),
                              zoneR * 1.28f, 0.19f, 0.39f, 0.82f, 155);
        PlayPulseFeedback(cast, ability);
    }
}

void OpenCast(NC_STACK_ypaworld *yw, World::TSpecialAbilityProfile &ability,
              NC_STACK_ypaworld::TSpecialAbilityCast &cast)
{
    cast.phase = NC_STACK_ypaworld::TSpecialAbilityCast::PHASE_OPEN;
    cast.timer = 0;
    if ( ability.mode == SpecialAbilityMode::Spawn && ability.spawn_all_vehicles )
    {
        cast.nextWave = ability.PulseInterval();
        if ( ability.faction == 5 )
        {
            const float height = ability.EmitterHeight();
            yw->AddFlashLight(ability.EmitterPosition(cast.pos), ability.AreaRadius() * 1.25f,
                              0.48f, 0.24f, 0.95f, 820);
            yw->AddFlashLight(cast.pos - vec3d::OY(height * 0.45f), 620.0f, 0.78f, 0.52f, 1.0f, 640);
        }
    }
    else if ( ability.mode == SpecialAbilityMode::SporeVortex )
    {
        cast.nextWave = World::SPORE_VORTEX_OPENING;
        yw->AddFlashLight(ability.EmitterPosition(cast.pos), 880, 0.08f, 1.2f, 0.40f, 1450);
    }
    else if ( ability.mode == SpecialAbilityMode::LaserStorm )
    {
        cast.nextWave = 220;
        const float skyH = ability.EmitterHeight();
        yw->AddFlashLight(cast.pos - vec3d::OY(skyH * 0.35f), 1400.0f, 1.0f, 0.20f, 0.06f, 950);
        yw->AddFlashLight(cast.pos - vec3d::OY(40.0f), 900.0f, 1.0f, 0.30f, 0.10f, 700);
    }
    else if ( ability.mode == SpecialAbilityMode::SanctaCrux )
    {
        cast.nextWave = World::SANCTA_CRUX_OPENING;
        const float skyH = ability.EmitterHeight();
        yw->AddFlashLight(cast.pos - vec3d::OY(skyH), 1500.0f, 1.0f, 0.88f, 0.52f, 900);
        yw->AddFlashLight(cast.pos - vec3d::OY(24.0f), 820.0f, 1.0f, 0.82f, 0.42f, 650);
    }
    else if ( ability.mode == SpecialAbilityMode::SignalHijack )
        cast.nextWave = World::SIGNAL_HIJACK_SWEEP;
    else if ( ability.mode == SpecialAbilityMode::AirRaid )
    {
        cast.nextWave = World::AIR_RAID_FLIGHT;
        // The patrol clears the highest ground of the area.
        cast.patrolY = cast.pos.y;
        const float reach = ability.AreaRadius();
        const Common::Point from = World::PositionToSectorID(cast.pos + vec3d(-reach, 0.0, reach));
        const Common::Point to = World::PositionToSectorID(cast.pos + vec3d(reach, 0.0, -reach));
        for (int y = std::max(0, from.y); y <= std::min(yw->GetMapSize().y - 1, to.y); ++y)
            for (int x = std::max(0, from.x); x <= std::min(yw->GetMapSize().x - 1, to.x); ++x)
                cast.patrolY = std::min(cast.patrolY, (float)yw->SectorAt(x, y).height);
        cast.patrolY -= 320.0f;
        yw->AddFlashLight(ability.EmitterPosition(cast.pos), 1300.0f, 0.30f, 0.62f, 1.0f, 900);
    }
    else if ( ability.mode == SpecialAbilityMode::ScrapRain )
    {
        cast.nextWave = 400;
        yw->AddFlashLight(ability.EmitterPosition(cast.pos), 1450.0f, 0.44f, 0.18f, 0.95f, 1050);
        yw->AddFlashLight(cast.pos - vec3d::OY(30.0f), 820.0f, 0.78f, 0.26f, 0.48f, 700);
    }
    else
        cast.nextWave = 0;
    TriggerFX(yw, ability, World::TChainFXConfig::TRIGGER_ABILITY_OPEN, cast.pos);
    PlayPhaseFeedback(*cast.carrier, SLOT_OPEN, ability.open_snd, false);
    PlayPhaseFeedback(*cast.carrier, SLOT_LOOP, ability.loop_snd, true);
    yw->_specialAbilityVoiceQueue.insert(yw->_specialAbilityVoiceQueue.end(),
                                         ability.voice_open.begin(), ability.voice_open.end());
}

void CloseCast(NC_STACK_ypaworld *yw, World::TSpecialAbilityProfile &ability,
               NC_STACK_ypaworld::TSpecialAbilityCast &cast)
{
    if ( cast.phase == NC_STACK_ypaworld::TSpecialAbilityCast::PHASE_OPEN )
        cast.vortexCloseFrom = cast.timer;
    cast.continuousDamageRemainders.clear();
    cast.phase = NC_STACK_ypaworld::TSpecialAbilityCast::PHASE_CLOSING;
    cast.timer = NC_STACK_ypaworld::TSpecialAbilityCast::CLOSING_TAIL;
    TriggerFX(yw, ability, World::TChainFXConfig::TRIGGER_ABILITY_CLOSE, cast.pos);
    SFXEngine::SFXe.sub_424000(cast.carrier.get(), SLOT_LOOP);
    PlayPhaseFeedback(*cast.carrier, SLOT_CLOSE, ability.close_snd, false);
    yw->_specialAbilityVoiceQueue.insert(yw->_specialAbilityVoiceQueue.end(),
                                         ability.voice_close.begin(), ability.voice_close.end());
}

// Original speech clips by name come from the installed speech folder of the
// current language; a name with '/' is a data path. Clips play one after the
// other, each when the Host Station voice is free.
void UpdateVoiceQueue(NC_STACK_ypaworld *yw)
{
    if ( yw->_specialAbilityVoiceQueue.empty() || yw->_voiceMessage.Priority >= 0 )
        return;

    const std::string clip = yw->_specialAbilityVoiceQueue.front();
    yw->_specialAbilityVoiceQueue.erase(yw->_specialAbilityVoiceQueue.begin());

    std::string file = clip;
    std::replace(file.begin(), file.end(), '\\', '/');
    const bool externalPath = std::filesystem::path(file).is_absolute();
    const bool dataPath = clip.find('/') != std::string::npos || clip.find('\\') != std::string::npos;
    if ( !dataPath && (file.size() < 4 || StriCmp(file.substr(file.size() - 4), ".wav")) )
        file += ".wav";

    const bool played = dataPath
        ? yw->VoiceMessagePlayResourceFile(file, nullptr, 94, false, externalPath)
        : yw->VoiceMessagePlayFile(file, nullptr, 94, false);
    if ( !played )
        ypa_log_out("Special Ability: voice clip %s not found, skipped.\n", clip.c_str());
}

// Score of a target for an AI Host Station: only what stands inside the
// ability radius counts; Host Stations and power stations are worth more.
struct AiTarget
{
    int score = 0;
    vec3d pos;
};

// TODO(human): tune how valuable a target must be before the AI spends a cast,
// per ability mode if wanted. Enemy unit = 1, Host Station = 15, power station = 4.
int AiMinScore(const World::TSpecialAbilityProfile &ability)
{
    return ability.mode == SpecialAbilityMode::SignalHijack ? 4 : AI_MIN_SCORE;
}

AiTarget FindAiTarget(NC_STACK_ypaworld *yw, NC_STACK_yparobo *robo,
                      const World::TSpecialAbilityProfile &ability)
{
    const int owner = robo->_owner;
    const bool hijack = ability.mode == SpecialAbilityMode::SignalHijack;
    const bool column = hijack || ability.mode == SpecialAbilityMode::SanctaCrux;
    const bool reinforcements = ability.mode == SpecialAbilityMode::Spawn && ability.spawn_all_vehicles;
    const auto hostCell = World::PositionToSectorID(robo->_position);
    const float radius = ability.AreaRadius();

    // What the radar shows, and the points worth aiming at.
    std::vector<NC_STACK_ypabact *> units;
    std::vector<vec3d> stations;
    std::vector<vec3d> candidates;
    for (int y = 0; y < yw->_mapSize.y; y++)
        for (int x = 0; x < yw->_mapSize.x; x++)
        {
            cellArea &cell = yw->SectorAt(x, y);
            if ( !cell.IsCanSee(owner) )
                continue;

            const auto center = World::SectorIDToCenterPos3(Common::Point(x, y));
            candidates.push_back(center);
            if ( !hijack && cell.owner != owner && cell.owner != 0 &&
                 cell.PurposeType == cellArea::PT_POWERSTATION )
                stations.push_back(center);

            for (NC_STACK_ypabact *unit : cell.unitsList)
            {
                if ( !IsLiveUnit(unit) || unit->_owner == 0 || unit->_bact_type == BACT_TYPES_MISSLE )
                    continue;
                if ( unit->_owner == owner
                         ? !reinforcements || unit->_bact_type == BACT_TYPES_ROBO
                         : hijack && !CanHijack(unit, robo) )
                    continue;
                units.push_back(unit);
                candidates.push_back(unit->_position);
            }
        }

    AiTarget best;
    for (const vec3d &pos : candidates)
    {
        // The same places CanCastSpecialAbility() accepts.
        const auto cellId = World::PositionToSectorID(pos);
        if ( !yw->IsSector(cellId) || !yw->IsGamePlaySector(cellId) || !yw->SectorAt(cellId).IsCanSee(owner) )
            continue;

        const auto inside = [&](const vec3d &point) {
            return hypotf(point.x - pos.x, point.z - pos.z) <= radius;
        };

        int score = 0;
        int allies = 0;
        int enemies = 0;
        float emitterY = std::numeric_limits<float>::quiet_NaN();
        for (NC_STACK_ypabact *unit : units)
        {
            if ( !inside(unit->_position) )
                continue;
            if ( column )
            {
                // Units above the emitter are out of the beam.
                if ( std::isnan(emitterY) )
                    emitterY = ability.EmitterPosition(AbilityGroundPoint(yw, pos, ability.mode)).y;
                if ( unit->_position.y < emitterY )
                    continue;
            }
            if ( unit->_owner == owner )
            {
                ++allies;
                continue;
            }
            ++enemies;
            score += !hijack && unit->_bact_type == BACT_TYPES_ROBO ? 15 : 1;
        }

        for (const vec3d &station : stations)
            if ( inside(station) )
                score += reinforcements ? AI_MIN_SCORE : 4;

        if ( reinforcements && enemies > 0 )
        {
            if ( std::max(std::abs(cellId.x - hostCell.x), std::abs(cellId.y - hostCell.y)) <= 2 )
                score += 12 + std::min(enemies, 8);
            if ( allies > 0 )
                score += AI_MIN_SCORE + std::min(allies, 6);
        }

        if ( score > best.score )
        {
            best.score = score;
            best.pos = pos;
        }
    }
    return best;
}

void UpdateAi(NC_STACK_ypaworld *yw)
{
    if ( yw->_timeStamp < AI_FIRST_CAST_DELAY )
        return;

    for (int owner = 1; owner < 8; owner++)
    {
        int32_t &think = yw->_specialAbilityAiThink[owner];
        think -= yw->_frameTime;
        if ( think > 0 )
            continue;
        think = yw_RandomInRange(AI_THINK_MIN, AI_THINK_MAX);

        NC_STACK_yparobo *robo = FindOwnerRobo(yw, owner);
        if ( !robo || robo == yw->_userRobo )
            continue;

        for (const World::TSpecialAbilityProfile *ability : yw->GetSpecialAbilitiesFor(owner))
        {
            const int cost = yw->GetSpecialAbilityEnergyCost(*ability);
            if ( !ability->ai_cast || yw->GetSpecialAbilityCooldown(owner, ability->id) > 0 ||
                 AvailableEnergy(yw, robo) < cost ||
                 robo->_energy - cost < robo->_energy_max * AI_RESERVE )
                continue;

            const AiTarget target = FindAiTarget(yw, robo, *ability);
            if ( target.score >= AiMinScore(*ability) && yw->CastSpecialAbility(owner, ability->id, target.pos) )
                break;
        }
    }
}
}

int NC_STACK_ypaworld::GetAbilityCraftCount(const World::TSpecialAbilityProfile &ability) const
{
    if ( ability.mode != SpecialAbilityMode::AirRaid ||
         std::none_of(ability.spawn_vehicles.begin(), ability.spawn_vehicles.end(),
                      [this](int16_t id) { return IsUsableVehicle(_vhclProtos, id); }) )
        return 0;
    return ability.spawn_total > 0 ? std::min(ability.spawn_total, World::AIR_RAID_CRAFT_MAX) : 6;
}

std::vector<int16_t> NC_STACK_ypaworld::GetAbilityWrecks(const World::TSpecialAbilityProfile &ability) const
{
    const auto canFall = [this](int16_t id)
    {
        if ( !IsUsableVehicle(_vhclProtos, id) )
            return false;
        const World::TVhclProto &proto = _vhclProtos[id];
        const bool external = !proto.visual_3ds.normal.empty() || !proto.visual_base.normal.empty();
        const bool model = proto.vp_normal >= 0 && (size_t)proto.vp_normal < _vhclModels.size() &&
                           _vhclModels[proto.vp_normal];
        return yw_IsRealVehicle(proto) && proto.model_id != BACT_TYPES_MISSLE && !proto.hidden &&
               id != _spectatorVehicleProtoID && (external || model);
    };
    std::vector<int16_t> pool = ability.spawn_vehicles;
    if ( pool.empty() )
    {
        pool.resize(_vhclProtos.size());
        std::iota(pool.begin(), pool.end(), int16_t(0));
    }
    std::erase_if(pool, [&canFall](int16_t id) { return !canFall(id); });
    return pool;
}

World::TVhclProto *NC_STACK_ypaworld::GetAbilityCraftProto(const World::TSpecialAbilityProfile &ability, int index)
{
    std::vector<int16_t> usable;
    std::copy_if(ability.spawn_vehicles.begin(), ability.spawn_vehicles.end(), std::back_inserter(usable),
                 [this](int16_t id) { return IsUsableVehicle(_vhclProtos, id); });
    return usable.empty() || index < 0 ? nullptr : &_vhclProtos[usable[index % usable.size()]];
}

// The whole flight is a function of time: down from the portal in a widening
// spiral, round the area, then the same way back after the ability closes.
bool NC_STACK_ypaworld::GetAbilityCraftPose(const World::TSpecialAbilityProfile &ability, const TSpecialAbilityCast &cast,
                                            int index, TAbilityCraftPose *pose) const
{
    if ( cast.phase == TSpecialAbilityCast::PHASE_COUNTDOWN ||
         (cast.phase == TSpecialAbilityCast::PHASE_CLOSING && cast.vortexCloseFrom < 0) )
        return false;

    const auto smooth = [](float x)
    {
        x = std::clamp(x, 0.0f, 1.0f);
        return x * x * (3.0f - 2.0f * x);
    };
    const bool closing = cast.phase == TSpecialAbilityCast::PHASE_CLOSING;
    const float now = closing ? cast.vortexCloseFrom + TSpecialAbilityCast::CLOSING_TAIL - cast.timer : cast.timer;
    const float delay = (float)(index * World::AIR_RAID_STAGGER);
    const float orbit = ability.AreaRadius() * 0.8f;
    const float turnRate = 620.0f / std::max(200.0f, orbit); // same flying speed for every area
    const float startAngle = 2.0f * C_PI * index / std::max(1, GetAbilityCraftCount(ability)) + cast.serial;
    const vec3d portal = ability.EmitterPosition(cast.pos);
    const float patrolY = std::max((float)portal.y + 200.0f, cast.patrolY);

    const auto amountAt = [&](float t)
    {
        const float back = closing ? smooth((t - cast.vortexCloseFrom - delay) / World::AIR_RAID_FLIGHT) : 0.0f;
        return smooth((t - delay) / World::AIR_RAID_FLIGHT) * (1.0f - back);
    };
    const auto positionAt = [&](float t)
    {
        const float amount = amountAt(t);
        const float angle = startAngle + turnRate * t / 1024.0f;
        return vec3d(portal.x + cosf(angle) * orbit * amount, portal.y + (patrolY - portal.y) * amount,
                     portal.z + sinf(angle) * orbit * amount);
    };

    pose->amount = amountAt(now);
    if ( pose->amount < 0.01f )
        return false;
    pose->pos = positionAt(now);
    pose->scale = 0.2f + 0.8f * smooth(pose->amount * 3.0f);

    vec3d ahead = positionAt(now + 25.0f) - positionAt(now - 25.0f);
    if ( ahead.normalise() < 0.001 )
        ahead = vec3d(-sinf(startAngle), 0.0, cosf(startAngle));
    vec3d side = vec3d::OY(1.0) * ahead;
    if ( side.normalise() < 0.001 )
        side = vec3d(cosf(startAngle), 0.0, sinf(startAngle));
    const vec3d down = ahead * side;
    const float bank = 0.45f * pose->amount; // inner wing low
    pose->rot.SetX(side * cosf(bank) - down * sinf(bank));
    pose->rot.SetY(down * cosf(bank) + side * sinf(bank));
    pose->rot.SetZ(ahead);
    return true;
}

void NC_STACK_ypaworld::LandAbilityMissile(NC_STACK_ypamissile *missile)
{
    for (TSpecialAbilityCast &cast : _specialAbilityCasts)
    {
        // A deflected missile has changed sides and does no ability damage any more.
        if ( cast.serial != missile->_abilityStrikeSerial || cast.owner != missile->_owner )
            continue;
        auto def = _specialAbilityDefs.find(cast.abilityId);
        if ( def == _specialAbilityDefs.end() )
            return;

        const vec3d at = missile->_position;
        ypaworld_arg136 ray = TraceAbilityGround(this, cast, at - vec3d::OY(60.0f));
        // Nothing right under the missile: it burst in the air.
        if ( ray.isect && ray.isectPos.y > at.y + 60.0f )
            ray.isect = false;

        PlayPulseFeedback(cast, def->second);
        if ( NC_STACK_yparobo *robo = FindOwnerRobo(this, cast.owner) )
            LandStrike(this, robo, def->second, cast, at, false, ray, ray.isect);
        return;
    }
}

void NC_STACK_ypaworld::UpdateSpecialAbilities()
{
    if ( !SpecialAbilitiesActive() )
        return;

    for (auto &cooldowns : _specialAbilityCooldowns)
        for (auto &entry : cooldowns)
            if ( entry.second > 0 )
                entry.second = std::max(0, entry.second - _frameTime);

    for (auto it = _specialAbilityCasts.begin(); it != _specialAbilityCasts.end(); )
    {
        TSpecialAbilityCast &cast = *it;
        auto def = _specialAbilityDefs.find(cast.abilityId);
        NC_STACK_yparobo *robo = FindOwnerRobo(this, cast.owner);

        if ( def == _specialAbilityDefs.end() )
        {
            SFXEngine::SFXe.StopCarrier(cast.carrier.get());
            it = _specialAbilityCasts.erase(it);
            continue;
        }
        World::TSpecialAbilityProfile &ability = def->second;

        if ( !cast.laserStrikes.empty() )
        {
            for (TSpecialAbilityCast::TLaserStrike &strike : cast.laserStrikes)
            {
                strike.age += _frameTime;
                if ( strike.vehicle && strike.age >= strike.life )
                    LandWreck(this, robo, ability, cast, strike);
            }
            cast.laserStrikes.erase(
                std::remove_if(cast.laserStrikes.begin(), cast.laserStrikes.end(),
                               [](const TSpecialAbilityCast::TLaserStrike &strike)
                               {
                                   return strike.age >= strike.life;
                               }),
                cast.laserStrikes.end());
        }
        for (TSpecialAbilityCast::TScrapImpact &impact : cast.scrapImpacts)
            impact.age += _frameTime;
        std::erase_if(cast.scrapImpacts, [](const TSpecialAbilityCast::TScrapImpact &impact)
                      { return impact.age >= impact.life; });
        for (TSpecialAbilityCast::TCaptureFlash &flash : cast.captureFlashes)
            flash.age += _frameTime;
        std::erase_if(cast.captureFlashes, [](const TSpecialAbilityCast::TCaptureFlash &flash)
                      { return flash.age >= World::CAPTURE_FLASH_LIFE; });

        switch ( cast.phase )
        {
        case TSpecialAbilityCast::PHASE_COUNTDOWN:
            cast.timer -= _frameTime;
            if ( !robo )
                CloseCast(this, ability, cast);
            else if ( cast.timer <= 0 )
                OpenCast(this, ability, cast);
            else if ( _GameShell )
            {
                // Same ticking as a SuperItem countdown: every 10 s, then every second.
                const int sec = cast.timer / 1024;
                if ( sec < 10 && sec != cast.lastSec )
                    SFXEngine::SFXe.startSound(&_GameShell->samples1_info, 3);
                if ( sec / 10 != cast.lastTenSec && cast.lastTenSec >= 0 )
                    SFXEngine::SFXe.startSound(&_GameShell->samples1_info, 3);
                cast.lastSec = sec;
                cast.lastTenSec = sec / 10;
            }
            break;

        case TSpecialAbilityCast::PHASE_OPEN:
            cast.timer += _frameTime;
            cast.nextWave -= _frameTime;
            if ( !robo || (cast.timer >= ability.duration &&
                           (!ability.spawn_all_vehicles || cast.timer + cast.nextWave > ability.duration)) )
            {
                CloseCast(this, ability, cast);
                break;
            }
            if ( cast.nextWave <= 0 )
            {
                const int interval = ability.PulseInterval();
                cast.nextWave = interval > 0 ? std::max(0, cast.nextWave + interval)
                                             : ability.duration - cast.timer;
                if ( !ability.spawn_all_vehicles )
                    TriggerFX(this, ability, World::TChainFXConfig::TRIGGER_ABILITY_PULSE, cast.pos);
                if (ability.mode == SpecialAbilityMode::LaserStorm ||
                    ability.mode == SpecialAbilityMode::ElectricStorm ||
                    ability.mode == SpecialAbilityMode::AirRaid ||
                    ability.mode == SpecialAbilityMode::ScrapRain)
                {
                    SpawnStormVolley(this, robo, ability, cast);
                    cast.lastSpawnWave = cast.timer;
                }
                else if (ability.mode == SpecialAbilityMode::SanctaCrux)
                {
                    BurnBeamArea(this, robo, ability, cast);
                    cast.lastSpawnWave = cast.timer;
                }
                else if (ability.mode == SpecialAbilityMode::SignalHijack)
                {
                    ApplyAbilityAreaHit(this, robo, ability, cast, cast.pos, ability.AreaRadius());
                    AddFlashLight(ability.EmitterPosition(cast.pos), ability.AreaRadius(), 0.55f, 0.23f, 0.90f, 430);
                    PlayPulseFeedback(cast, ability);
                    cast.lastSpawnWave = cast.timer;
                    cast.nextWave = ability.duration;
                }
                else
                {
                    const int spawnedBeforeWave = cast.spawned;
                    if (ability.spawn_total <= 0 || cast.spawned < ability.spawn_total)
                        SpawnWave(this, robo, ability, cast);
                    if (cast.spawned > spawnedBeforeWave)
                    {
                        cast.lastSpawnWave = cast.timer;
                        PlayPulseFeedback(cast, ability);
                        if (ability.mode == SpecialAbilityMode::SporeVortex)
                            AddFlashLight(ability.EmitterPosition(cast.pos), 680, 0.12f, 0.95f, 0.45f, 460);
                        else if (ability.mode == SpecialAbilityMode::Spawn &&
                                 ability.spawn_all_vehicles && ability.faction == 5)
                            AddFlashLight(ability.EmitterPosition(cast.pos), ability.AreaRadius() * 1.15f,
                                          0.48f, 0.26f, 0.95f, 460);
                    }
                }
            }
            if (ability.energy_per_second > 0.0f)
                ApplyAbilityContinuousDamage(this, robo, ability, cast);
            break;

        default:
            cast.timer -= _frameTime;
            break;
        }

        SFXEngine::SFXe.UpdateSoundCarrier(cast.carrier.get());

        if ( cast.phase == TSpecialAbilityCast::PHASE_CLOSING && cast.timer <= 0 )
        {
            SFXEngine::SFXe.StopCarrier(cast.carrier.get());
            it = _specialAbilityCasts.erase(it);
        }
        else
            ++it;
    }

    UpdateVoiceQueue(this);
    UpdateAi(this);
}

void NC_STACK_ypaworld::FillSpecialAbilityCountdownLines(std::vector<std::pair<std::string, int>> &lines) const
{
    if ( !SpecialAbilitiesActive() )
        return;

    for (const TSpecialAbilityCast &cast : _specialAbilityCasts)
    {
        if ( cast.phase != TSpecialAbilityCast::PHASE_COUNTDOWN )
            continue;
        const World::TSpecialAbilityProfile *ability = FindSpecialAbility(cast.abilityId);
        if ( !ability )
            continue;

        const int sec = std::max(0, cast.timer) / 1024;
        lines.emplace_back(fmt::sprintf("%s: %02d:%02d", DisplayName(*ability), sec / 60, sec % 60),
                           cast.owner);
    }
}
