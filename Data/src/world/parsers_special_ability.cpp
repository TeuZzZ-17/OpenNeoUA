// Script parser for Scripts/SpecialAbilities.cfg (new_ability blocks).
#include "parsers.h"
#include "common/log.h"
#include "common/utils.h"
#include "tools.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include "parsers_internal.h"

namespace World
{
namespace Parsers
{

namespace
{
int NonNegativeInt(ScriptParser::Parser &parser, const std::string &value)
{
    const long parsed = parser.stol(value, nullptr, 0);
    if ( parsed <= 0 )
        return 0;
    return (int)std::min<long>(parsed, std::numeric_limits<int32_t>::max());
}

float NonNegativeFloat(ScriptParser::Parser &parser, const std::string &value)
{
    const float parsed = parser.stof(value, 0);
    return std::isfinite(parsed) && parsed > 0.0f ? parsed : 0.0f;
}

// "a|b|c": empty entries are skipped.
std::vector<std::string> SplitList(const std::string &value)
{
    std::vector<std::string> out;
    size_t start = 0;
    while ( start <= value.size() )
    {
        size_t end = value.find('|', start);
        if ( end == std::string::npos )
            end = value.size();

        std::string item = value.substr(start, end - start);
        item.erase(0, item.find_first_not_of(" \t"));
        const size_t last = item.find_last_not_of(" \t");
        item.erase(last == std::string::npos ? 0 : last + 1);
        if ( !item.empty() )
            out.push_back(item);

        start = end + 1;
    }
    return out;
}
}

bool SpecialAbilityProfileParser::IsScope(ScriptParser::Parser &parser,
                                          const std::string &word,
                                          const std::string &opt)
{
    if ( StriCmp(word, "new_ability") )
        return false;

    _profile = nullptr;
    _discard = TSpecialAbilityProfile();

    size_t used = 0;
    const long value = opt.empty() ? -1 : parser.stol(opt, &used, 0);
    if ( opt.empty() || used != opt.size() || value <= 0 || value > SPECIAL_ABILITY_ID_MAX )
    {
        ypa_log_out("WARNING: new_ability needs an id from 1 to %d ('%s'); block ignored.\n",
                    SPECIAL_ABILITY_ID_MAX, opt.c_str());
        _profile = &_discard;
        return true;
    }

    if ( _profiles.find((int32_t)value) != _profiles.end() )
        ypa_log_out("WARNING: new_ability %d is defined more than once; replacing the previous one.\n", (int)value);

    TSpecialAbilityProfile profile;
    profile.id = (int32_t)value;
    _profiles[(int32_t)value] = profile;
    _profile = &_profiles[(int32_t)value];
    return true;
}

int SpecialAbilityProfileParser::Handle(ScriptParser::Parser &parser,
                                        const std::string &p1,
                                        const std::string &p2)
{
    if ( !StriCmp(p1, "end") )
    {
        _profile = nullptr;
        return ScriptParser::RESULT_SCOPE_END;
    }

    if ( !_profile )
        return ScriptParser::RESULT_OK;

    TSpecialAbilityProfile &a = *_profile;

    if ( !StriCmp(p1, "begin_fx") )
        return ParseSpecialAbilityChainFXBlock(parser, _profile);

    if ( !StriCmp(p1, "name") )
        a.name = p2;
    else if ( !StriCmp(p1, "icon") )
        a.icon = p2;
    else if ( !StriCmp(p1, "marker_path") )
        a.marker_path = p2;
    else if ( !StriCmp(p1, "energy_cost") )
        a.energy_cost = NonNegativeInt(parser, p2);
    else if ( !StriCmp(p1, "cooldown") )
        a.cooldown = NonNegativeInt(parser, p2);
    else if ( !StriCmp(p1, "countdown") )
        a.countdown = NonNegativeInt(parser, p2);
    else if ( !StriCmp(p1, "duration") )
        a.duration = NonNegativeInt(parser, p2);
    else if ( !StriCmp(p1, "radius") )
        a.radius = NonNegativeFloat(parser, p2);
    else if ( !StriCmp(p1, "ai_cast") )
        a.ai_cast = StrGetBool(p2);
    else if ( !StriCmp(p1, "debuff_id") )
        ParseDebuffLink(parser, p2, 0, -1, a.debuff_id, a.debuff_name);
    else if ( !StriCmp(p1, "spore_vortex") )
    {
        a.spore_vortex = StrGetBool(p2);
        if ( a.spore_vortex )
        {
            if ( a.laser_storm || a.sancta_crux )
                ypa_log_out("WARNING: new_ability %d sets several effect modes; spore_vortex wins.\n", a.id);
            a.laser_storm = false;
            a.sancta_crux = false;
        }
    }
    else if ( !StriCmp(p1, "laser_storm") )
    {
        a.laser_storm = StrGetBool(p2);
        if ( a.laser_storm )
        {
            if ( a.spore_vortex || a.sancta_crux )
                ypa_log_out("WARNING: new_ability %d sets several effect modes; laser_storm wins.\n", a.id);
            a.spore_vortex = false;
            a.sancta_crux = false;
        }
    }
    else if ( !StriCmp(p1, "sancta_crux") )
    {
        a.sancta_crux = StrGetBool(p2);
        if ( a.sancta_crux )
        {
            if ( a.spore_vortex || a.laser_storm )
                ypa_log_out("WARNING: new_ability %d sets several effect modes; sancta_crux wins.\n", a.id);
            a.spore_vortex = false;
            a.laser_storm = false;
        }
    }
    else if ( !StriCmp(p1, "light_energy") )
        a.light_energy = NonNegativeInt(parser, p2);
    else if ( !StriCmp(p1, "light_blast_radius") )
        a.light_blast_radius = NonNegativeFloat(parser, p2);
    else if ( !StriCmp(p1, "light_impacts") )
        a.light_impacts = std::min(NonNegativeInt(parser, p2), 8);
    else if ( !StriCmp(p1, "light_interval") )
    {
        const int interval = NonNegativeInt(parser, p2);
        a.light_interval = interval > 0 ? std::max(interval, 100) : 0;
    }
    else if ( !StriCmp(p1, "light_height") )
        a.light_height = NonNegativeFloat(parser, p2);
    else if ( !StriCmp(p1, "light_robo_mult") )
        a.light_robo_mult = NonNegativeFloat(parser, p2);
    else if ( !StriCmp(p1, "laser_energy") )
        a.laser_energy = NonNegativeInt(parser, p2);
    else if ( !StriCmp(p1, "laser_blast_radius") )
        a.laser_blast_radius = NonNegativeFloat(parser, p2);
    else if ( !StriCmp(p1, "laser_count") )
    {
        if ( !ParsePositiveIntRangeValue(p2, 32, a.laser_wave_min, a.laser_wave_max) )
            ypa_log_out("WARNING: invalid laser_count '%s' in new_ability %d; no strikes are fired.\n",
                        p2.c_str(), a.id);
    }
    else if ( !StriCmp(p1, "laser_interval") )
    {
        const int interval = NonNegativeInt(parser, p2);
        a.laser_interval = interval > 0 ? std::max(interval, 50) : 0;
    }
    else if ( !StriCmp(p1, "laser_height") )
        a.laser_height = NonNegativeFloat(parser, p2);
    else if ( !StriCmp(p1, "laser_robo_mult") )
        a.laser_robo_mult = NonNegativeFloat(parser, p2);
    else if ( !StriCmp(p1, "ground_decal_id") )
    {
        const long id = parser.stol(p2, nullptr, 0);
        a.ground_decal_id = id > 0 ? (int32_t)id : -1;
    }
    else if ( !StriCmp(p1, "ground_decal_size") )
        ParseDecalSizeOverride("ground_decal_size", p2, a.ground_decal_size);
    else if ( ParseCraterParam(p1, p2, a.crater) )
    {}
    else if ( !StriCmp(p1, "spawn_vehicle") )
    {
        // Repeating an id raises its odds; invalid entries are skipped.
        a.spawn_vehicles.clear();
        for (const std::string &item : SplitList(p2))
        {
            const long id = parser.stol(item, nullptr, 0);
            if ( id > 0 && id <= std::numeric_limits<int16_t>::max() )
                a.spawn_vehicles.push_back((int16_t)id);
        }
    }
    else if ( !StriCmp(p1, "spawn_count") )
    {
        if ( !ParsePositiveIntRangeValue(p2, 64, a.spawn_wave_min, a.spawn_wave_max) )
            ypa_log_out("WARNING: invalid spawn_count '%s' in new_ability %d; no units are released.\n",
                        p2.c_str(), a.id);
    }
    else if ( !StriCmp(p1, "spawn_total") )
        a.spawn_total = NonNegativeInt(parser, p2);
    else if ( !StriCmp(p1, "spawn_interval") )
    {
        const int interval = NonNegativeInt(parser, p2);
        a.spawn_interval = interval > 0 ? std::max(interval, 100) : 0;
    }
    else if ( !StriCmp(p1, "spawn_max_active") )
        a.spawn_max_active = NonNegativeInt(parser, p2);
    else if ( !StriCmp(p1, "spawn_random_pos") )
        a.spawn_random_pos = NonNegativeFloat(parser, p2);
    else if ( !StriCmp(p1, "spawn_offset_xyz") )
    {
        std::string axis[3];
        if ( ReadTuple(p1, p2, 3, axis) )
        {
            a.spawn_offset.x = ParseFiniteFloatOrFallback(parser, axis[0], 0.0f);
            a.spawn_offset.y = ParseFiniteFloatOrFallback(parser, axis[1], 0.0f);
            a.spawn_offset.z = ParseFiniteFloatOrFallback(parser, axis[2], 0.0f);
        }
    }
    else if ( !StriCmp(p1, "spawn_instant") )
        a.spawn_instant = StrGetBool(p2);
    else if ( !StriCmp(p1, "voice_cast") )
        a.voice_cast = SplitList(p2);
    else if ( !StriCmp(p1, "voice_open") )
        a.voice_open = SplitList(p2);
    else if ( !StriCmp(p1, "voice_close") )
        a.voice_close = SplitList(p2);
    else if ( ParseSoundEventParam(parser, "cast", p1, p2, a.cast_snd) ||
              ParseSoundEventParam(parser, "open", p1, p2, a.open_snd) ||
              ParseSoundEventParam(parser, "loop", p1, p2, a.loop_snd) ||
              ParseSoundEventParam(parser, "close", p1, p2, a.close_snd) ||
              ParseSoundEventParam(parser, "hit", p1, p2, a.hit_snd) ||
              ParseSoundEventParam(parser, "strike", p1, p2, a.strike_snd) )
    {}
    else
        return ScriptParser::RESULT_UNKNOWN;

    return ScriptParser::RESULT_OK;
}

}
}
