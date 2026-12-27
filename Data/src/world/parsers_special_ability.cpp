// Script parser for Scripts/SpecialAbilities.cfg (new_ability blocks).
#include "parsers.h"
#include "common/log.h"
#include "common/utils.h"
#include "tools.h"

#include <algorithm>
#include <charconv>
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
    const float parsed = parser.stof(value, nullptr);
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
    const bool modify = !StriCmp(word, "modify_ability");
    if ( !modify && StriCmp(word, "new_ability") )
        return false;

    _profile = nullptr;
    _discard = TSpecialAbilityProfile();

    size_t used = 0;
    const long value = opt.empty() ? -1 : parser.stol(opt, &used, 0);
    if ( opt.empty() || used != opt.size() || value <= 0 || value > SPECIAL_ABILITY_ID_MAX )
    {
        ypa_log_out("WARNING: %s needs an id from 1 to %d ('%s'); block ignored.\n",
                    word.c_str(), SPECIAL_ABILITY_ID_MAX, opt.c_str());
        _profile = &_discard;
        return true;
    }

    if ( modify )
    {
        // GEM actions and saved games: change an ability that already exists.
        auto found = _profiles.find((int32_t)value);
        if ( found == _profiles.end() )
            ypa_log_out("WARNING: modify_ability %d is not defined; block ignored.\n", (int)value);
        _profile = found == _profiles.end() ? &_discard : &found->second;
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

    if ( !StriCmp(p1, "enable") || !StriCmp(p1, "disable") )
    {
        const int faction = ParseFactionIndex(p1, p2);
        if ( faction > 0 )
        {
            if ( !StriCmp(p1, "enable") )
                a.enable_mask |= 1u << faction;
            else
                a.enable_mask &= ~(1u << faction);
        }
    }
    else if ( !StriCmp(p1, "faction") )
        a.faction = std::max(0, ParseFactionIndex(p1, p2));
    else if ( !StriCmp(p1, "name") )
        a.name = p2;
    else if ( !StriCmp(p1, "description") )
        a.description = parser.FullLineValue();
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
    else if ( !StriCmp(p1, "buff_id") )
    {
        int32_t id = -1;
        const char *end = p2.data() + p2.size();
        const auto result = std::from_chars(p2.data(), end, id);
        a.buff_id = result.ec == std::errc{} && result.ptr == end && id >= 0 ? id : -1;
    }
    else if ( !StriCmp(p1, "mode") )
    {
        if ( !StriCmp(p2, "spore_vortex") )
            a.mode = SpecialAbilityMode::SporeVortex;
        else if ( !StriCmp(p2, "laser_storm") )
            a.mode = SpecialAbilityMode::LaserStorm;
        else if ( !StriCmp(p2, "electric_storm") )
            a.mode = SpecialAbilityMode::ElectricStorm;
        else if ( !StriCmp(p2, "sancta_crux") )
            a.mode = SpecialAbilityMode::SanctaCrux;
        else if ( !StriCmp(p2, "signal_hijack") )
            a.mode = SpecialAbilityMode::SignalHijack;
        else if ( !StriCmp(p2, "air_raid") )
            a.mode = SpecialAbilityMode::AirRaid;
        else if ( !StriCmp(p2, "scrap_rain") )
            a.mode = SpecialAbilityMode::ScrapRain;
        else
        {
            a.mode = SpecialAbilityMode::Spawn;
            if ( StriCmp(p2, "spawn") )
                ypa_log_out("WARNING: unknown ability mode '%s' in new_ability %d; using spawn.\n", p2.c_str(), a.id);
        }
    }
    else if ( !StriCmp(p1, "count") )
    {
        a.count_min = a.count_max = 0;
        if ( p2 != "0" && !ParsePositiveIntRangeValue(p2, 64, a.count_min, a.count_max) )
            ypa_log_out("WARNING: invalid count '%s' in new_ability %d; using 0.\n", p2.c_str(), a.id);
    }
    else if ( !StriCmp(p1, "interval") )
        a.interval = NonNegativeInt(parser, p2);
    else if ( !StriCmp(p1, "energy") )
        a.energy = NonNegativeInt(parser, p2);
    else if ( !StriCmp(p1, "energy_per_second") )
        a.energy_per_second = std::min(NonNegativeFloat(parser, p2), 100000000.0f);
    else if ( !StriCmp(p1, "energy_building") )
        a.energy_building = NonNegativeInt(parser, p2);
    else if ( !StriCmp(p1, "blast_radius") )
        a.blast_radius = NonNegativeFloat(parser, p2);
    else if ( !StriCmp(p1, "height") )
        a.height = NonNegativeFloat(parser, p2);
    else if ( !StriCmp(p1, "host_damage_mult") )
        a.host_damage_mult = NonNegativeFloat(parser, p2);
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
        a.spawn_all_vehicles = !StriCmp(p2, "all");
        if ( a.spawn_all_vehicles )
            return ScriptParser::RESULT_OK;
        for (const std::string &item : SplitList(p2))
        {
            const long id = parser.stol(item, nullptr, 0);
            if ( id > 0 && id <= std::numeric_limits<int16_t>::max() )
                a.spawn_vehicles.push_back((int16_t)id);
        }
    }
    else if ( !StriCmp(p1, "spawn_total") )
        a.spawn_total = NonNegativeInt(parser, p2);
    else if ( !StriCmp(p1, "spawn_max_active") )
        a.spawn_max_active = NonNegativeInt(parser, p2);
    else if ( !StriCmp(p1, "spawn_random_pos") )
        a.spawn_random_pos = NonNegativeFloat(parser, p2);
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
              ParseSoundEventParam(parser, "pulse", p1, p2, a.pulse_snd) )
    {}
    else
        return ScriptParser::RESULT_UNKNOWN;

    return ScriptParser::RESULT_OK;
}

}
}
