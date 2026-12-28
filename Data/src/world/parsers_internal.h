// Value helpers shared by the script parser files (parsers_*.cpp).
// Not part of the public parser API: include it only from those files.
#ifndef WORLD_PARSERS_INTERNAL_H_INCLUDED
#define WORLD_PARSERS_INTERNAL_H_INCLUDED

#include <string>
#include <vector>
#include "parsers.h"

namespace World
{
namespace Parsers
{

int ParsePositiveIntOrZero(const std::string &value);
// Owner number for an 8-bit faction mask: 0..7, or -1 (logged) for anything else.
int ParseFactionIndex(const std::string &key, const std::string &value);
float ParseBuildingTime(const std::string &value);
void ParseSoundPitchRange(const std::string &value, TVhclSound &sound);
// snd_<event>_*, pal_<event>_* and shk_<event>_* keys of one event. False = not one of them.
bool ParseSoundEventParam(ScriptParser::Parser &parser, const std::string &eventName,
                          const std::string &p1, const std::string &p2, TVhclSound &sound);
float ParseNonNegativeIniFloatOrZero(const std::string &value);
bool ParseAbsoluteOrPercent(const std::string &value,
                            TAbsoluteOrPercent &out,
                            float maxPercent = 100.0f);
float ParseMalusPercent(const std::string &value);
float ParseSignedPitchPercent(const std::string &value);
float ParseNormalizedOrPercent(const std::string &value);
bool ParseSmartVPList(const std::string &value, std::vector<int16_t> &out);
float Clamp01(float value);
float NonNegativeFiniteOrZero(float value);
// at_death_spawn_* keys: one reader for Vehicles and Debuffs. False = not one of these keys.
bool ParseDeathSpawnParam(ScriptParser::Parser &parser,
                          const std::string &p1,
                          const std::string &p2,
                          TDeathSpawnConfig &out);
int NonNegativeFiniteMilliseconds(ScriptParser::Parser &parser,
                                  const std::string &value);
float ClampRecoilMultiplier(float value);
float ClampProjectileVisualMotionRadius(float value);
// Script defaults of one snd_/pal_/shk_ event package (palette 1 for 1000 ms,
// shake 1 for 1000 ms on 0.2|0.2|0.2 with mute 0.02) before its keys are read.
void InitSoundFXDefaults(World::TVhclSound &snd, int defaultVolume);
int ClampSectorPower(int power);
bool IsUsableScriptText(const std::string &text);
void ResetVehicleScaleFX(TVhclProto *vhcl);
bool ReadTuple(const std::string &key,
               const std::string &value,
               size_t count,
               std::string *parts);
// <snd|pal|shk>_<event>_fade_inout = in|out (milliseconds, 0 = no fade). A wrong
// shape is logged and leaves fadeIn/fadeOut untouched; negative parts become 0.
bool ParseFadeInOut(ScriptParser::Parser &parser,
                    const std::string &key,
                    const std::string &value,
                    int &fadeIn,
                    int &fadeOut);
void ParseDebuffLink(ScriptParser::Parser &parser, const std::string &value,
                     int32_t firstValidId, int32_t disabledId,
                     int32_t &id, std::string &name);
bool ParseVPScaleParam(ScriptParser::Parser &parser,
                       const std::string &prefix,
                       const std::string &p1,
                       const std::string &p2,
                       vec3d &scale);
bool ParseVPSpinParam(ScriptParser::Parser &parser,
                      const std::string &prefix,
                      const std::string &p1,
                      const std::string &p2,
                      vec3d &spin);
float ParseFiniteFloatOrFallback(ScriptParser::Parser &parser,
                                 const std::string &value,
                                 float fallback);
bool ParseVPRotationParam(ScriptParser::Parser &parser,
                          const std::string &prefix,
                          const std::string &p1,
                          const std::string &p2,
                          vec3d &rotation);
bool ParseExternalVisualParam(const std::string &p1,
                              const std::string &p2,
                              const std::string &prefix,
                              World::TExternalVisualSet &visuals);
bool ParseScriptIntRange(const std::string &value, int &minValue, int &maxValue);
bool ParseScriptFloatRange(const std::string &value, float &minValue, float &maxValue);
bool ParseOrbiterParam(const std::string &p1, const std::string &p2,
                       TWeaponOrbiterConfig &orbiter);
bool ParseNumWeaponsRange(const std::string &value,
                          int &minCount,
                          int &maxCount);
bool ParseMimicEnergyCostRange(const std::string &value,
                               int &minCost,
                               int &maxCost);
// Unified particle_fx_* keys for Vehicles, Weapons and Buildings.
bool ParseParticleFXParam(ScriptParser::Parser &parser,
                          const std::string &p1,
                          const std::string &p2,
                          World::TParticleFXConfig &config);
bool ParseTintParam(ScriptParser::Parser &parser,
                    const std::string &paramName,
                    const std::string &p1,
                    const std::string &p2,
                    TVisualTint &tint,
                    bool invalidFallsBackToNeutral = false);
bool ParseBoundedIntegerParam(const std::string &paramName,
                              const std::string &p1,
                              const std::string &p2,
                              int minValue,
                              int maxValue,
                              int fallback,
                              int &value);
float ParseBoundedPositiveFiniteOrZero(ScriptParser::Parser &parser,
                                        const std::string &value,
                                        float maximum);
float ParseBoundedNonNegativeFiniteOrFallback(
    ScriptParser::Parser &parser, const std::string &value,
    float maximum, float fallback);
bool ParseTracerParam(ScriptParser::Parser &parser,
                            const std::string &p1,
                            const std::string &p2,
                            World::TWeaponTracerConfig &config,
                            const std::string &prefix);
void ParseDecalSizeOverride(const char *key, const std::string &value,
                            TDecalSizeOverride &out);
// crater_radius / crater_depth / crater_rim of a weapon or a vehicle. Returns
// false when p1 is none of the three keys. A bad value switches the crater off.
bool ParseCraterParam(const std::string &p1, const std::string &p2, TCraterConfig &crater);
int ParseBruchEffectBlock(ScriptParser::Parser &parser, TVhclProto *profile);
int ParseVehicleChainFXBlock(ScriptParser::Parser &parser, TVhclProto *vhcl);
int ParseWeaponChainFXBlock(ScriptParser::Parser &parser, TWeapProto *wpn);
int ParseSuperItemChainFXBlock(ScriptParser::Parser &parser, TSuperItemProfile *profile);
int ParseSpecialAbilityChainFXBlock(ScriptParser::Parser &parser, TSpecialAbilityProfile *profile);
bool IsMimicVehicleShellParam(const std::string &p1);
float ParseFiniteCollisionFloat(ScriptParser::Parser &parser,
                                const std::string &value);
bool ParseCompoundCollisionParameter(
 ScriptParser::Parser &parser, const std::string &p1,
 const std::string &p2, rbcolls &coll, int32_t &collID);


// Branches that several script scopes (vehicle, weapon, building, level) read the same way.
void ParseFactionMaskBit(const std::string &key, const std::string &value, uint8_t &mask, bool enable);
std::string UnderscoresToSpaces(const std::string &value);
void ParseProductionCost(ScriptParser::Parser &parser, const std::string &value, int &cost, bool &defined);
void ParseUpgradeCost(ScriptParser::Parser &parser, int64_t &cost, bool &defined);
void ParseDefinedFloat(ScriptParser::Parser &parser, const std::string &value, float &out, bool &defined);
void LoadWireframe(NC_STACK_skeleton *&wireframe, const std::string &name);
int32_t ParseInt32IdOrMinusOne(ScriptParser::Parser &parser, const std::string &value);
int ParseStolPositiveOrZero(ScriptParser::Parser &parser, const std::string &value);
float ParseStofPositiveOrZero(ScriptParser::Parser &parser, const std::string &value);
// "type_model_x_y_z[_accel]". False = bad data; an entry with an unknown type stays in the list.
bool ParseDestFX(ScriptParser::Parser &parser, const std::string &value, std::vector<DestFX> &out);

// "track[_minDelay[_maxDelay]]": delays left out are 0.
template <class TTrack, class TDelay>
void ParseTrackWithDelays(ScriptParser::Parser &parser, Stok &stok, TTrack &track, TDelay &minDelay, TDelay &maxDelay)
{
    minDelay = 0;
    maxDelay = 0;

    std::string val;
    stok.GetNext(&val);

    track = parser.stol(val, nullptr, 0);
    if ( stok.GetNext(&val) )
    {
        minDelay = parser.stol(val, nullptr, 0);

        if ( stok.GetNext(&val) )
            maxDelay = parser.stol(val, nullptr, 0);
    }
}

}
}

#endif
