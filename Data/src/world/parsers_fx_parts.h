// Internal declarations shared by parsers_fx.cpp and the files split from it.
// Not a public interface: include it only from those files.
#ifndef WORLD_PARSERS_FX_PARTS_INCLUDED
#define WORLD_PARSERS_FX_PARTS_INCLUDED

// Included after the full include list of those files, so it carries no includes of its own.

namespace World {
namespace Parsers {
enum ChainFXParseContext
{
    CHAIN_FX_VEHICLE,
    CHAIN_FX_WEAPON,
    CHAIN_FX_SUPERITEM,
    CHAIN_FX_BRUCH,
    CHAIN_FX_ABILITY
};
}
}

namespace World {
namespace Parsers {
float ParseVPScaleValue(ScriptParser::Parser &parser, const std::string &value);
bool ReadTuple(const std::string &key, const std::string &value, size_t count, std::string *parts);
bool ParseFadeInOut(ScriptParser::Parser &parser, const std::string &key, const std::string &value, int &fadeIn, int &fadeOut);
bool ParseVPSpinParam(ScriptParser::Parser &parser, const std::string &prefix, const std::string &p1, const std::string &p2, vec3d &spin);
bool ParseTintParam(ScriptParser::Parser &parser, const std::string &paramName, const std::string &p1, const std::string &p2, TVisualTint &tint, bool invalidFallsBackToNeutral);
int ParseChainFXBlock(ScriptParser::Parser &parser, std::vector<World::TChainFXConfig> *out, ChainFXParseContext context);
}
}

#endif // WORLD_PARSERS_FX_PARTS_INCLUDED
