// Chain FX block parser.
#include "parsers.h"
#include "../fmtlib/core.h"
#include "../fmtlib/printf.h"
#include "game/yw.h"
#include "game/yparobo.h"
#include "game/ypaflyer.h"
#include "game/ypacar.h"
#include "common/glyph_key.h"
#include "common/log.h"
#include "common/utils.h"
#include "../system/inivals.h"
#include "spin.h"
#include "tools.h"
#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <limits>
#include "parsers_internal.h"
#include "world/parsers_fx_parts.h"

namespace World {
namespace Parsers {
static const char *ChainFXContextName(ChainFXParseContext context)
{
    if ( context == CHAIN_FX_WEAPON )
        return "weapon";
    if ( context == CHAIN_FX_SUPERITEM )
        return "SuperItem";
    if ( context == CHAIN_FX_ABILITY )
        return "Special Ability";
    return "vehicle";
}

static World::TChainFXConfig::Trigger ParseChainFXTrigger(const std::string &name,
                                                          ChainFXParseContext context)
{
    if ( context == CHAIN_FX_WEAPON )
    {
        if ( !StriCmp(name, "detonate") )
            return World::TChainFXConfig::TRIGGER_DETONATE;

        if ( !StriCmp(name, "impact_world") )
            return World::TChainFXConfig::TRIGGER_IMPACT_WORLD;

        // Weapon fired: spawns at the muzzle when the projectile or beam starts.
        if ( !StriCmp(name, "launch") )
            return World::TChainFXConfig::TRIGGER_LAUNCH;
    }
    else if ( context == CHAIN_FX_SUPERITEM )
    {
        if ( !StriCmp(name, "detonate") )
            return World::TChainFXConfig::TRIGGER_DETONATE;
    }
    else if ( context == CHAIN_FX_ABILITY )
    {
        if ( !StriCmp(name, "cast") )
            return World::TChainFXConfig::TRIGGER_ABILITY_CAST;
        if ( !StriCmp(name, "open") )
            return World::TChainFXConfig::TRIGGER_ABILITY_OPEN;
        if ( !StriCmp(name, "pulse") )
            return World::TChainFXConfig::TRIGGER_ABILITY_PULSE;
        if ( !StriCmp(name, "close") )
            return World::TChainFXConfig::TRIGGER_ABILITY_CLOSE;
    }
    else
    {
        // OpenNeoUA: destroyed = killed on the ground, air_destroyed = killed
        // in flight. The old crash/destroyed words are gone without aliases:
        // unknown triggers warn and the block is ignored.
        if ( !StriCmp(name, "air_destroyed") )
            return World::TChainFXConfig::TRIGGER_AIR_DESTROYED;

        if ( !StriCmp(name, "destroyed") )
            return World::TChainFXConfig::TRIGGER_DESTROYED;
    }

    return World::TChainFXConfig::TRIGGER_NONE;
}

// "a|b" lists several triggers for one block. Any empty, unknown or
// context-invalid name rejects the whole list; repeated names count once.
static bool ParseChainFXTriggerList(const std::string &value,
                                    ChainFXParseContext context,
                                    std::vector<World::TChainFXConfig::Trigger> &triggers)
{
    triggers.clear();

    size_t start = 0;
    while ( true )
    {
        const size_t sep = value.find('|', start);
        const std::string name = value.substr(
            start, sep == std::string::npos ? std::string::npos : sep - start);

        const World::TChainFXConfig::Trigger trigger = ParseChainFXTrigger(name, context);
        if ( trigger == World::TChainFXConfig::TRIGGER_NONE )
            return false;

        if ( std::find(triggers.begin(), triggers.end(), trigger) == triggers.end() )
            triggers.push_back(trigger);

        if ( sep == std::string::npos )
            return true;

        start = sep + 1;
    }
}

static World::TChainFXConfig::Mode ParseChainFXMode(const std::string &name)
{
    if ( !StriCmp(name, "visual") )
        return World::TChainFXConfig::MODE_VISUAL;

    if ( !StriCmp(name, "physical") )
        return World::TChainFXConfig::MODE_BRUCH;

    return World::TChainFXConfig::MODE_VISUAL;
}

// Chain FX offset_xyz / launch_xyz = x|y|z. Every axis is a fixed value or an
// inclusive "min~max" range ("|" already separates the axes). Invalid text
// falls back to a fixed 0 on all axes so the block stays vanilla-safe and loadable.
static void ParseChainFXRangeTuple(const std::string &key,
                                   const std::string &value,
                                   vec3d &minValue,
                                   vec3d &maxValue)
{
    std::string axis[3];
    float parsedMin[3] = {0.0f, 0.0f, 0.0f};
    float parsedMax[3] = {0.0f, 0.0f, 0.0f};
    bool valid = World::SplitTupleValue(value, 3, axis);
    for (int i = 0; valid && i < 3; i++)
        valid = World::ParseFloatRangeValue(axis[i], parsedMin[i], parsedMax[i]);

    if ( valid )
    {
        minValue = vec3d(parsedMin[0], parsedMin[1], parsedMin[2]);
        maxValue = vec3d(parsedMax[0], parsedMax[1], parsedMax[2]);
        return;
    }

    minValue = vec3d(0.0, 0.0, 0.0);
    maxValue = vec3d(0.0, 0.0, 0.0);
    ypa_log_out("WARNING: invalid begin_fx %s '%s', using 0|0|0\n",
                key.c_str(), value.c_str());
}

class ChainFXPhysicalSoundParser final : public FxParser
{
public:
    explicit ChainFXPhysicalSoundParser(World::TChainFXPhysical &physical) : _physical(physical) {}

    int Parse(ScriptParser::Parser &parser, const std::string &key, const std::string &value)
    {
        return ParseSndFX(parser, key, value);
    }

protected:
    TVhclSound *GetSndFxByName(const std::string &name) override
    {
        if ( !StriCmp(name, "normal") )
            return &_physical.sounds[TVhclProto::SND_NORMAL];
        if ( !StriCmp(name, "goingdown") )
            return &_physical.sounds[TVhclProto::SND_GODOWN];
        if ( !StriCmp(name, "explode") )
            return &_physical.sounds[TVhclProto::SND_EXPLODE];
        return nullptr;
    }

private:
    World::TChainFXPhysical &_physical;
};

int ParseChainFXBlock(ScriptParser::Parser &parser,
                             std::vector<World::TChainFXConfig> *out,
                             ChainFXParseContext context)
{
    const bool profile = context == CHAIN_FX_BRUCH;
    World::TChainFXConfig::Mode mode = World::TChainFXConfig::MODE_VISUAL;
    bool hasPhysicsFields = false;
    bool hasExplicitMode = false;
    int bruchId = 0;
    bool hasBruchId = false;
    bool hasLaunch = false;
    bool legacyPhysical = false;
    float startSize = 1.0;
    float midSize = 0.0;
    float endSize = 0.0;
    bool hasMidSize = false;
    bool hasEndSize = false;
    int countMin = 1;
    int countMax = 1;
    // Offset accepts a fixed value or a min~max range rolled for each instance.
    vec3d offsetMin = vec3d(0.0, 0.0, 0.0);
    vec3d offsetMax = vec3d(0.0, 0.0, 0.0);
    vec3d launchMin = vec3d(0.0, 0.0, 0.0);
    vec3d launchMax = vec3d(0.0, 0.0, 0.0);
    vec3d spin = vec3d(0.0, 0.0, 0.0);
    int duration = 0;
    int fadeIn = 0;
    int fadeOut = 0;
    std::vector<World::TChainFXVisual> visuals;
    World::TVisualTint visualTint;
    bool hasVisualTint = false;
    int physicalVehicle = 0;
    bool hasPhysicalVehicleKey = false;
    std::shared_ptr<World::TChainFXPhysical> physical(new World::TChainFXPhysical());
    for (World::TVhclSound &sound : physical->sounds)
        InitSoundFXDefaults(sound, 120);
    ChainFXPhysicalSoundParser physicalSounds(*physical);
    bool hasInlinePhysicalKey = false;
    bool hasOffset = false;
    bool invalidInlinePhysical = false;
    bool randomRotation = false;
    std::vector<World::TChainFXConfig::Trigger> triggers;
    bool hasTrigger = false;
    bool badTrigger = false;
    bool badMode = false;

    // One stored config per trigger: runtime code keeps matching a single trigger.
    auto pushPerTrigger = [&](World::TChainFXConfig chain)
    {
        for (World::TChainFXConfig::Trigger trigger : triggers)
        {
            chain.trigger = trigger;
            out->push_back(chain);
        }
    };

    std::string p1;
    std::string p2;

    while ( parser.ReadLine(&p1) )
    {
        size_t line_start = p1.find(";#!");
        if (line_start != std::string::npos)
            p1 = p1.substr(line_start + 3);

        size_t line_end = p1.find_first_of(";\n\r");
        if (line_end != std::string::npos)
            p1.erase(line_end);

        Stok stok(p1, "= \t");
        if ( !stok.GetNext(&p1) )
            continue;

        p2.clear();
        stok.GetNext(&p2);

        if ( !StriCmp(p1, "end") )
        {
            if ( badTrigger || badMode )
                return ScriptParser::RESULT_OK;

            if ( !profile && !hasTrigger )
            {
                ypa_log_out("WARNING: begin_fx without trigger ignored for %s prototype\n",
                            ChainFXContextName(context));
                return ScriptParser::RESULT_OK;
            }

            if ( !hasEndSize )
                endSize = 0.0;

            if ( hasBruchId && !hasExplicitMode )
                mode = World::TChainFXConfig::MODE_BRUCH;
            if ( hasBruchId && mode != World::TChainFXConfig::MODE_BRUCH )
                return ScriptParser::RESULT_OK;

            if ( mode == World::TChainFXConfig::MODE_VISUAL )
            {
                if ( duration > 0 && !visuals.empty() )
                {
                    World::TChainFXConfig chain;
                    chain.mode = mode;
                    chain.random_rotation = randomRotation;
                    chain.count_min = countMin;
                    chain.count_max = countMax;
                    chain.offset_min = offsetMin;
                    chain.offset_max = offsetMax;
                    chain.spin = spin;
                    chain.start_size = startSize;
                    chain.mid_size = midSize;
                    chain.end_size = endSize;
                    chain.has_mid_size = hasMidSize;
                    chain.duration = duration;
                    chain.fade_in = fadeIn;
                    chain.fade_out = fadeOut;
                    // One tint applies to every visual, regardless of its position in the block.
                    for (World::TChainFXVisual &visual : visuals)
                    {
                        visual.tint = visualTint;
                        visual.has_tint = hasVisualTint;
                    }
                    chain.visuals = std::move(visuals);
                    if ( profile )
                        out->push_back(std::move(chain));
                    else
                        pushPerTrigger(chain);
                }
            }
            if ( mode == World::TChainFXConfig::MODE_BRUCH || (profile && hasPhysicsFields) )
            {
                const bool hasPositiveVP = std::find_if(
                    physical->vp_models.begin(), physical->vp_models.end(),
                    [](int16_t vp) { return vp > 0; }) != physical->vp_models.end();
                const bool vpPairsValid =
                    physical->vp_impacts.empty() ||
                    physical->vp_impacts.size() == physical->vp_models.size() ||
                    (physical->vp_models.empty() && physical->vp_impacts.size() == 1);

                if ( !profile && !legacyPhysical )
                {
                    if ( bruchId > 0 && !hasInlinePhysicalKey && !hasPhysicalVehicleKey &&
                         duration == 0 && !hasMidSize && !hasEndSize && startSize == 1.0f &&
                         fadeIn == 0 && fadeOut == 0 && !hasVisualTint && !World::Spin::HasStrength(spin) )
                    {
                        World::TChainFXConfig chain;
                        chain.mode = mode;
                        chain.bruch_id = bruchId;
                        chain.random_rotation = randomRotation;
                        chain.count_min = countMin;
                        chain.count_max = countMax;
                        chain.offset_min = offsetMin;
                        chain.offset_max = offsetMax;
                        chain.launch_min = launchMin;
                        chain.launch_max = launchMax;
                        chain.has_launch = hasLaunch;
                        pushPerTrigger(chain);
                    }
                    else
                        ypa_log_out("WARNING: begin_fx bruch requires bruch_id and emission fields only; block ignored\n");
                }
                else if ( physicalVehicle > 0 && !hasInlinePhysicalKey && !hasLaunch && !hasBruchId )
                {
                    World::TChainFXConfig chain;
                    chain.mode = mode;
                    chain.random_rotation = randomRotation;
                    chain.count_min = countMin;
                    chain.count_max = countMax;
                    chain.offset_min = offsetMin;
                    chain.offset_max = offsetMax;
                    chain.bruch_id = physicalVehicle;
                    pushPerTrigger(chain);
                }
                else if ( hasPhysicalVehicleKey || hasOffset || hasBruchId )
                {
                    ypa_log_out("WARNING: begin_fx physical mixes legacy and inline keys; block ignored\n");
                }
                else if ( !vpPairsValid )
                {
                    if ( profile )
                        return ScriptParser::RESULT_BAD_DATA;
                    ypa_log_out("WARNING: begin_fx physical vp_model/vp_impact list sizes differ; block ignored\n");
                }
                else if ( !invalidInlinePhysical &&
                          physical->mass > 0.0f && physical->radius > 0.0f &&
                          (hasPositiveVP || !physical->mesh3ds.empty() ||
                           !physical->base_model.empty()) )
                {
                    World::TChainFXConfig chain;
                    chain.mode = World::TChainFXConfig::MODE_BRUCH;
                    chain.random_rotation = randomRotation;
                    chain.count_min = countMin;
                    chain.count_max = countMax;
                    chain.launch_min = launchMin;
                    chain.launch_max = launchMax;
                    chain.has_launch = hasLaunch;
                    chain.physical_inline = physical;
                    if ( profile )
                        out->push_back(chain);
                    else
                        pushPerTrigger(chain);
                }
                else if ( profile )
                    return ScriptParser::RESULT_BAD_DATA;
                else
                    ypa_log_out("WARNING: incomplete or invalid begin_fx physical fragment ignored\n");
            }

            return ScriptParser::RESULT_OK;
        }

        if ( badMode )
            continue;

        if ( profile && (!StriCmp(p1, "mode") || !StriCmp(p1, "trigger") ||
                         !StriCmp(p1, "count") || !StriCmp(p1, "offset_xyz") ||
                         !StriCmp(p1, "launch_xyz") || !StriCmp(p1, "random_rotation") ||
                         !StriCmp(p1, "bruch_id") || !StriCmp(p1, "physical_vehicle")) )
            return ScriptParser::RESULT_BAD_DATA;

        if ( !StriCmp(p1, "mode") )
        {
            hasExplicitMode = true;
            if ( !StriCmp(p2, "visual") || !StriCmp(p2, "physical") )
            {
                mode = ParseChainFXMode(p2);
                legacyPhysical = !StriCmp(p2, "physical");
                if ( (context == CHAIN_FX_SUPERITEM || context == CHAIN_FX_ABILITY) &&
                     mode != World::TChainFXConfig::MODE_VISUAL )
                {
                    ypa_log_out("WARNING: %s begin_fx supports only visual mode; block ignored\n",
                                ChainFXContextName(context));
                    badMode = true;
                }
            }
            else
            {
                ypa_log_out("WARNING: Unknown begin_fx mode '%s' ignored\n", p2.c_str());
                badMode = true;
            }
        }
        else if ( !StriCmp(p1, "trigger") )
        {
            hasTrigger = true;
            if ( !ParseChainFXTriggerList(p2, context, triggers) )
            {
                ypa_log_out("WARNING: Unknown or unsupported begin_fx trigger '%s' ignored\n", p2.c_str());
                badTrigger = true;
            }
        }
        else if ( !StriCmp(p1, "start_size") )
            startSize = parser.stof(p2, nullptr);
        else if ( !StriCmp(p1, "mid_size") )
        {
            size_t parsed = 0;
            const float value = parser.stof(p2, &parsed);
            if ( parsed == p2.size() && std::isfinite(value) && value >= 0.0f )
            {
                midSize = value;
                hasMidSize = true;
            }
            else
            {
                ypa_log_out("WARNING: Invalid begin_fx mid_size '%s'; using linear start_size -> end_size fallback\n",
                            p2.c_str());
                hasMidSize = false;
            }
        }
        else if ( !StriCmp(p1, "end_size") )
        {
            endSize = parser.stof(p2, nullptr);
            hasEndSize = true;
        }
        else if ( !StriCmp(p1, "duration") )
            duration = parser.stol(p2, nullptr, 0);
        else if ( !StriCmp(p1, "fade_inout") )
        {
            std::string fade[2];
            if ( ReadTuple(p1, p2, 2, fade) )
            {
                fadeIn = NonNegativeFiniteMilliseconds(parser, fade[0]);
                fadeOut = NonNegativeFiniteMilliseconds(parser, fade[1]);
            }
        }
        else if ( !StriCmp(p1, "count") )
        {
            if ( context == CHAIN_FX_SUPERITEM )
            {
                countMin = 1;
                countMax = 1;
                ypa_log_out("WARNING: SuperItem begin_fx does not support count; using 1\n");
            }
            else if ( !World::ParsePositiveIntRangeValue(p2, 32, countMin, countMax) )
            {
                countMin = 1;
                countMax = 1;
                ypa_log_out("WARNING: invalid begin_fx count '%s', using 1\n", p2.c_str());
            }
        }
        else if ( !StriCmp(p1, "offset_xyz") )
        {
            hasOffset = true;
            ParseChainFXRangeTuple(p1, p2, offsetMin, offsetMax);
        }
        else if ( !StriCmp(p1, "launch_xyz") )
        {
            hasLaunch = true;
            ParseChainFXRangeTuple(p1, p2, launchMin, launchMax);
        }
        else if ( ParseVPSpinParam(parser, "", p1, p2, spin) )
        {
        }
        else if ( !StriCmp(p1, "vp_model") )
        {
            hasInlinePhysicalKey = true;
            if ( profile || mode == World::TChainFXConfig::MODE_BRUCH )
            {
                if ( p2 == "0" )
                    physical->vp_models.assign(1, 0);
                else if ( !World::ParsePositiveInt16ListValue(p2, physical->vp_models, 32) )
                {
                    physical->vp_models.clear();
                    invalidInlinePhysical = true;
                    if ( !profile )
                        ypa_log_out("WARNING: invalid begin_fx physical vp_model list '%s'\n",
                                    p2.c_str());
                }
                if ( !profile )
                    continue;

                // In a reusable profile a VP list supplies the ordered visual frames
                // and, when physics is authored, the random body choices.
                for (int16_t model : physical->vp_models)
                {
                    World::TChainFXVisual visual;
                    visual.vp = model;
                    visuals.push_back(visual);
                }
                continue;
            }

            const long model = parser.stol(p2, nullptr, 0);
            World::TChainFXVisual visual;
            visual.vp = model;
            visuals.push_back(visual);
        }
        else if ( !StriCmp(p1, "3ds_model") )
        {
            hasInlinePhysicalKey = true;
            physical->mesh3ds = p2;
            if ( !visuals.empty() &&
                 (visuals.back().vp > 0 || !visuals.back().basePath.empty()) &&
                 visuals.back().mesh3ds.empty() )
                visuals.back().mesh3ds = p2;
            else
            {
                World::TChainFXVisual visual;
                visual.mesh3ds = p2;
                visuals.push_back(visual);
            }
        }
        else if ( !StriCmp(p1, "base_model") )
        {
            hasInlinePhysicalKey = true;
            physical->base_model = p2;
            if ( !visuals.empty() && visuals.back().vp > 0 &&
                 visuals.back().mesh3ds.empty() && visuals.back().basePath.empty() )
                visuals.back().basePath = p2;
            else
            {
                World::TChainFXVisual visual;
                visual.basePath = p2;
                visuals.push_back(visual);
            }
        }
        else if ( !StriCmp(p1, "tint") )
        {
            if ( profile || mode == World::TChainFXConfig::MODE_BRUCH )
            {
                hasInlinePhysicalKey = true;
                ParseTintParam(parser, "tint", p1, p2, physical->tint, true);
                if ( !profile )
                    continue;
            }
            ParseTintParam(parser, "tint", p1, p2, visualTint, true);
            hasVisualTint = true;
        }
        else if ( !StriCmp(p1, "vp_impact") )
        {
            hasPhysicsFields = true;
            hasInlinePhysicalKey = true;
            if ( !World::ParseNonNegativeInt16ListValue(p2, physical->vp_impacts, 32) )
            {
                physical->vp_impacts.clear();
                invalidInlinePhysical = true;
                ypa_log_out("WARNING: invalid begin_fx physical vp_impact list '%s'\n",
                            p2.c_str());
            }
        }
        else if ( !StriCmp(p1, "scale") )
        {
            hasPhysicsFields = true;
            hasInlinePhysicalKey = true;
            physical->visual_scale = ParseVPScaleValue(parser, p2);
        }
        else if ( !StriCmp(p1, "impact_energy") )
        {
            hasPhysicsFields = true;
            hasInlinePhysicalKey = true;
            const int damage = parser.stol(p2, nullptr, 0);
            physical->impact_energy = damage > 0 ? damage : 0;
        }
        else if ( !StriCmp(p1, "impact_energy_radius") )
        {
            hasPhysicsFields = true;
            hasInlinePhysicalKey = true;
            physical->impact_energy_radius = NonNegativeFiniteOrZero(parser.stof(p2, nullptr));
        }
        else if ( !StriCmp(p1, "lifetime") )
        {
            hasPhysicsFields = true;
            hasInlinePhysicalKey = true;
            int lifetimeMin = 0;
            int lifetimeMax = 0;
            if ( World::ParseIntRangeValue(p2, lifetimeMin, lifetimeMax) &&
                 lifetimeMin > 0 && lifetimeMax > 0 )
            {
                physical->lifetime_min = lifetimeMin;
                physical->lifetime_max = lifetimeMax;
            }
            else
            {
                physical->lifetime_min = 30000;
                physical->lifetime_max = 30000;
                ypa_log_out("WARNING: invalid begin_fx physical lifetime '%s'; using 30000 ms\n",
                            p2.c_str());
            }
        }
        else if ( !StriCmp(p1, "follow_carcass") )
        {
            hasPhysicsFields = true;
            hasInlinePhysicalKey = true;
            physical->follow_carcass = StrGetBool(p2);
        }
        else if ( !StriCmp(p1, "mass") || !StriCmp(p1, "airconst") ||
                  !StriCmp(p1, "force") || !StriCmp(p1, "maxrot") ||
                  !StriCmp(p1, "radius") )
        {
            hasPhysicsFields = true;
            hasInlinePhysicalKey = true;
            size_t parsed = 0;
            const float value = parser.stof(p2, &parsed);
            const bool valid = parsed == p2.size() && std::isfinite(value) &&
                               (value > 0.0f ||
                                ((!StriCmp(p1, "airconst") || !StriCmp(p1, "force") ||
                                  !StriCmp(p1, "maxrot")) && value == 0.0f));
            if ( !valid )
            {
                if ( !StriCmp(p1, "mass") || !StriCmp(p1, "radius") )
                    invalidInlinePhysical = true;
                ypa_log_out("WARNING: invalid begin_fx physical %s '%s'\n",
                            p1.c_str(), p2.c_str());
            }
            else if ( !StriCmp(p1, "mass") )
                physical->mass = value;
            else if ( !StriCmp(p1, "airconst") )
                physical->airconst = value;
            else if ( !StriCmp(p1, "force") )
                physical->force = value;
            else if ( !StriCmp(p1, "maxrot") )
                physical->maxrot = value;
            else
                physical->radius = value;
        }
        else if ( p1.compare(0, 4, "snd_") == 0 ||
                  p1.compare(0, 4, "pal_") == 0 ||
                  p1.compare(0, 4, "shk_") == 0 )
        {
            hasPhysicsFields = true;
            hasInlinePhysicalKey = true;
            std::string soundValue = p2;
            if ( p1.size() >= 7 && p1.compare(p1.size() - 7, 7, "_sample") == 0 )
            {
                std::string normalized;
                if ( !uaNormalizeDataAssetPath(p2, &normalized, true) )
                {
                    ypa_log_out("WARNING: invalid begin_fx sound path '%s'; sample ignored\n",
                                p2.c_str());
                    continue;
                }
                // The existing sound loader already uses data: as its root.
                soundValue = normalized.substr(5);
            }
            const int result = physicalSounds.Parse(parser, p1, soundValue);
            if ( result != ScriptParser::RESULT_OK )
                return result;
        }
        else if ( !StriCmp(p1, "bruch_id") )
        {
            hasBruchId = true;
            size_t parsed = 0;
            const long id = parser.stol(p2, &parsed, 0);
            bruchId = parsed == p2.size() && id > 0 && id <= 65535 ? id : 0;
        }
        else if ( !StriCmp(p1, "physical_vehicle") )
        {
            hasPhysicalVehicleKey = true;
            if ( context == CHAIN_FX_SUPERITEM || context == CHAIN_FX_ABILITY )
            {
                ypa_log_out("WARNING: %s begin_fx does not support physical_vehicle; block ignored\n",
                            ChainFXContextName(context));
                badMode = true;
            }
            else
                physicalVehicle = parser.stol(p2, nullptr, 0);
        }
        else if ( !StriCmp(p1, "random_rotation") )
            randomRotation = StrGetBool(p2);
        else
        {
            if ( context == CHAIN_FX_SUPERITEM || context == CHAIN_FX_ABILITY )
            {
                ypa_log_out("WARNING: Unknown %s begin_fx parameter '%s'; block ignored\n",
                            ChainFXContextName(context), p1.c_str());
                badMode = true;
                continue;
            }
            return ScriptParser::RESULT_UNKNOWN;
        }
    }

    return ScriptParser::RESULT_UNEXP_EOF;
}
}
}
