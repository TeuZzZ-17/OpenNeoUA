// Gameplay time scale, kamikaze fire latch, debug resources and render-sector limits.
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

// OpenNeoUA: when a Vehicle does not author snd_genesis_pitch, derive a fixed
// Genesis pitch from its energy. The calibration follows the supplied reference
// points exactly and stays monotonic between and beyond them.
int yw_GetAutomaticGenesisPitch(int energy)
{
    struct GenesisPitchPoint
    {
        int energy;
        int pitch;
    };

    static constexpr GenesisPitchPoint points[] = {
        {  9500,  -100 },
        { 18000,  -800 },
        { 28000, -2000 },
    };

    const GenesisPitchPoint *low = &points[0];
    const GenesisPitchPoint *high = &points[1];

    if ( energy > points[1].energy )
    {
        low = &points[1];
        high = &points[2];
    }

    const double span = (double)(high->energy - low->energy);
    const double t = ((double)energy - (double)low->energy) / span;
    const double pitch = (double)low->pitch +
                         t * (double)(high->pitch - low->pitch);

    return (int)std::lround(pitch);
}

float yw_ReadGameplayTimeScale(Common::Ini::Key &key, float fallback)
{
    const std::string value = key.Get<std::string>();
    if ( value.empty() || value.find(',') != std::string::npos )
        return fallback;

    try
    {
        size_t pos = 0;
        const float scale = std::stof(value, &pos);
        if ( value.find_first_not_of(" \t\r\n", pos) != std::string::npos ||
             !isfinite(scale) || scale <= 0.0f )
            return fallback;

        return std::max(GAMEPLAY_MIN_TIME_SCALE, std::min(scale, 1.0f));
    }
    catch (...)
    {
        return fallback;
    }
}

uint32_t yw_ReadNonNegativeDuration(Common::Ini::Key &key,
                                           uint32_t fallback)
{
    const std::string value = key.Get<std::string>();
    if ( value.empty() || value.find(',') != std::string::npos )
        return fallback;

    try
    {
        size_t pos = 0;
        const long long duration = std::stoll(value, &pos, 0);
        if ( value.find_first_not_of(" \t\r\n", pos) != std::string::npos ||
             duration < 0 )
            return fallback;

        return (uint32_t)std::min<long long>(duration,
                                             GAMEPLAY_TIME_SCALE_MAX_DURATION_MS);
    }
    catch (...)
    {
        return fallback;
    }
}

float yw_ReadNonNegativeDistance(Common::Ini::Key &key, float fallback)
{
    const std::string value = key.Get<std::string>();
    if ( value.empty() || value.find(',') != std::string::npos )
        return fallback;

    try
    {
        size_t pos = 0;
        const float distance = std::stof(value, &pos);
        if ( value.find_first_not_of(" \t\r\n", pos) != std::string::npos ||
             !isfinite(distance) || distance < 0.0f )
            return fallback;

        return std::min(distance, ROBO_DEATH_TIME_SCALE_MAX_DISTANCE_LIMIT);
    }
    catch (...)
    {
        return fallback;
    }
}

TimedGameplayScaleProfile yw_GetRoboDeathScaleProfile()
{
    TimedGameplayScaleProfile profile;
    profile.scale = yw_ReadGameplayTimeScale(
        System::IniConf::GameRoboDeathTimeScale, 1.0f);
    profile.durationMs = yw_ReadNonNegativeDuration(
        System::IniConf::GameRoboDeathTimeScaleDuration, 0);
    return profile;
}

bool yw_IsRoboDeathSlowMoEnabled()
{
    const TimedGameplayScaleProfile profile = yw_GetRoboDeathScaleProfile();
    return profile.durationMs > 0 && profile.scale < 1.0f;
}

bool yw_IsKamikazeFireHeld(NC_STACK_ypaworld *yw, TInputState *inpt)
{
    return yw && inpt &&
           (inpt->Buttons.Is(0) ||
            (yw->_mouseGrabbed &&
             World::IsFixedInputShortcutHeld(World::INPUT_BIND_FIRE)));
}

void yw_UpdateKamikazeFireLatch(NC_STACK_ypaworld *yw, TInputState *inpt)
{
    if ( !yw )
        return;

    if ( yw->_isNetGame || !inpt )
    {
        yw->_kamikazeFireInputWasHeld = false;
        yw->_kamikazeFireTimeScaleDrainGid = 0;
        yw->_kamikazeFireTimeScaleHpDrainRemainder = 0.0;
        return;
    }

    const bool fireHeld = yw_IsKamikazeFireHeld(yw, inpt);
    const bool firePressed = fireHeld && !yw->_kamikazeFireInputWasHeld;
    yw->_kamikazeFireInputWasHeld = fireHeld;

    if ( yw->_kamikazeFireTimeScaleDrainGid > 0 )
    {
        NC_STACK_ypabact *latchedUnit =
            yw->FindLiveBactByGid(yw->_kamikazeFireTimeScaleDrainGid);
        float scale = 1.0f;
        float drain = 0.0f;
        if ( latchedUnit && latchedUnit->GetKamikazeFireTimeScale(&scale, &drain) )
            return;

        yw->_kamikazeFireTimeScaleDrainGid = 0;
        yw->_kamikazeFireTimeScaleHpDrainRemainder = 0.0;
    }

    if ( !firePressed || !yw->_userUnit || !yw->_userUnit->getBACT_inputting() )
        return;

    float scale = 1.0f;
    float drain = 0.0f;
    if ( !yw->_userUnit->GetKamikazeFireTimeScale(&scale, &drain) )
        return;

    // One valid player FIRE press permanently arms this runtime sequence. The
    // same input is intentionally left untouched so any normally fireable
    // Weapon/MGUN can still react to the click in its existing User_layer.
    yw->_kamikazeFireTimeScaleDrainGid = yw->_userUnit->_gid;
    yw->_kamikazeFireTimeScaleHpDrainRemainder = 0.0;
}

bool yw_GetActiveKamikazeFireTimeScale(NC_STACK_ypaworld *yw,
                                               float *outScale,
                                               float *outHpDrainPerSecond)
{
    if ( outScale )
        *outScale = 1.0f;
    if ( outHpDrainPerSecond )
        *outHpDrainPerSecond = 0.0f;

    if ( !yw || yw->_isNetGame || yw->_kamikazeFireTimeScaleDrainGid <= 0 )
        return false;

    NC_STACK_ypabact *unit = yw->FindLiveBactByGid(yw->_kamikazeFireTimeScaleDrainGid);
    return unit && unit->GetKamikazeFireTimeScale(outScale, outHpDrainPerSecond);
}

float NC_STACK_ypaworld::GetKamikazeFireHpPerSecond(const NC_STACK_ypabact *bact)
{
    if ( !bact || (int32_t)bact->_gid != _kamikazeFireTimeScaleDrainGid )
        return 0.0f;

    float scale = 1.0f;
    float drainPerSecond = 0.0f;
    if ( !yw_GetActiveKamikazeFireTimeScale(this, &scale, &drainPerSecond) )
        return 0.0f;

    return std::max(drainPerSecond, 0.0f);
}

float yw_GetActiveGameplayTimeScale(NC_STACK_ypaworld *yw)
{
    if ( !yw || yw->_isNetGame )
        return 1.0f;

    float scale = 1.0f;
    if ( yw->HasActiveRoboDeathTimeScale() )
        scale = std::min(scale, yw_GetRoboDeathScaleProfile().scale);

    float fireScale = 1.0f;
    if ( yw_GetActiveKamikazeFireTimeScale(yw, &fireScale, nullptr) )
        scale = std::min(scale, fireScale);

    // Debug acceleration uses the same clock. Authored slow-motion effects
    // still take priority when they are active.
    if ( yw->IsDebugGameplayFastMotionEnabled() && scale >= 1.0f )
        scale = yw->GetDebugGameplayFastMotionPercent() / 100.0f;
    if ( yw->IsDebugGameplaySlowMotionEnabled() )
        scale = std::min(scale, yw->GetDebugGameplaySlowMotionPercent() / 100.0f);

    return scale;
}

void yw_ApplyDebugHostStationResources(NC_STACK_ypaworld *yw)
{
    if ( !yw || !yw->IsDebugHostStationCheatEnabled() )
        return;

    NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(yw->getYW_userHostStation());
    if ( !robo || robo->_energy_max <= 0 )
        return;

    // These are the three player Host Station HUD batteries: main Energy,
    // Genesis/Creation and Move/Teleport. Keep them at their canonical max;
    // no shadow resource pool is introduced for the debug cheat.
    robo->_energy = robo->_energy_max;
    robo->setROBO_battVehicle(robo->_energy_max);
    robo->setROBO_battBeam(robo->_energy_max);
}

void yw_UpdateKamikazeFireTimeScaleHpDrain(NC_STACK_ypaworld *yw,
                                                   int32_t frameTime)
{
    if ( !yw )
        return;

    float scale = 1.0f;
    float drainPerSecond = 0.0f;
    if ( !yw_GetActiveKamikazeFireTimeScale(yw, &scale, &drainPerSecond) ||
         drainPerSecond <= 0.0f )
    {
        yw->_kamikazeFireTimeScaleDrainGid = 0;
        yw->_kamikazeFireTimeScaleHpDrainRemainder = 0.0;
        return;
    }

    // HP drain belongs to the same master game clock as the Kamikaze motion
    // and FX. F4 slows it and F6 pauses it; releasing FIRE still has no effect
    // after activation.
    if ( frameTime <= 0 )
        return;

    NC_STACK_ypabact *unit = yw->FindLiveBactByGid(yw->_kamikazeFireTimeScaleDrainGid);
    if ( !unit || unit->_energy <= 0 || unit->_energy_max <= 0 )
    {
        yw->_kamikazeFireTimeScaleDrainGid = 0;
        yw->_kamikazeFireTimeScaleHpDrainRemainder = 0.0;
        return;
    }

    const double rawDrain = (double)drainPerSecond *
                            ((double)frameTime / 1000.0);
    yw->_kamikazeFireTimeScaleHpDrainRemainder += rawDrain;

    const int energyDrain = (int)yw->_kamikazeFireTimeScaleHpDrainRemainder;
    if ( energyDrain <= 0 )
        return;

    yw->_kamikazeFireTimeScaleHpDrainRemainder -= energyDrain;

    if ( energyDrain >= unit->_energy )
    {
        // Detonate while the carrier is still alive so the shared Kamikaze
        // payload path runs before the generic zero-energy death lifecycle.
        if ( unit->TriggerKamikazeDetonation(nullptr) )
        {
            yw->_kamikazeFireTimeScaleDrainGid = 0;
            yw->_kamikazeFireTimeScaleHpDrainRemainder = 0.0;
        }
        return;
    }

    unit->_energy -= energyDrain;
}

// A vehicle of its own: not an empty slot, a Host Station, a gun or a Mimic shell.
bool yw_IsRealVehicle(const World::TVhclProto &proto)
{
    return !proto.is_mimic && proto.model_id != BACT_TYPES_NOPE &&
           proto.model_id != BACT_TYPES_ROBO && proto.model_id != BACT_TYPES_GUN;
}

int yw_SelectMimicVehicleID(const std::vector<World::TVhclProto> &protos, int shellVehicleId)
{
    if ( shellVehicleId <= 0 || (size_t)shellVehicleId >= protos.size() )
        return 0;

    const World::TVhclProto &shell = protos[shellVehicleId];
    if ( !shell.is_mimic )
        return 0;

    // OpenNeoUA: Mimic candidates are derived from the current level's canonical
    // vehicle availability masks, removing the need for a manually authored list.
    // A Mimic can therefore only disguise itself as a real vehicle
    // enabled somewhere in this level. Host Stations, Guns/modules and other
    // Mimics are shells/technical units, so they are never disguise candidates.
    std::vector<int16_t> validIds;
    validIds.reserve(protos.size());

    for (size_t vehicleId = 1; vehicleId < protos.size(); ++vehicleId)
    {
        if ((int)vehicleId == shellVehicleId)
            continue;

        const World::TVhclProto &candidate = protos[vehicleId];
        if ( candidate.disable_enable_bitmask == 0 || !yw_IsRealVehicle(candidate) )
            continue;

        validIds.push_back((int16_t)vehicleId);
    }

    if ( validIds.empty() )
        return 0;

    size_t randomIndex = (size_t)(rand() % (int)validIds.size());
    return validIds[randomIndex];
}

int32_t yw_ClampRenderSectors(int32_t sectors)
{
    if (sectors < 3)
        sectors = 3;
    if (sectors > YW_RENDER_SECTORS_MAX)
        sectors = YW_RENDER_SECTORS_MAX;
    // The render window is centered on the viewer and must have an odd side
    // count. Even values are rounded down to the nearest valid window.
    if ((sectors & 1) == 0)
        sectors -= 1;

    return sectors;
}

int32_t yw_RenderSectorsToNormalVizLimit(int32_t sectors)
{
    const int32_t normalized = yw_ClampRenderSectors(sectors);

    // _renderSectors is an internal centered sector-window width derived from
    // Sky Horizon Distance. Keep a conservative camera-space visibility budget
    // so outer safety sectors are prepared correctly even with camera offsets,
    // tall assets and large bounds.
    const int32_t requested =
        (int32_t)((normalized + 1) * World::CVSectorLength);
    const int32_t safeMaximum =
        (int32_t)GFX::WORLD_FAR_CLIP - (int32_t)World::CVSectorLength;

    return std::min(requested, safeMaximum);
}

void yw_ApplyNucleusViewDistanceOverrides(NC_STACK_ypaworld *yw)
{
    int32_t v = 0;
    bool b = false;

    if (yw_ParseOptionalInt(System::IniConf::GfxSkyHeight.Get<std::string>(), &v))
        yw->_skyHeight = v;
    if (yw_ParseOptionalBool(System::IniConf::GfxSkyRender.Get<std::string>(), &b))
        yw->_skyRender = b;

    // Sky Horizon Distance is the single public draw-distance control.
    yw->UpdateSkyHorizonRenderSectors();

    yw->SetHideMapBorderWalls(System::IniConf::GfxHideMapBorderWalls.Get<bool>());
}
