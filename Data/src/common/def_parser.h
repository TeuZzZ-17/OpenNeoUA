// ScriptParser: reader for the game's text scripts (begin_/end blocks, key = value lines).
#ifndef DEFPARSER_H_INCLUDED
#define DEFPARSER_H_INCLUDED

#include <vector>
#include <string>
#include "system/fsmgr.h"
#include "common/types.h"


namespace ScriptParser
{
class Parser;


enum FLAGS
{
    FLAG_NO_SCOPE_SKIP  = 1,
    FLAG_NO_INCLUDE	    = 2,
    FLAG_SKIP_MISSING_INCLUDES = 4 // also redirects the network manifests, see ModernInclude()
};

enum RESULTS
{
    RESULT_OK,
    RESULT_SCOPE_END,
    RESULT_UNKNOWN,
    RESULT_BAD_DATA,
    RESULT_UNEXP_EOF,
    RESULT_EOF,
};

class DataHandler
{
public:
    virtual ~DataHandler() {};
    // Text scopes opt out of tokenization, comment removal and include handling.
    virtual bool RawLines() const { return false; }

    /*** Data handling method
         p1 - often key
         p2 - data for key-value pairs or empty in cases like "begin_bg" or other
    ***/
    virtual int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) = 0;

    /** Generally method called for check is it needed scope
        But in some situations can do some init or do read
        stored data by parser.ReadLine
    **/

    virtual bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) = 0;
};


// Owns the handlers it is given: `HandlersList h{new A(..), new B(..)}; h += new C(..);`
class HandlersList
{
public:
    HandlersList() = default;
    HandlersList(std::initializer_list<DataHandler *> handlers)
    {
        _handlers.reserve(handlers.size());
        for (DataHandler *handler : handlers)
            _handlers.emplace_back(handler);
    }

    HandlersList(HandlersList &&) = default;
    HandlersList &operator=(HandlersList &&) = default;

    void operator+=(DataHandler *handler) { _handlers.emplace_back(handler); }

    DataHandler *operator[](size_t index) const { return _handlers[index].get(); }
    size_t size() const { return _handlers.size(); }

private:
    std::vector<std::unique_ptr<DataHandler>> _handlers;
};


class Parser
{
private:
    enum
    {
        MODE_NO    = 0,
        MODE_FILE  = 1,
        MODE_SLIST = 2
    };
    enum { MAX_INCLUDE_DEPTH = 64 };

public:
    static bool ParseFile(const std::string &filename, HandlersList &callbacks, int flags = 0);
    static bool ParseStringList(const Engine::StringList &slist, HandlersList &callbacks, int flags = 0);

public:
    /** Useable from handlers **/
    bool ReadLine(std::string *out);
    // Opt-in access for fields whose value contains spaces; legacy tokenization stays unchanged.
    std::string FullLineValue() const;

    long stol(const std::string& str, std::size_t* __idx = nullptr, int __base = 10);
    int stoi(const std::string& str, std::size_t* __idx = nullptr, int __base = 10);
    float stof(const std::string& str, std::size_t* __idx = nullptr);
    double stod(const std::string& str, std::size_t* __idx = nullptr);

private:
    Parser(const std::string &name) : _Name(name), _file(nullptr), _line(0), _mode(MODE_NO) {};
    int ParseRoutine(const std::string &filename, HandlersList &callbacks, int flags);
    bool ParseNextLine(std::string *p1, std::string *p2);

public:
    const std::string _Name;
private:
    FSMgr::FileHandle *_file;
    int _line;
    Engine::StringList::const_iterator _strlistIt;
    Engine::StringList::const_iterator _strlistEnd;
    int _mode;
    std::string _lastLine;
};

/** Sort of sugar **/
static constexpr auto &ParseFile = Parser::ParseFile;
static constexpr auto &ParseStringList = Parser::ParseStringList;
}

#endif //DEFPARSER_H_INCLUDED
