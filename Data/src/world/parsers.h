// Script parsers that fill the prototypes (vehicles, weapons, buildings...).
#ifndef WORLD_PARSERS_H_INCLUDED
#define WORLD_PARSERS_H_INCLUDED

#include <string>
#include "common/types.h"
#include "common/utils.h"
#include "common/common.h"
#include "common/plane.h"

#include "common/def_parser.h"

#include "protos.h"
#include "special_ability.h"
#include "grounddecal_profile.h"
#include "locations.h"


class NC_STACK_ypaworld;
class NC_STACK_ypabact;
class NC_STACK_yparobo;
class NC_STACK_bitmap;
class UserData;
struct TMFWinStatus;
struct TLevelDescription;
struct MapRobo;
struct TMapGem;
struct MapSquad;
struct TMapGate;
struct TBkgPicInfo;
struct TMapSuperItem;
struct TMapRegionsNet;

namespace World
{
namespace Parsers
{

class UserParser : public ScriptParser::DataHandler
{
public:
    UserParser(NC_STACK_ypaworld *o, bool *hasWorkshopVersion = nullptr)
        : _o(*o), _hasWorkshopVersion(hasWorkshopVersion) {}
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    bool ReadUserNameFile(const std::string &filename);

    NC_STACK_ypaworld &_o;
    bool *_hasWorkshopVersion;
    std::map<std::pair<bool, int>, uint64_t> _legacyWorkshopRefunds;
};

class InputParser : public ScriptParser::DataHandler
{
public:
    InputParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    NC_STACK_ypaworld &_o;
    bool _isNewInputScope = false;
    bool _legacyCameraZoomInSeen = false;
    bool _legacyCameraZoomOutSeen = false;
    bool _mapFocusSeen = false;
    int _legacyCameraZoomInKey = 0;
    int _legacyCameraZoomOutKey = 0;
};


class ColorParser : public ScriptParser::DataHandler
{
public:
    ColorParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override { return !StriCmp(word, "begin_colors"); };
protected:
    NC_STACK_ypaworld &_o;
};

class MovieParser : public ScriptParser::DataHandler
{
public:
    MovieParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    NC_STACK_ypaworld &_o;
};

class BkgParser : public ScriptParser::DataHandler
{
public:
    BkgParser(NC_STACK_ypaworld *o);
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override { return !StriCmp(word, "begin_bg"); };

protected:
    TMapRegionsNet &_o;
};

class SuperItemParser : public ScriptParser::DataHandler
{
public:
    SuperItemParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    NC_STACK_ypaworld &_o;
};

class SuperItemProfileParser : public ScriptParser::DataHandler
{
public:
    SuperItemProfileParser(std::map<int32_t, TSuperItemProfile> *profiles)
    : _profiles(*profiles) {};
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    std::map<int32_t, TSuperItemProfile> &_profiles;
    TSuperItemProfile *_profile = nullptr;
    // Receives the lines of a block that has no valid id, so they are skipped cleanly.
    TSuperItemProfile _discard;
};

// new_ability <id> blocks of Scripts/SpecialAbilities.cfg.
class SpecialAbilityProfileParser : public ScriptParser::DataHandler
{
public:
    SpecialAbilityProfileParser(std::map<int32_t, TSpecialAbilityProfile> *profiles)
    : _profiles(*profiles) {};
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    std::map<int32_t, TSpecialAbilityProfile> &_profiles;
    TSpecialAbilityProfile *_profile = nullptr;
    // Receives the lines of a block that has no valid id, so they are skipped cleanly.
    TSpecialAbilityProfile _discard;
};

class BuffProfileParser : public ScriptParser::DataHandler
{
public:
    BuffProfileParser(std::map<int32_t, TVehicleBuffConfig> *profiles)
    : _profiles(*profiles) {};
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    std::map<int32_t, TVehicleBuffConfig> &_profiles;
    TVehicleBuffConfig *_profile = nullptr;
    int32_t _profileID = -1;
};

class DebuffProfileParser : public ScriptParser::DataHandler
{
public:
    DebuffProfileParser(std::map<int32_t, TWeaponDebuffConfig> *profiles)
    : _profiles(*profiles) {};
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    std::map<int32_t, TWeaponDebuffConfig> &_profiles;
    TWeaponDebuffConfig *_profile = nullptr;
    int32_t _profileID = -1;
};

class DecalProfileParser : public ScriptParser::DataHandler
{
public:
    DecalProfileParser(std::map<int32_t, TGroundDecalProfile> *profiles)
    : _profiles(*profiles) {};
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    // Validates the block that just ended and stores it.
    void Finish();

    std::map<int32_t, TGroundDecalProfile> &_profiles;
    TGroundDecalProfile _work;   // profile being parsed
    bool _active = false;
    int32_t _profileID = -1;
    bool _durationValid = false;
    int _fadeIn = 0;
    int _fadeOut = 0;
};

class AtmosphericFXProfileParser : public ScriptParser::DataHandler
{
public:
    AtmosphericFXProfileParser(std::map<int32_t, TAtmosphericFXProfile> *profiles)
    : _profiles(*profiles) {};
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    // Validates the block that just ended (new_field) and stores it.
    void Finish();

    std::map<int32_t, TAtmosphericFXProfile> &_profiles;
    TAtmosphericFXProfile _work;   // profile being parsed
    bool _active = false;
    int32_t _profileID = -1;
};

class MiscParser : public ScriptParser::DataHandler
{
public:
    MiscParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    NC_STACK_ypaworld &_o;
};



class VideoParser : public ScriptParser::DataHandler
{
public:
    VideoParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override { return !StriCmp(word, "new_video"); };
protected:
    NC_STACK_ypaworld &_o;
    bool _initialized = false;
};

class SoundParser : public ScriptParser::DataHandler
{
public:
    SoundParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override { return !StriCmp(word, "new_sound"); };
protected:
    NC_STACK_ypaworld &_o;
};

class LevelStatusParser : public ScriptParser::DataHandler
{
public:
    LevelStatusParser(NC_STACK_ypaworld *o, bool setFlag) : _o(*o), _levelId(0), _setFlag(setFlag) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    NC_STACK_ypaworld &_o;
    int _levelId;
    const bool _setFlag;
};

class BuddyParser : public ScriptParser::DataHandler
{
public:
    BuddyParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    NC_STACK_ypaworld &_o;
};

class ShellParser : public ScriptParser::DataHandler
{
public:
    ShellParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override { return !StriCmp(word, "new_shell"); };
protected:
    void ParseStatus(ScriptParser::Parser &parser, TMFWinStatus *status, const std::string &p2);

    NC_STACK_ypaworld &_o;
};

class FxParser
{
protected:
    virtual TVhclSound *GetSndFxByName(const std::string &sndname) = 0;

    bool ParseExtSampleDef(ScriptParser::Parser &parser, TVhclSound *sndfx, const std::string &p2);
    int ParseSndFX(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2);
};

class VhclProtoParser : public ScriptParser::DataHandler, public FxParser
{
friend FxParser;
public:
    VhclProtoParser(NC_STACK_ypaworld *o, int32_t forcedVhclID = -1, bool savedRanges = false) : _o(*o), _vhcl(nullptr), _vhclID(-1), _isModify(false), _gunID(-1), _unitGunID(-1), _collID(-1), _forcedVhclID(forcedVhclID), _savedRanges(savedRanges) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    virtual TVhclSound *GetSndFxByName(const std::string &sndname) override;

    NC_STACK_ypaworld &_o;
    TVhclProto *_vhcl;
    int32_t _vhclID;
    bool _isModify;
    bool _isBruch = false;
    int32_t _gunID;
    int32_t _unitGunID;
    int32_t _collID;
    int32_t _forcedVhclID;
    bool _savedRanges;
    TRoboProto _roboTmp;
};


class WeaponProtoParser : public ScriptParser::DataHandler, public FxParser
{
friend FxParser;
public:
    WeaponProtoParser(NC_STACK_ypaworld *o) : _o(*o), _wpn(nullptr), _wpnID(-1), _isModify(false), _collID(-1) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    virtual TVhclSound *GetSndFxByName(const std::string &sndname) override;

    NC_STACK_ypaworld &_o;
    TWeapProto *_wpn;
    int32_t _wpnID;
    float _pendingArtilleryArcHeight = -1.0f;
    float _pendingArtilleryVerticalHeight = -1.0f;
    bool _isModify;
    int32_t _collID;
};

class BuildProtoParser : public ScriptParser::DataHandler, public FxParser
{
public:
    BuildProtoParser(NC_STACK_ypaworld *o) : _o(*o), _bld(nullptr), _bldID(-1), _isModify(false), _gunID(-1) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    NC_STACK_ypaworld &_o;
    TVhclSound *GetSndFxByName(const std::string &name) override
    { return !StriCmp(name, "genesis") ? &_bld->GenesisFX : nullptr; }
    TBuildingProto *_bld;
    int32_t _bldID;
    bool _isModify;
    size_t _gunID;
};


class LevelDataParser : public ScriptParser::DataHandler
{
public:
    LevelDataParser(NC_STACK_ypaworld *o, TLevelDescription *p) : _o(*o), _m(*p) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    NC_STACK_ypaworld &_o;
    TLevelDescription &_m;
    bool _gotLocalizedTitle = false;
};

class MapRobosParser : public ScriptParser::DataHandler
{
public:
    MapRobosParser(TLevelDescription *m) : _m(*m), _r(nullptr) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    TLevelDescription &_m;
    MapRobo *_r;
};

class MapSizesParser : public ScriptParser::DataHandler
{
public:
    MapSizesParser(TLevelDescription *m) : _m(*m) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override { return !StriCmp(word, "begin_maps"); };
protected:
    Common::Point ParseSizes(ScriptParser::Parser &parser);

    TLevelDescription &_m;
};

class LevelGemParser : public ScriptParser::DataHandler
{
public:
    LevelGemParser(NC_STACK_ypaworld *o) : _o(*o), _g(nullptr) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    NC_STACK_ypaworld &_o;
    TMapGem *_g;
};

class LevelSquadParser : public ScriptParser::DataHandler
{
public:
    LevelSquadParser(TLevelDescription *m) : _m(*m), _s(nullptr) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    TLevelDescription &_m;
    MapSquad *_s;
};

class LevelLocationParser : public ScriptParser::DataHandler
{
public:
    LevelLocationParser(std::vector<World::Location> *values, bool replace=false)
        : _values(*values), _replace(replace) {}
    bool IsScope(ScriptParser::Parser &, const std::string &, const std::string &) override;
    int Handle(ScriptParser::Parser &, const std::string &, const std::string &) override;
private:
    std::vector<World::Location> &_values;
    World::Location _value;
    bool _replace=false, _valid=false;
};

class LevelGatesParser : public ScriptParser::DataHandler
{
public:
    LevelGatesParser(NC_STACK_ypaworld *o) : _o(*o), _g(nullptr) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    NC_STACK_ypaworld &_o;
    TMapGate *_g;
};

class LevelBriefingTextParser : public ScriptParser::DataHandler
{
public:
    explicit LevelBriefingTextParser(TLevelDescription *m) : _m(*m) {}
    bool RawLines() const override { return true; }
    bool IsScope(ScriptParser::Parser &, const std::string &, const std::string &) override;
    int Handle(ScriptParser::Parser &, const std::string &, const std::string &) override;
private:
    TLevelDescription &_m;
    bool _first = true;
};

class LevelMbMapParser : public ScriptParser::DataHandler
{
public:
    LevelMbMapParser(TLevelDescription *m) : _m(*m), _d(nullptr) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    TLevelDescription &_m;
    TBkgPicInfo *_d;
};

class MapAsPlaneBytes
{
protected:
    Common::PlaneBytes ReadMapAsPlaneBytes(ScriptParser::Parser &parser);
};

class LevelMapsParser : public ScriptParser::DataHandler, public MapAsPlaneBytes
{
public:
    LevelMapsParser(NC_STACK_ypaworld *o, TLevelDescription *m) : _o(*o), _m(*m) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    NC_STACK_ypaworld &_o;
    TLevelDescription &_m;
};

class LevelDebMapParser : public ScriptParser::DataHandler
{
public:
    LevelDebMapParser(TLevelDescription *m) : _m(*m), _d(nullptr) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    TLevelDescription &_m;
    TBkgPicInfo *_d;
};

class LevelEnableParser : public ScriptParser::DataHandler
{
public:
    LevelEnableParser(NC_STACK_ypaworld *o) : _o(*o), _fraction(0) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    NC_STACK_ypaworld &_o;
    int _fraction;
};

class LevelSuperItemsParser : public ScriptParser::DataHandler
{
public:
    LevelSuperItemsParser(NC_STACK_ypaworld *o) : _o(*o), _s(nullptr) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    NC_STACK_ypaworld &_o;
    TMapSuperItem *_s;
};

class ShellSoundParser : public ScriptParser::DataHandler
{
public:
    ShellSoundParser(UserData *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override { return !StriCmp(word, "begin_shellsounds"); };
protected:
    UserData &_o;
};

class ShellTracksParser : public ScriptParser::DataHandler
{
public:
    ShellTracksParser(UserData *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override { return !StriCmp(word, "begin_shelltracks"); };
protected:
    UserData &_o;
};

}
}

#endif
