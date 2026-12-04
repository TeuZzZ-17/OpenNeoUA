// OpenNeoUA launcher: shared logic. See launcher_core.h.
#include "launcher_core.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>

namespace Launcher
{
namespace
{

std::string Lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return text;
}

std::string Trim(const std::string &text)
{
    const char *spaces = " \t\r\n";
    const size_t first = text.find_first_not_of(spaces);
    if (first == std::string::npos)
        return std::string();
    return text.substr(first, text.find_last_not_of(spaces) - first + 1);
}

std::string ReadFile(const fs::path &path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return std::string();
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

bool ParseBool(const std::string &text, bool *out)
{
    const std::string value = Lower(Trim(text));
    if (value == "yes" || value == "true" || value == "on")
        return *out = true, true;
    if (value == "no" || value == "false" || value == "off")
        return *out = false, true;
    char *end = nullptr;
    const long number = std::strtol(value.c_str(), &end, 0);
    if (value.empty() || *end != '\0')
        return false;
    return *out = (number != 0), true;
}

bool ParseInt(const std::string &text, int *out)
{
    const std::string value = Trim(text);
    char *end = nullptr;
    const long number = std::strtol(value.c_str(), &end, 0);
    if (value.empty() || *end != '\0')
        return false;
    return *out = (int)number, true;
}

bool ParseDouble(const std::string &text, double *out)
{
    const std::string value = Trim(text);
    char *end = nullptr;
    const double number = std::strtod(value.c_str(), &end);
    if (value.empty() || *end != '\0')
        return false;
    return *out = number, true;
}

const char *YesNo(bool value)
{
    return value ? "yes" : "no";
}

// One managed OpenNeoUA.ini key: how to read it into the settings and how to print it.
struct ManagedKey
{
    const char *name;
    void (*read)(QuickSettings &, const std::string &);
    std::string (*write)(const QuickSettings &);
};

std::string Number(int value)
{
    return std::to_string(value);
}

const ManagedKey kKeys[] = {
    {"gfx.vsync", [](QuickSettings &s, const std::string &v) { ParseInt(v, &s.vsync); },
     [](const QuickSettings &s) { return Number(s.vsync); }},
    {"gfx.maxfps", [](QuickSettings &s, const std::string &v) { ParseInt(v, &s.maxFps); },
     [](const QuickSettings &s) { return Number(s.maxFps); }},
    {"gfx.dynamic_lights", [](QuickSettings &s, const std::string &v) { ParseBool(v, &s.dynamicLights); },
     [](const QuickSettings &s) { return std::string(YesNo(s.dynamicLights)); }},
    {"gfx.shadow_distance", [](QuickSettings &s, const std::string &v) { ParseInt(v, &s.shadowDistance); },
     [](const QuickSettings &s) { return Number(s.shadowDistance); }},
    {"gfx.bloom", [](QuickSettings &s, const std::string &v) { ParseDouble(v, &s.bloom); },
     [](const QuickSettings &s) {
         char buffer[32];
         std::snprintf(buffer, sizeof(buffer), "%.2f", s.bloom);
         return std::string(buffer);
     }},
    {"gfx.mipmaps", [](QuickSettings &s, const std::string &v) { ParseBool(v, &s.mipmaps); },
     [](const QuickSettings &s) { return std::string(YesNo(s.mipmaps)); }},
    {"ui.retro_interface", [](QuickSettings &s, const std::string &v) { ParseBool(v, &s.retroInterface); },
     [](const QuickSettings &s) { return std::string(YesNo(s.retroInterface)); }},
    {"ui.retro_cursors", [](QuickSettings &s, const std::string &v) { ParseBool(v, &s.retroCursors); },
     [](const QuickSettings &s) { return std::string(YesNo(s.retroCursors)); }},
    {"game.cockpit_camera", [](QuickSettings &s, const std::string &v) { ParseBool(v, &s.cockpitCamera); },
     [](const QuickSettings &s) { return std::string(YesNo(s.cockpitCamera)); }},
    {"game.play_as_other_factions", [](QuickSettings &s, const std::string &v) { ParseBool(v, &s.playAsOtherFactions); },
     [](const QuickSettings &s) { return std::string(YesNo(s.playAsOtherFactions)); }},
    {"game.crash_diagnostics", [](QuickSettings &s, const std::string &v) { ParseBool(v, &s.crashDiagnostics); },
     [](const QuickSettings &s) { return std::string(YesNo(s.crashDiagnostics)); }},
};

const ManagedKey *FindKey(const std::string &lowerName)
{
    for (const ManagedKey &key : kKeys)
    {
        if (lowerName == key.name)
            return &key;
    }
    return nullptr;
}

// A line of an ini file split around its "key = value ; comment" parts.
struct IniLine
{
    bool isKey = false;
    std::string lead;      // indentation
    std::string keyText;   // key as written
    std::string beforeEq;  // spaces between key and '='
    std::string afterEq;   // spaces between '=' and the value
    std::string value;
    std::string afterValue; // spaces before the comment
    std::string comment;    // from ';' on, or empty
};

IniLine SplitLine(const std::string &line)
{
    IniLine out;
    const size_t first = line.find_first_not_of(" \t");
    if (first == std::string::npos || line[first] == ';' || line[first] == '#')
        return out;
    const size_t eq = line.find('=');
    if (eq == std::string::npos || eq < first)
        return out;

    out.isKey = true;
    out.lead = line.substr(0, first);
    const size_t keyEnd = line.find_last_not_of(" \t", eq - 1) + 1;
    out.keyText = line.substr(first, keyEnd - first);
    out.beforeEq = line.substr(keyEnd, eq - keyEnd);

    size_t semi = line.find(';', eq);
    const std::string segment = line.substr(eq + 1, (semi == std::string::npos ? line.size() : semi) - eq - 1);
    const size_t valueStart = segment.find_first_not_of(" \t");
    if (valueStart == std::string::npos)
    {
        out.afterEq = segment;
    }
    else
    {
        const size_t valueEnd = segment.find_last_not_of(" \t") + 1;
        out.afterEq = segment.substr(0, valueStart);
        out.value = segment.substr(valueStart, valueEnd - valueStart);
        out.afterValue = segment.substr(valueEnd);
    }
    if (semi != std::string::npos)
        out.comment = line.substr(semi);
    return out;
}

} // namespace

fs::path FindChildCI(const fs::path &dir, const std::string &name)
{
    std::error_code ec;
    const fs::path direct = dir / fs::u8path(name);
    if (fs::exists(direct, ec))
        return direct;

    const std::string wanted = Lower(name);
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
    {
        if (Lower(it->path().filename().u8string()) == wanted)
            return it->path();
    }
    return fs::path();
}

std::string ReadVersion(const fs::path &exeDir)
{
    std::istringstream lines(ReadFile(exeDir / "VERSION"));
    std::string line;
    while (std::getline(lines, line))
    {
        line = Trim(line);
        if (!line.empty())
            return line;
    }
    return "Experimental";
}

fs::path GameRootFromDataDir(const fs::path &dataDir)
{
    fs::path clean = dataDir;
    if (!clean.empty() && !clean.has_filename())
        clean = clean.parent_path(); // drop a trailing separator
    if (Lower(clean.filename().u8string()) == "data" && clean.has_parent_path())
        return clean.parent_path();
    return clean;
}

DataCheck CheckDataDir(const fs::path &dataDir)
{
    DataCheck result;
    std::error_code ec;
    if (dataDir.empty() || !fs::is_directory(dataDir, ec))
    {
        result.message = "Folder not found.";
        return result;
    }
    if (FindChildCI(dataDir, "OpenNeoUA.ini").empty())
    {
        result.message = "OpenNeoUA.ini not found: this is not an OpenNeoUA Data folder.";
        return result;
    }

    bool original = false;
    const fs::path scripts = FindChildCI(dataDir, "Scripts");
    original = !scripts.empty() && !FindChildCI(scripts, "STARTUP.SCR").empty();
    if (!original)
    {
        const fs::path sets = FindChildCI(dataDir, "Sets");
        for (const fs::path &base : {sets, dataDir})
        {
            const fs::path set1 = base.empty() ? fs::path() : FindChildCI(base, "Set1");
            const fs::path objects = set1.empty() ? fs::path() : FindChildCI(set1, "Objects");
            if (!objects.empty() && !FindChildCI(objects, "SET.BAS").empty())
            {
                original = true;
                break;
            }
        }
    }
    if (!original)
    {
        result.status = DataStatus::MissingOriginalGame;
        result.message = "Original Urban Assault files not found: copy your own game data into this folder.";
        return result;
    }
    result.status = DataStatus::Ready;
    result.message = "Ready: OpenNeoUA and the original game data were found.";
    return result;
}

namespace
{

bool SaveLauncherIni(const fs::path &exeDir, const fs::path &dataDir, Theme theme)
{
    std::ofstream file(exeDir / "launcher.ini", std::ios::binary | std::ios::trunc);
    if (!file)
        return false;
    file << "data_dir = " << dataDir.u8string() << "\n";
    file << "theme = " << (theme == Theme::Light ? "light" : "dark") << "\n";
    return (bool)file;
}

} // namespace

fs::path LoadDataDir(const fs::path &exeDir)
{
    std::istringstream lines(ReadFile(exeDir / "launcher.ini"));
    std::string line;
    while (std::getline(lines, line))
    {
        const IniLine parts = SplitLine(line);
        if (parts.isKey && Lower(parts.keyText) == "data_dir" && !parts.value.empty())
        {
            const fs::path chosen = fs::u8path(parts.value);
            return chosen.is_absolute() ? chosen : exeDir / chosen;
        }
    }
    return exeDir / "Data";
}

bool SaveDataDir(const fs::path &exeDir, const fs::path &dataDir)
{
    return SaveLauncherIni(exeDir, dataDir, LoadTheme(exeDir));
}

Theme LoadTheme(const fs::path &exeDir)
{
    std::istringstream lines(ReadFile(exeDir / "launcher.ini"));
    std::string line;
    while (std::getline(lines, line))
    {
        const IniLine parts = SplitLine(line);
        if (parts.isKey && Lower(parts.keyText) == "theme")
        {
            if (Lower(parts.value) == "light")
                return Theme::Light;
            if (Lower(parts.value) == "dark")
                return Theme::Dark;
        }
    }
    return Theme::Dark;
}

bool SaveTheme(const fs::path &exeDir, Theme theme)
{
    return SaveLauncherIni(exeDir, LoadDataDir(exeDir), theme);
}

QuickSettings ClampSettings(QuickSettings s)
{
    s.vsync = std::max(0, std::min(2, s.vsync));
    s.maxFps = std::max(30, std::min(1000, s.maxFps));
    s.shadowDistance = std::max(0, std::min(12000, s.shadowDistance));
    s.bloom = std::max(0.0, std::min(1.0, s.bloom));
    return s;
}

QuickSettings LoadQuickSettings(const fs::path &iniPath)
{
    QuickSettings settings;
    std::istringstream lines(ReadFile(iniPath));
    std::string line;
    while (std::getline(lines, line))
    {
        const IniLine parts = SplitLine(line);
        if (!parts.isKey)
            continue;
        if (const ManagedKey *key = FindKey(Lower(parts.keyText)))
            key->read(settings, parts.value);
    }
    return ClampSettings(settings);
}

bool SaveQuickSettings(const fs::path &iniPath, const QuickSettings &input, std::string *error)
{
    const QuickSettings settings = ClampSettings(input);
    const std::string text = ReadFile(iniPath);
    const std::string eol = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";

    std::vector<std::string> lines;
    {
        std::istringstream stream(text);
        std::string line;
        while (std::getline(stream, line))
        {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            lines.push_back(line);
        }
    }

    bool written[sizeof(kKeys) / sizeof(kKeys[0])] = {};
    for (std::string &line : lines)
    {
        const IniLine parts = SplitLine(line);
        if (!parts.isKey)
            continue;
        const std::string name = Lower(parts.keyText);
        for (size_t i = 0; i < sizeof(kKeys) / sizeof(kKeys[0]); ++i)
        {
            if (name != kKeys[i].name)
                continue;
            written[i] = true;
            line = parts.lead + parts.keyText + parts.beforeEq + "=" + (parts.afterEq.empty() ? " " : parts.afterEq) +
                   kKeys[i].write(settings) + parts.afterValue + parts.comment;
        }
    }
    for (size_t i = 0; i < sizeof(kKeys) / sizeof(kKeys[0]); ++i)
    {
        if (!written[i])
            lines.push_back(std::string(kKeys[i].name) + " = " + kKeys[i].write(settings));
    }

    std::string output;
    for (const std::string &line : lines)
        output += line + eol;

    fs::path temp = iniPath;
    temp += ".tmp";
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        file << output;
        file.close();
        if (!file)
        {
            if (error)
                *error = "Could not write " + temp.u8string();
            return false;
        }
    }
    std::error_code ec;
    fs::rename(temp, iniPath, ec);
    if (ec)
    {
        fs::remove(temp, ec);
        if (error)
            *error = "Could not replace " + iniPath.u8string();
        return false;
    }
    return true;
}

Args ParseArgs(const std::vector<std::string> &args)
{
    Args result;
    for (size_t i = 0; i < args.size() && result.error.empty(); ++i)
    {
        const std::string &arg = args[i];
        if (arg == "--play")
            result.play = true;
        else if (arg == "--studio")
            result.studio = true;
        else if (arg == "--version")
            result.version = true;
        else if (arg == "--help" || arg == "-h")
            result.help = true;
        else if (arg == "--data" && i + 1 < args.size())
            result.dataDir = fs::u8path(args[++i]), result.dataGiven = true;
        else if (arg.compare(0, 7, "--data=") == 0 && arg.size() > 7)
            result.dataDir = fs::u8path(arg.substr(7)), result.dataGiven = true;
        else
            result.error = "Unknown or incomplete argument: " + arg;
    }
    return result;
}

const char *HelpText()
{
    return "OpenNeoUA launcher\n"
           "\n"
           "  OpenNeoUA              open the launcher window\n"
           "  OpenNeoUA --play       start the game at once\n"
           "  OpenNeoUA --studio     open OpenNeoUA Studio at once\n"
           "  --data <folder>        use this Data folder (it is remembered)\n"
           "  --version              print the version\n"
           "  --help                 print this text\n";
}

} // namespace Launcher
