// Special Abilities: Host Station powers (cast, countdown, open effect, waves,
// close, AI use). Data from Scripts/SpecialAbilities.cfg, per-level enable from
// begin_enable / ability = <id>. Everything here is skipped while
// game.special_abilities = no and in network games.
#include <algorithm>
#include <cmath>
#include <map>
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
constexpr int ENERGY_UNIT = 100;        // Genesis list shows Host Station energy / 100
constexpr int AI_THINK_MIN = 4000;
constexpr int AI_THINK_MAX = 7000;
constexpr int AI_FIRST_CAST_DELAY = 60000;
constexpr float AI_RESERVE = 0.35f;     // AI keeps this share of its energy after casting
constexpr int AI_MIN_SCORE = 12;
constexpr int SANCTA_CRUX_MAX_IMPACTS = 32;  // visual impact bursts kept per cast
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

void PlayPhaseSound(TSndCarrier &carrier, size_t slot, World::TVhclSound &snd, bool loop)
{
    if ( snd.MainSample.Name.empty() )
        return;

    snd.LoadSamples();
    if ( !snd.MainSample.Sample )
        return;

    TSoundSource &sound = carrier.Sounds[slot];
    sound.PSample = snd.MainSample.Sample->GetSampleData();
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

    const Common::Point cellId = World::PositionToSectorID(target);
    vec3d ground = target;
    ground.y = SectorAt(cellId).height;
    if ( ability.spore_vortex || ability.laser_storm || ability.sancta_crux )
    {
        // Keep the mouth / target anchor on the actual surface on slopes and over tall buildings.
        ypaworld_arg136 ray{};
        ray.stPos = ground - vec3d::OY(4096);
        ray.vect = vec3d::OY(8192);
        ypaworld_func136(&ray);
        if ( ray.isect )
            ground.y = ray.isectPos.y;
    }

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
    PlayPhaseSound(*cast.carrier, SLOT_CAST, ability.cast_snd, false);

    // The area stays drawn on the map (radar permitting) until the effect ends.
    if ( ability.radius > 0.0f )
        AddArtilleryShellMarker(ground, ability.radius, owner, 0xA0000000u | cast.serial,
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

// One wave: its own squad under the caster's Host Station, sent to the target.
void SpawnWave(NC_STACK_ypaworld *yw, NC_STACK_yparobo *robo,
               const World::TSpecialAbilityProfile &ability,
               NC_STACK_ypaworld::TSpecialAbilityCast &cast)
{
    const std::vector<World::TVhclProto> &protos = yw->GetVhclProtos();
    std::vector<int> candidates;
    for (int16_t id : ability.spawn_vehicles)
    {
        if ( id > 0 && (size_t)id < protos.size() && protos[id].model_id != BACT_TYPES_NOPE )
            candidates.push_back(id);
    }
    if ( candidates.empty() || ability.spawn_wave_max <= 0 )
        return;

    int count = yw_RandomInRange(ability.spawn_wave_min, ability.spawn_wave_max);
    if ( ability.spawn_total > 0 )
        count = std::min(count, ability.spawn_total - cast.spawned);
    if ( ability.spawn_max_active > 0 )
        count = std::min(count, ability.spawn_max_active - CountLive(yw, cast.unitGids));
    if ( count <= 0 )
        return;

    NC_STACK_ypabact *leader = nullptr;
    const int commandId = dword_5B1128;
    const bool vortex = ability.spore_vortex && ability.spawn_instant;
    const float waveAngle = vortex ? ((float)rand() / (float)RAND_MAX) * 2.0f * C_PI : 0.0f;

    for (int i = 0; i < count; i++)
    {
        vec3d pos = cast.pos + ability.spawn_offset;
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

        yw_130arg sect;
        sect.pos_x = pos.x;
        sect.pos_z = pos.z;
        if ( !yw->GetSectorInfo(&sect) || !sect.pcell || !sect.pcell->IsGamePlaySector() )
            continue;

        ypaworld_arg146 arg146;
        arg146.vehicle_id = candidates[rand() % candidates.size()];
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
    }

    if ( leader )
        dword_5B1128++;
}

void SpawnLaserStormVolley(NC_STACK_ypaworld *yw, NC_STACK_yparobo *robo,
                           World::TSpecialAbilityProfile &ability,
                           NC_STACK_ypaworld::TSpecialAbilityCast &cast)
{
    const int minCount = std::max(1, ability.laser_wave_min);
    const int maxCount = std::max(minCount, ability.laser_wave_max);
    const int count = yw_RandomInRange(minCount, maxCount);

    const float zoneR = ability.radius > 0.0f ? ability.radius : 700.0f;
    const float blastR = ability.laser_blast_radius > 0.0f ? ability.laser_blast_radius : 135.0f;
    const float skyH = ability.laser_height > 0.0f ? ability.laser_height : World::LASER_STORM_DEFAULT_HEIGHT;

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
            const float jDist = ((float)rand() / (float)RAND_MAX) * 65.0f;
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
            const float angle = ((float)rand() / (float)RAND_MAX) * 2.0f * C_PI;
            const float dist = sqrtf((float)rand() / (float)RAND_MAX) * zoneR;
            tx = cast.pos.x + cosf(angle) * dist;
            tz = cast.pos.z + sinf(angle) * dist;
        }

        const Common::Point hitCell = World::PositionToSectorID(vec3d(tx, 0.0f, tz));
        if ( !yw->IsSector(hitCell) || !yw->IsGamePlaySector(hitCell) )
            continue;

        const float sxJit = (((float)rand() / (float)RAND_MAX) * 2.0f - 1.0f) * 110.0f;
        const float syJit = (((float)rand() / (float)RAND_MAX) * 2.0f - 1.0f) * 60.0f;
        const float szJit = (((float)rand() / (float)RAND_MAX) * 2.0f - 1.0f) * 110.0f;
        const vec3d start(tx + sxJit, cast.pos.y - skyH + syJit, tz + szJit);

        ypaworld_arg136 ray{};
        ray.stPos = start;
        ray.vect = vec3d(tx - start.x, (cast.pos.y + 1200.0f) - start.y, tz - start.z);
        yw->ypaworld_func136(&ray);

        vec3d hitPos(tx, yw->SectorAt(hitCell).height, tz);
        if ( ray.isect )
            hitPos = ray.isectPos;

        bool directAirHit = false;
        const float airCatchR2 = (blastR * 0.45f) * (blastR * 0.45f);
        for (NC_STACK_ypabact *u : hostiles)
        {
            if ( !IsLiveUnit(u) )
                continue;
            const float dx = u->_position.x - tx;
            const float dz = u->_position.z - tz;
            if ( dx * dx + dz * dz <= airCatchR2 &&
                 u->_position.y > start.y + 40.0f && u->_position.y < hitPos.y - 12.0f )
            {
                hitPos = u->_position;
                directAirHit = true;
                break;
            }
        }

        if ( cast.laserStrikes.size() >= 64 )
            cast.laserStrikes.erase(cast.laserStrikes.begin());
        cast.laserStrikes.push_back({
            start,
            hitPos,
            0,
            yw_RandomInRange(330, 460),
            (float)yw_RandomInRange(15, 25),
            (uint32_t)rand()
        });
        firedAny = true;

        if ( ability.laser_energy > 0 || ability.debuff.valid )
        {
            std::vector<NC_STACK_ypabact *> victims;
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
                if ( !IsLiveUnit(u) || u == robo || u->_owner == cast.owner ||
                     u->_bact_type == BACT_TYPES_MISSLE )
                    continue;

                float dist = (u->_position - hitPos).length();
                if ( dist > blastR &&
                     u->_position.y >= start.y && u->_position.y <= hitPos.y )
                {
                    const float horiz = hypotf(u->_position.x - hitPos.x, u->_position.z - hitPos.z);
                    if ( horiz <= blastR * 0.55f )
                        dist = horiz;
                }

                if ( dist <= blastR )
                {
                    if ( ability.laser_energy > 0 )
                    {
                        const float falloff = 1.0f - 0.55f * (dist / blastR);
                        const float roboMult = u->_bact_type == BACT_TYPES_ROBO ? ability.laser_robo_mult : 1.0f;
                        const int rawDamage = (int)std::lround((float)ability.laser_energy * falloff * roboMult);
                        if ( rawDamage > 0 )
                            ypabact_ApplyConfiguredDamage(robo, u, rawDamage);
                    }
                    if ( ability.debuff.valid && u->_owner != 0 && IsLiveUnit(u) )
                        u->ApplyDebuff(ability.debuff, robo);
                }
            }

            if ( ability.laser_energy > 0 && !directAirHit )
            {
                yw_arg129 dmg{};
                dmg.pos = hitPos;
                dmg.field_10 = ability.laser_energy;
                dmg.unit = robo;
                robo->ChangeSectorEnergy(&dmg);
            }
        }

        if ( !flashEmitted )
        {
            yw->AddFlashLight(hitPos - vec3d::OY(26.0f), 460.0f, 1.0f, 0.26f, 0.07f, 300);
            flashEmitted = true;
        }
        if ( ray.isect && !directAirHit )
        {
            if ( ability.ground_decal_enable && (rand() % 100) < 40 )
                yw->SpawnGroundDecal(ability.ground_decal, ray);
            if ( ability.crater.defined && !ability.crater.invalid && (rand() % 100) < 30 )
                yw->SpawnTerrainCrater(ability.crater, ray);
        }
    }

    if ( firedAny )
    {
        const size_t slot = SLOT_STRIKE_0 + (cast.nextStrikeSoundSlot++ % 3);
        PlayPhaseSound(*cast.carrier, slot, ability.strike_snd, false);
    }
}

// One continuous-light pulse: damages every enemy unit and every enemy/neutral
// building inside the target radius, and spawns the pretty impact bursts.
void SpawnSanctaLightPulse(NC_STACK_ypaworld *yw, NC_STACK_yparobo *robo,
                           World::TSpecialAbilityProfile &ability,
                           NC_STACK_ypaworld::TSpecialAbilityCast &cast)
{
    const float zoneR = ability.light_blast_radius > 0.0f ? ability.light_blast_radius
                        : (ability.radius > 0.0f ? ability.radius : 700.0f);
    const float portalH = ability.light_height > 0.0f ? ability.light_height : World::SANCTA_CRUX_DEFAULT_HEIGHT;
    const vec3d portalCenter = cast.pos - vec3d::OY(portalH);
    const Common::Point centerCell = World::PositionToSectorID(cast.pos);
    const int zoneSpan = (int)std::ceil(zoneR / World::CVSectorLength) + 1;
    const int zx0 = std::max(0, centerCell.x - zoneSpan);
    const int zx1 = std::min(yw->_mapSize.x - 1, centerCell.x + zoneSpan);
    const int zy0 = std::max(0, centerCell.y - zoneSpan);
    const int zy1 = std::min(yw->_mapSize.y - 1, centerCell.y + zoneSpan);

    // Collect all live enemy units in the area and remember their positions
    // before damage kills them (impact bursts prefer those spots).
    std::vector<NC_STACK_ypabact *> victims;
    std::vector<vec3d> hostilePositions;
    for (int sy = zy0; sy <= zy1; ++sy)
        for (int sx = zx0; sx <= zx1; ++sx)
            for (NC_STACK_ypabact *u : yw->SectorAt(sx, sy).unitsList)
            {
                if ( !IsLiveUnit(u) || u == robo || u->_owner == cast.owner ||
                     u->_owner == 0 || u->_bact_type == BACT_TYPES_MISSLE )
                    continue;
                const float dx = u->_position.x - cast.pos.x;
                const float dz = u->_position.z - cast.pos.z;
                if ( dx * dx + dz * dz > zoneR * zoneR )
                    continue;
                victims.push_back(u);
                hostilePositions.push_back(u->_position);
            }

    if ( robo && (ability.light_energy > 0 || ability.debuff.valid) )
    {
        for (NC_STACK_ypabact *u : victims)
        {
            if ( !IsLiveUnit(u) )
                continue;
            if ( ability.light_energy > 0 )
            {
                const float roboMult = u->_bact_type == BACT_TYPES_ROBO ? ability.light_robo_mult : 1.0f;
                const int rawDamage = (int)std::lround((float)ability.light_energy * roboMult);
                if ( rawDamage > 0 )
                    ypabact_ApplyConfiguredDamage(robo, u, rawDamage);
            }
            if ( ability.debuff.valid && IsLiveUnit(u) )
                u->ApplyDebuff(ability.debuff, robo);
        }

        // Damage every non-friendly building slot whose center lies inside the area.
        // Building health uses the engine's 400-energy-per-point conversion and
        // the building's own shield; raw light_energy is used directly, like Laser Storm.
        if ( ability.light_energy > 0 )
        {
            const int buildingEnergy = robo->GetEffectiveOutgoingEnergy(ability.light_energy);
            if ( buildingEnergy > 0 )
            {
                for (int sy = zy0; sy <= zy1; ++sy)
                    for (int sx = zx0; sx <= zx1; ++sx)
                    {
                        cellArea &cell = yw->SectorAt(sx, sy);
                        if ( !cell.IsGamePlaySector() || cell.owner == cast.owner ||
                             cell.PurposeType == cellArea::PT_CONSTRUCTING )
                            continue;
                        const bool powerStation = cell.SectorType == 1;
                        const int slots = powerStation ? 1 : 3;
                        for (int by = 0; by < slots; ++by)
                            for (int bx = 0; bx < slots; ++bx)
                            {
                                if ( cell.buildings_health.At(bx, by) <= 0 )
                                    continue;
                                vec3d slotCenter = World::SectorIDToCenterPos3(cell.CellId);
                                if ( !powerStation )
                                {
                                    slotCenter.x += (bx - 1) * 300.0f;
                                    slotCenter.z += (by - 1) * 300.0f;
                                }
                                const float dx = slotCenter.x - cast.pos.x;
                                const float dz = slotCenter.z - cast.pos.z;
                                if ( dx * dx + dz * dz > zoneR * zoneR )
                                    continue;
                                slotCenter.y = cell.height;
                                yw_arg129 dmg{};
                                dmg.pos = slotCenter;
                                dmg.field_10 = buildingEnergy;
                                // No attacker vote here: a remote Host Station beam must
                                // keep damaging enemy buildings instead of capturing the
                                // sector at the health threshold and stopping itself.
                                dmg.unit = nullptr;
                                robo->ChangeSectorEnergy(&dmg);
                            }
                    }
            }
        }
    }

    // Impact bursts: bright visual flashes and optional decals/craters.
    const int impactCount = std::max(0, std::min(ability.light_impacts, 8));
    for (int i = 0; i < impactCount; ++i)
    {
        float tx = cast.pos.x;
        float tz = cast.pos.z;
        if ( !hostilePositions.empty() && (rand() % 100) < 65 )
        {
            const vec3d &pick = hostilePositions[rand() % hostilePositions.size()];
            const float angle = ((float)rand() / (float)RAND_MAX) * 2.0f * C_PI;
            const float dist = ((float)rand() / (float)RAND_MAX) * 90.0f;
            tx = pick.x + cosf(angle) * dist;
            tz = pick.z + sinf(angle) * dist;
        }
        else
        {
            const float angle = ((float)rand() / (float)RAND_MAX) * 2.0f * C_PI;
            const float dist = sqrtf((float)rand() / (float)RAND_MAX) * zoneR * 0.88f;
            tx = cast.pos.x + cosf(angle) * dist;
            tz = cast.pos.z + sinf(angle) * dist;
        }

        const float offX = tx - cast.pos.x;
        const float offZ = tz - cast.pos.z;
        const float off2 = offX * offX + offZ * offZ;
        if ( off2 > zoneR * zoneR && off2 > 1.0f )
        {
            const float scale = zoneR / sqrtf(off2);
            tx = cast.pos.x + offX * scale;
            tz = cast.pos.z + offZ * scale;
        }

        const Common::Point hitCell = World::PositionToSectorID(vec3d(tx, 0.0f, tz));
        if ( !yw->IsSector(hitCell) || !yw->IsGamePlaySector(hitCell) )
            continue;

        ypaworld_arg136 ray{};
        ray.stPos = vec3d(tx, portalCenter.y - 80.0f, tz);
        ray.vect = vec3d(0.0f, portalH + 2400.0f, 0.0f);
        yw->ypaworld_func136(&ray);

        vec3d end(tx, yw->SectorAt(hitCell).height, tz);
        if ( ray.isect )
            end = ray.isectPos;

        if ( cast.sanctaImpacts.size() >= (size_t)SANCTA_CRUX_MAX_IMPACTS )
            cast.sanctaImpacts.erase(cast.sanctaImpacts.begin());
        NC_STACK_ypaworld::TSpecialAbilityCast::TSanctaImpact impact;
        impact.pos = end;
        impact.seed = (uint32_t)rand();
        cast.sanctaImpacts.push_back(impact);

        yw->AddFlashLight(end - vec3d::OY(18.0f), 720.0f, 1.0f, 0.84f, 0.38f, 420);

        if ( ray.isect )
        {
            if ( ability.ground_decal_enable && (rand() % 100) < 35 )
                yw->SpawnGroundDecal(ability.ground_decal, ray);
            if ( ability.crater.defined && !ability.crater.invalid && (rand() % 100) < 20 )
                yw->SpawnTerrainCrater(ability.crater, ray);
        }
    }

    yw->AddFlashLight(portalCenter, 720.0f, 1.0f, 0.88f, 0.50f, 280);

    if ( robo )
    {
        const size_t slot = SLOT_STRIKE_0 + (cast.nextStrikeSoundSlot++ % 3);
        World::TVhclSound &impactSound = ability.hit_snd.MainSample.Name.empty()
            ? ability.strike_snd : ability.hit_snd;
        PlayPhaseSound(*cast.carrier, slot, impactSound, false);
    }
}

void OpenCast(NC_STACK_ypaworld *yw, World::TSpecialAbilityProfile &ability,
              NC_STACK_ypaworld::TSpecialAbilityCast &cast)
{
    cast.phase = NC_STACK_ypaworld::TSpecialAbilityCast::PHASE_OPEN;
    cast.timer = 0;
    if ( ability.spore_vortex )
    {
        cast.nextWave = World::SPORE_VORTEX_OPENING;
        yw->AddFlashLight(cast.pos + ability.spawn_offset, 880, 0.08f, 1.2f, 0.40f, 1450);
    }
    else if ( ability.laser_storm )
    {
        cast.nextWave = 220;
        const float skyH = ability.laser_height > 0.0f ? ability.laser_height : World::LASER_STORM_DEFAULT_HEIGHT;
        yw->AddFlashLight(cast.pos - vec3d::OY(skyH * 0.35f), 1400.0f, 1.0f, 0.20f, 0.06f, 950);
        yw->AddFlashLight(cast.pos - vec3d::OY(40.0f), 900.0f, 1.0f, 0.30f, 0.10f, 700);
    }
    else if ( ability.sancta_crux )
    {
        cast.nextWave = World::SANCTA_CRUX_OPENING;
        const float skyH = ability.light_height > 0.0f ? ability.light_height : World::SANCTA_CRUX_DEFAULT_HEIGHT;
        yw->AddFlashLight(cast.pos - vec3d::OY(skyH), 1500.0f, 1.0f, 0.88f, 0.52f, 900);
        yw->AddFlashLight(cast.pos - vec3d::OY(24.0f), 820.0f, 1.0f, 0.82f, 0.42f, 650);
    }
    else
        cast.nextWave = 0;
    TriggerFX(yw, ability, World::TChainFXConfig::TRIGGER_ABILITY_OPEN, cast.pos);
    PlayPhaseSound(*cast.carrier, SLOT_OPEN, ability.open_snd, false);
    PlayPhaseSound(*cast.carrier, SLOT_LOOP, ability.loop_snd, true);
    yw->_specialAbilityVoiceQueue.insert(yw->_specialAbilityVoiceQueue.end(),
                                         ability.voice_open.begin(), ability.voice_open.end());
}

void CloseCast(NC_STACK_ypaworld *yw, World::TSpecialAbilityProfile &ability,
               NC_STACK_ypaworld::TSpecialAbilityCast &cast)
{
    if ( cast.phase == NC_STACK_ypaworld::TSpecialAbilityCast::PHASE_OPEN )
        cast.vortexCloseFrom = cast.timer;
    cast.phase = NC_STACK_ypaworld::TSpecialAbilityCast::PHASE_CLOSING;
    cast.timer = NC_STACK_ypaworld::TSpecialAbilityCast::CLOSING_TAIL;
    TriggerFX(yw, ability, World::TChainFXConfig::TRIGGER_ABILITY_CLOSE, cast.pos);
    SFXEngine::SFXe.sub_424000(cast.carrier.get(), SLOT_LOOP);
    PlayPhaseSound(*cast.carrier, SLOT_CLOSE, ability.close_snd, false);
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

    const bool dataPath = clip.find('/') != std::string::npos || clip.find('\\') != std::string::npos;
    std::string file = clip;
    if ( !dataPath && (file.size() < 4 || StriCmp(file.substr(file.size() - 4), ".wav")) )
        file += ".wav";

    const bool played = dataPath
        ? yw->VoiceMessagePlayResourceFile(file, nullptr, 94, false)
        : yw->VoiceMessagePlayFile(file, nullptr, 94, false);
    if ( !played )
        ypa_log_out("Special Ability: voice clip %s not found, skipped.\n", clip.c_str());
}

// Score of a target for an AI Host Station: enemy units in radar view around
// a sector, enemy Host Stations and enemy power stations count extra.
struct AiTarget
{
    int score = 0;
    vec3d pos;
};

AiTarget FindAiTarget(NC_STACK_ypaworld *yw, int owner)
{
    const int width = yw->_mapSize.x;
    const int height = yw->_mapSize.y;
    std::vector<int> cellScore((size_t)std::max(0, width * height), 0);

    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
        {
            cellArea &cell = yw->SectorAt(x, y);
            if ( !cell.IsCanSee(owner) )
                continue;

            int score = 0;
            for (NC_STACK_ypabact *unit : cell.unitsList)
            {
                if ( !IsLiveUnit(unit) || unit->_owner == owner || unit->_owner == 0 ||
                     unit->_bact_type == BACT_TYPES_MISSLE )
                    continue;
                score += unit->_bact_type == BACT_TYPES_ROBO ? 15 : 1;
            }
            if ( cell.owner != owner && cell.owner != 0 && cell.PurposeType == cellArea::PT_POWERSTATION )
                score += 4;
            cellScore[y * width + x] = score;
        }

    AiTarget best;
    for (int y = 1; y < height - 1; y++)
        for (int x = 1; x < width - 1; x++)
        {
            if ( !cellScore[y * width + x] )
                continue;

            int score = 0;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++)
                    score += cellScore[(y + dy) * width + x + dx];

            if ( score > best.score )
            {
                best.score = score;
                best.pos = World::SectorIDToCenterPos3(Common::Point(x, y));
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

        const World::TSpecialAbilityProfile *pick = nullptr;
        for (const World::TSpecialAbilityProfile *ability : yw->GetSpecialAbilitiesFor(owner))
        {
            const int cost = yw->GetSpecialAbilityEnergyCost(*ability);
            if ( ability->ai_cast && yw->GetSpecialAbilityCooldown(owner, ability->id) <= 0 &&
                 AvailableEnergy(yw, robo) >= cost &&
                 robo->_energy - cost >= robo->_energy_max * AI_RESERVE )
            {
                pick = ability;
                break;
            }
        }
        if ( !pick )
            continue;

        const AiTarget target = FindAiTarget(yw, owner);
        if ( target.score >= AI_MIN_SCORE )
            yw->CastSpecialAbility(owner, pick->id, target.pos);
    }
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
                strike.age += _frameTime;
            cast.laserStrikes.erase(
                std::remove_if(cast.laserStrikes.begin(), cast.laserStrikes.end(),
                               [](const TSpecialAbilityCast::TLaserStrike &strike)
                               {
                                   return strike.age >= strike.life;
                               }),
                cast.laserStrikes.end());
        }
        if ( !cast.sanctaImpacts.empty() )
        {
            for (auto impactIt = cast.sanctaImpacts.begin(); impactIt != cast.sanctaImpacts.end(); )
            {
                impactIt->age += _frameTime;
                if ( impactIt->age >= World::SANCTA_CRUX_IMPACT_LIFE )
                    impactIt = cast.sanctaImpacts.erase(impactIt);
                else
                    ++impactIt;
            }
        }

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
            if ( !robo || cast.timer >= ability.duration )
            {
                CloseCast(this, ability, cast);
                break;
            }
            if ( cast.nextWave <= 0 )
            {
                // Same mode order as the renderer: spore_vortex > laser_storm > sancta_crux,
                // otherwise a plain spawner. Scripted profiles already enforce one mode.
                const bool laserMode = !ability.spore_vortex && ability.laser_storm;
                const bool sanctaMode = !ability.spore_vortex && !laserMode && ability.sancta_crux;
                if ( laserMode )
                {
                    const int interval = ability.laser_interval > 0 ? ability.laser_interval : 120;
                    cast.nextWave += std::max(50, interval);
                    TriggerFX(this, ability, World::TChainFXConfig::TRIGGER_ABILITY_PULSE, cast.pos);
                    SpawnLaserStormVolley(this, robo, ability, cast);
                    cast.lastSpawnWave = cast.timer;
                }
                else if ( sanctaMode )
                {
                    const int interval = ability.light_interval > 0 ? ability.light_interval : World::SANCTA_CRUX_DEFAULT_INTERVAL;
                    cast.nextWave += std::max(100, interval);
                    TriggerFX(this, ability, World::TChainFXConfig::TRIGGER_ABILITY_PULSE, cast.pos);
                    SpawnSanctaLightPulse(this, robo, ability, cast);
                    cast.lastSpawnWave = cast.timer;
                }
                else
                {
                    cast.nextWave += ability.spawn_interval > 0 ? ability.spawn_interval : ability.duration + 1;
                    TriggerFX(this, ability, World::TChainFXConfig::TRIGGER_ABILITY_PULSE, cast.pos);
                    const int spawnedBeforeWave = cast.spawned;
                    if ( ability.spawn_total <= 0 || cast.spawned < ability.spawn_total )
                        SpawnWave(this, robo, ability, cast);
                    if ( cast.spawned > spawnedBeforeWave )
                    {
                        cast.lastSpawnWave = cast.timer;
                        if ( ability.spore_vortex )
                            AddFlashLight(cast.pos + ability.spawn_offset, 680, 0.12f, 0.95f, 0.45f, 460);
                    }
                }
            }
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
