// ScriptParser: reader for the game's text scripts (begin_/end blocks, key = value lines).
#include <limits>
#include <SDL3/SDL_messagebox.h>

#include "common/def_parser.h"
#include "common/utils.h"
#include "common/log.h"
#include "fmtlib/printf.h"

namespace ScriptParser
{

bool Parser::ParseNextLine(std::string *p1, std::string *p2)
{
    p1->clear();
    p2->clear();

    std::string buf;
    std::string word;

    Stok stok("= \t");

    bool p1read = false;
    bool loop = true;

    while ( loop )
    {
		if ( !ReadLine(&buf) )
            return p1read;

        size_t line_start = buf.find(";#!");
        if (line_start != std::string::npos)
            buf = buf.substr(line_start + 3);

        size_t line_end = buf.find_first_of(";\n\r");
        if (line_end != std::string::npos)
            buf.erase(line_end);

        stok = buf;
        if (!p1read && stok.GetNext(&word) )
        {
            p1read = true;
            (*p1) = word;
        }

        if (p1read)
        {
            loop = false;
            if (stok.GetNext(&word))
            {
                (*p2) += word;
                // A trailing '\' continues the value on the next line. A value that is
                // only "\" is a plain symbol (type_icon = \), never a continuation.
                if (p2->size() > 1 && p2->back() == '\\')
                {
                    p2->back() = '\n';
                    loop = true;
                }
            }
        }
    }

    return true;
}


// Levels name the original scripts. The .cfg layout keeps the network data in two
// manifests of its own; any other original script has no replacement.
static std::string ModernInclude(const std::string &path)
{
    std::string name = path.substr(path.find_last_of("/\\:") + 1);
    name = name.substr(0, name.find_last_of('.'));

    if ( !StriCmp(name, "net_ypa") )
        return "data:scripts/Multiplayer.cfg";
    if ( !StriCmp(name, "inet_ypa") )
        return "data:scripts/Multiplayer_Internet.cfg";
    return path;
}

int Parser::ParseRoutine(const std::string &filename, HandlersList &callbacks, int flags)
{
    std::string p1;
    std::string p2;

    int selectedHandler = -1;

    while ( selectedHandler != -1 && callbacks[selectedHandler]->RawLines()
            ? ReadLine(&p1) : ParseNextLine(&p1, &p2) )
    {
        if ( selectedHandler != -1 )
        {
            int res = callbacks[ selectedHandler ]->Handle(*this, p1, p2);

            if ( res == RESULT_SCOPE_END )
            {
                selectedHandler = -1;
            }
            else if ( res )
            {
                if ( res == RESULT_UNKNOWN )
                    ypa_log_out("PARSE ERROR: script %s line #%d unknown keyword %s.\n", filename.c_str(), _line, p1.c_str());
                else if ( res == RESULT_BAD_DATA )
                    ypa_log_out("PARSE ERROR: script %s line #%d data expected or bogus data.\n", filename.c_str(), _line);

                return res;
            }
        }
        else if ( !(flags & FLAG_NO_INCLUDE) && !StriCmp(p1, "include") )
        {
            if ( (flags & FLAG_SKIP_MISSING_INCLUDES) && !uaFileExist(p2) )
                p2 = ModernInclude(p2);

            // Prototype manifests can reference files supplied by a separate game/mod installation.
            if ( !p2.empty() && (flags & FLAG_SKIP_MISSING_INCLUDES) && !uaFileExist(p2) )
            {
                ypa_log_out("WARNING: script %s line #%d missing include %s; skipped.\n", filename.c_str(), _line, p2.c_str());
                continue;
            }

            // A script that includes itself would otherwise recurse until the stack ends.
            static thread_local int includeDepth = 0;
            if ( includeDepth >= MAX_INCLUDE_DEPTH )
            {
                ypa_log_out("ERROR: script %s line #%d more than %d nested includes; include loop?\n", filename.c_str(), _line, int(MAX_INCLUDE_DEPTH));
                return RESULT_BAD_DATA;
            }

            ++includeDepth;
            const bool included = ParseFile(p2, callbacks, flags);
            --includeDepth;

            if ( !included )
            {
                ypa_log_out("ERROR: script %s line #%d include %s failed!\n", filename.c_str(), _line, p2.c_str());
                return RESULT_BAD_DATA;
            }
        }
        else
        {
            for (uint32_t i = 0; i < callbacks.size(); i++)
            {
				if ( callbacks[i]->IsScope(*this, p1, p2) )
                {
                    selectedHandler = i;
                    break;
                }
            }

            if ( selectedHandler == -1 && (flags & FLAG_NO_SCOPE_SKIP) )
            {
                ypa_log_out("PARSE ERROR: script %s line #%d unknown keyword %s.\n", filename.c_str(), _line, p1.c_str());
                return RESULT_UNKNOWN;
            }
        }
    }

    if ( selectedHandler != -1 )
    {
        ypa_log_out("PARSE ERROR: script %s unexpected EOF!\n", filename.c_str());
        return RESULT_UNEXP_EOF;
    }

    return RESULT_EOF;
}


std::string Parser::FullLineValue() const
{
    std::string line=_lastLine;
    const size_t marker=line.find(";#!");
    if (marker!=std::string::npos) line.erase(0,marker+3);
    const size_t end=line.find_first_of(";\r\n");
    if (end!=std::string::npos) line.erase(end);
    size_t value=line.find('=');
    if (value==std::string::npos) value=line.find_first_of(" \t",line.find_first_not_of(" \t"));
    if (value==std::string::npos) return {};
    value=line.find_first_not_of(" =\t",value);
    if (value==std::string::npos) return {};
    return line.substr(value,line.find_last_not_of(" \t")-value+1);
}

bool Parser::ReadLine(std::string *out)
{
    bool ok = false;
    switch(_mode)
    {
        case MODE_FILE:
            ok = _file->ReadLine(&_lastLine);
            break;

        case MODE_SLIST:
            if (_strlistIt != _strlistEnd)
            {
                _lastLine = *_strlistIt;
                _strlistIt++;
                ok = true;
            }
            break;

        case MODE_NO:
        default:
            break;
    }
    if (_line == 0 && _lastLine.compare(0, 3, "\xef\xbb\xbf") == 0)
        _lastLine.erase(0, 3);
    *out = _lastLine;
    _line++;
    return ok;
}

bool Parser::ParseFile(const std::string &filename, HandlersList &callbacks, int flags)
{
    Parser parser(filename);
    parser._line = 0;
    auto file = uaOpenFile(filename, "r");
    parser._file = file.OK() ? &file : nullptr;
    parser._mode = MODE_FILE;

    if (!parser._file)
        return false;

    int res = RESULT_SCOPE_END;
    while (res == RESULT_SCOPE_END)
        res = parser.ParseRoutine(filename, callbacks, flags);

    parser._file = nullptr;

    if ( res == RESULT_UNKNOWN || res == RESULT_BAD_DATA || res == RESULT_UNEXP_EOF )
        return false;

    return true;
}

bool Parser::ParseStringList(const Engine::StringList &slist, HandlersList &callbacks, int flags)
{
    Parser parser("StringList");
    parser._line = 0;
    parser._strlistIt = slist.cbegin();
    parser._strlistEnd = slist.cend();
    parser._mode = MODE_SLIST;

    int res = RESULT_SCOPE_END;
    while (res == RESULT_SCOPE_END)
        res = parser.ParseRoutine("StringList", callbacks, flags);

    parser._file = nullptr;

    if ( res == RESULT_UNKNOWN || res == RESULT_BAD_DATA || res == RESULT_UNEXP_EOF )
        return false;

    return true;
}

long Parser::stol(const std::string& str, std::size_t* __idx, int __base)
{
    try {
        return std::stol(str, __idx, __base);
    }
    catch(const std::out_of_range &err) {
        std::string errmsg = fmt::sprintf("Invalid value detected in %s, line %d:\n%s\nvalue %s overflow integer: %d - %d:\n",
                     _Name.c_str(), _line, _lastLine.c_str(), str.c_str(), std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max());

        ypa_log_out("%s", errmsg.c_str());

        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Error parsing file", errmsg.c_str(), nullptr);

        if (str[0] == '-')
            return std::numeric_limits<int32_t>::min();
        return std::numeric_limits<int32_t>::max();
    }
    catch(...) {
        std::string errmsg = fmt::sprintf("Invalid value detected in %s, line %d:\n%s\ninvalid long value: %s\n",
                     _Name.c_str(), _line, _lastLine.c_str(), str.c_str());

        ypa_log_out("%s", errmsg.c_str());

        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Error parsing file", errmsg.c_str(), nullptr);

        return 0;
    }
}

int Parser::stoi(const std::string& str, std::size_t* __idx, int __base)
{
    try {
        return std::stoi(str, __idx, __base);
    }
    catch(const std::out_of_range &err) {
        std::string errmsg = fmt::sprintf("Invalid value detected in %s, line %d:\n%s\nvalue %s overflow integer: %d - %d:\n",
                     _Name.c_str(), _line, _lastLine.c_str(), str.c_str(), std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max());

        ypa_log_out("%s", errmsg.c_str());

        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Error parsing file", errmsg.c_str(), nullptr);

        if (str[0] == '-')
            return std::numeric_limits<int32_t>::min();
        return std::numeric_limits<int32_t>::max();
    }
    catch(...) {
        std::string errmsg = fmt::sprintf("Invalid value detected in %s, line %d:\n%s\ninvalid integer value: %s\n",
                     _Name.c_str(), _line, _lastLine.c_str(), str.c_str());

        ypa_log_out("%s", errmsg.c_str());

        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Error parsing file", errmsg.c_str(), nullptr);

        return 0;
    }
}

float Parser::stof(const std::string& str, std::size_t* __idx)
{
    try {
        return std::stof(str, __idx);
    }
    catch(...) {
        std::string errmsg = fmt::sprintf("Invalid value detected in %s, line %d:\n%s\ninvalid float value: %s\n",
                     _Name.c_str(), _line, _lastLine.c_str(), str.c_str());

        ypa_log_out("%s", errmsg.c_str());

        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Error parsing file", errmsg.c_str(), nullptr);

        return 0.0;
    }
}

double Parser::stod(const std::string& str, std::size_t* __idx)
{
    try {
        return std::stod(str, __idx);
    }
    catch(...) {
        std::string errmsg = fmt::sprintf("Invalid value detected in %s, line %d:\n%s\ninvalid double value: %s\n",
                     _Name.c_str(), _line, _lastLine.c_str(), str.c_str());

        ypa_log_out("%s", errmsg.c_str());

        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Error parsing file", errmsg.c_str(), nullptr);

        return 0.0;
    }
}

}


