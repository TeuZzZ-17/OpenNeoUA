// Parsers of the save-game files.
#ifndef WORLD_SAVEPARSERS_H_INCLUDED
#define WORLD_SAVEPARSERS_H_INCLUDED

#include "parsers.h"


namespace World
{
namespace Parsers
{

class SaveBact
{
public:
    static void ResetHierarchyState();

protected:
    bool SaveBactParser(ScriptParser::Parser &parser, NC_STACK_ypabact *b, const std::string &p1, const std::string &p2);

    static NC_STACK_ypabact *_lastCommander;
    static NC_STACK_yparobo *_lastRobo;
};

class SaveRoboParser : public ScriptParser::DataHandler, public SaveBact
{
public:
    SaveRoboParser(NC_STACK_ypaworld *o) : _o(*o), _r(nullptr) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    bool RoboParser(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2);

    NC_STACK_ypaworld &_o;
    NC_STACK_yparobo *_r;
};

class SaveSquadParser : public ScriptParser::DataHandler, public SaveBact
{
public:
    SaveSquadParser(NC_STACK_ypaworld *o) : _o(*o), _c(nullptr) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    NC_STACK_ypaworld &_o;
    NC_STACK_ypabact *_c;
    bool _invalidHierarchy = false;
};

class SaveGemParser : public ScriptParser::DataHandler
{
public:
    SaveGemParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    NC_STACK_ypaworld &_o;
};

class SaveExtraViewParser : public ScriptParser::DataHandler
{
public:
    SaveExtraViewParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override { return !StriCmp(word, "begin_extraviewer"); };
protected:
    NC_STACK_ypaworld &_o;
};

class SaveKwFactorParser : public ScriptParser::DataHandler
{
public:
    SaveKwFactorParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override { return !StriCmp(word, "begin_kwfactor"); };
protected:
    NC_STACK_ypaworld &_o;
};

class SaveGlobalsParser : public ScriptParser::DataHandler
{
public:
    SaveGlobalsParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override { return !StriCmp(word, "begin_globals"); };
protected:
    NC_STACK_ypaworld &_o;
};

class SaveOwnerMapParser : public ScriptParser::DataHandler, public MapAsPlaneBytes
{
public:
    SaveOwnerMapParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    NC_STACK_ypaworld &_o;
};

class SaveBuildingMapParser : public ScriptParser::DataHandler, public MapAsPlaneBytes
{
public:
    SaveBuildingMapParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    NC_STACK_ypaworld &_o;
};

class SaveEnergyMapParser : public ScriptParser::DataHandler, public MapAsPlaneBytes
{
public:
    SaveEnergyMapParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    NC_STACK_ypaworld &_o;
};

class SaveLevelNumParser : public ScriptParser::DataHandler
{
public:
    SaveLevelNumParser(NC_STACK_ypaworld *o, int *lvlnum, bool *playAsOtherFaction = nullptr)
        : _o(*o), _levelNum(*lvlnum), _playAsOtherFaction(playAsOtherFaction) {}
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override { return !StriCmp(word, "begin_levelnum"); };
protected:
    NC_STACK_ypaworld &_o;
    int &_levelNum;
    bool *_playAsOtherFaction;
};

class SaveHistoryParser : public ScriptParser::DataHandler
{
public:
    SaveHistoryParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override { return !StriCmp(word, "begin_history"); };
protected:
    NC_STACK_ypaworld &_o;
};

class SaveMasksParser : public ScriptParser::DataHandler
{
public:
    SaveMasksParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override { return !StriCmp(word, "begin_masks"); };
protected:
    NC_STACK_ypaworld &_o;
};

class SaveSuperBombParser : public ScriptParser::DataHandler
{
public:
    SaveSuperBombParser(NC_STACK_ypaworld *o) : _o(*o), _id(-1) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override { return !StriCmp(word, "begin_superbomb"); };
protected:
    NC_STACK_ypaworld &_o;
    int _id;
};

// OpenNeoUA custom: terrain craters, written behind ;#! (comments for vanilla).
class SaveCraterParser : public ScriptParser::DataHandler
{
public:
    SaveCraterParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override { return !StriCmp(word, "begin_craters"); };
protected:
    NC_STACK_ypaworld &_o;
};

class SaveLuaScriptParser : public ScriptParser::DataHandler
{
public:
    SaveLuaScriptParser(NC_STACK_ypaworld *o) : _o(*o) {} ;
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override;
protected:
    NC_STACK_ypaworld &_o;
};



}
}

#endif
