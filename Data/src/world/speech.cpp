// Unit voice/speech selection.
#include "speech.h"
#include <algorithm>
#include <cctype>

namespace World
{
namespace Speech
{
namespace
{
struct EventDefinition
{
    int Message;
    const char *Key;
};

// These are the existing unit messages. Strategic/announcer messages keep
// their original voice and never enter the unit voicepack resolver.
const EventDefinition Events[EventCount] = {
    {14, "unit_ready"}, {1, "unit_idle"},
    {15, "order_ack_friendly"}, {16, "order_ack_enemy"},
    {17, "unit_control_entered"}, {22, "enemy_sector_entered"},
    {10, "unit_recovered"}, {7, "enemy_unit_spotted"},
    {6, "enemy_host_found"}, {18, "request_support"},
    {9, "unit_retreating"}, {8, "unit_lost"},
    {19, "enemy_unit_engaged"}, {5, "enemy_unit_destroyed"},
    {11, "enemy_host_destroyed"}, {45, "powerstation_captured"}
};

std::string Lower(const std::string &value)
{
    std::string result = value;
    std::transform(result.begin(), result.end(), result.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}

}

int EventIndexFromMsgID(int message)
{
    for (size_t i = 0; i < EventCount; ++i)
        if (Events[i].Message == message)
            return static_cast<int>(i);
    return -1;
}

int EventIndexFromKey(const std::string &key)
{
    const std::string lower = Lower(key);
    for (size_t i = 0; i < EventCount; ++i)
        if (lower == Events[i].Key)
            return static_cast<int>(i);
    return -1;
}

const char *EventKey(size_t index)
{
    return index < EventCount ? Events[index].Key : "";
}

std::string PackEventPath(const std::string &root, size_t event)
{
    if (root.empty() || root == "0" || event >= EventCount)
        return "";
    const size_t end = root.find_last_not_of("/\\");
    if (end == std::string::npos) return "";
    return root.substr(0, end + 1) + "/" + EventKey(event);
}

bool IsVariantFilename(const std::string &filename, const std::string &stem)
{
    const std::string lower = Lower(filename);
    const std::string prefix = Lower(stem) + "_";
    if (lower.size() < prefix.size() + 5 || lower.compare(0, prefix.size(), prefix) ||
        lower.compare(lower.size() - 4, 4, ".wav"))
        return false;
    bool positive = false;
    for (size_t i = prefix.size(); i < lower.size() - 4; ++i)
    {
        if (lower[i] < '0' || lower[i] > '9') return false;
        positive |= lower[i] != '0';
    }
    return positive;
}

const char *FactionPackRoot(int owner)
{
    // Retail gave every faction the same vehicle-class voices. Resistance (1)
    // and Mykonians (3) keep them; these four factions have their own packs.
    switch (owner)
    {
    case 2: return "sounds/speech/voicesets/sulgogars-mp";
    case 4: return "sounds/speech/voicesets/taerkasten-mp";
    case 5: return "sounds/speech/voicesets/black-sect-mp";
    case 6: return "sounds/speech/voicesets/ghorkov-mp";
    default: return "";
    }
}

std::vector<std::string> UnitEventPaths(const std::string &authoredRoot, size_t event,
                                      int owner, bool multiplayer)
{
    std::vector<std::string> paths;
    const std::string authored = PackEventPath(authoredRoot, event);
    if (!authored.empty()) paths.push_back(authored);
    if (multiplayer)
    {
        const std::string faction = PackEventPath(FactionPackRoot(owner), event);
        if (!faction.empty() && faction != authored) paths.push_back(faction);
    }
    return paths;
}

const std::string &ChooseVariant(Variants &variants, unsigned int random)
{
    static const std::string empty;
    const size_t count = variants.Files.size();
    if (!count) return empty;
    size_t chosen = random % count;
    if (count > 1 && variants.Last < count)
    {
        chosen = random % (count - 1);
        if (chosen >= variants.Last) ++chosen;
    }
    variants.Last = chosen;
    return variants.Files[chosen];
}

}
}
