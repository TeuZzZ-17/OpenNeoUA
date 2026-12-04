// OpenNeoUA launcher: shared logic (settings, game folder checks, argument parsing).
// Portable C++17 with no platform API; the window or terminal front ends and the
// process launching live in launcher_win32.cpp and launcher_posix.cpp.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace Launcher
{
namespace fs = std::filesystem;

// Case-insensitive lookup of a child of `dir` (the games use mixed letter case). Empty when missing.
fs::path FindChildCI(const fs::path &dir, const std::string &name);

// First non-empty line of <exeDir>/VERSION, or "Experimental" when the file is missing or empty.
std::string ReadVersion(const fs::path &exeDir);

// Folder that holds `Data`: the parent when `dataDir` is named Data, else `dataDir` itself.
fs::path GameRootFromDataDir(const fs::path &dataDir);

enum class DataStatus
{
    Ready,
    MissingOriginalGame,
    InvalidFolder
};

struct DataCheck
{
    DataStatus status = DataStatus::InvalidFolder;
    std::string message;
};

// Looks for OpenNeoUA.ini and for the data of the original game inside `dataDir`.
DataCheck CheckDataDir(const fs::path &dataDir);

// <exeDir>/launcher.ini holds the chosen Data folder and UI theme; missing keys fall back to defaults.
enum class Theme
{
    Dark,
    Light
};

fs::path LoadDataDir(const fs::path &exeDir);
bool SaveDataDir(const fs::path &exeDir, const fs::path &dataDir);
Theme LoadTheme(const fs::path &exeDir);
bool SaveTheme(const fs::path &exeDir, Theme theme);

// The OpenNeoUA.ini keys the launcher edits. Defaults match the shipped OpenNeoUA.ini.
struct QuickSettings
{
    int vsync = 2;               // gfx.vsync 0~2
    int maxFps = 240;            // gfx.maxfps 30~1000
    bool dynamicLights = true;   // gfx.dynamic_lights
    int shadowDistance = 4052;   // gfx.shadow_distance 0~12000
    double bloom = 0.60;         // gfx.bloom 0.00~1.00
    bool mipmaps = true;         // gfx.mipmaps
    bool retroInterface = true;  // ui.retro_interface
    bool retroCursors = true;    // ui.retro_cursors
    bool cockpitCamera = true;   // game.cockpit_camera
    bool playAsOtherFactions = true; // game.play_as_other_factions
    bool crashDiagnostics = false;   // game.crash_diagnostics
};

// Brings every value inside its allowed range.
QuickSettings ClampSettings(QuickSettings settings);

// Reads the keys that are present; the others keep their default.
QuickSettings LoadQuickSettings(const fs::path &iniPath);

// Rewrites only the managed keys. Comments, other keys, key order and line endings stay;
// a managed key that is missing is appended. The file is replaced atomically.
bool SaveQuickSettings(const fs::path &iniPath, const QuickSettings &settings, std::string *error);

struct Args
{
    bool play = false;
    bool studio = false;
    bool version = false;
    bool help = false;
    bool dataGiven = false;
    fs::path dataDir;
    std::string error; // first problem found, empty when the arguments are valid
};

// `args` are UTF-8 and do not include the program name.
Args ParseArgs(const std::vector<std::string> &args);

const char *HelpText();

// --- Platform hooks (implemented by launcher_win32.cpp / launcher_posix.cpp) ---

fs::path ExecutableDir();
bool LaunchEngine(const fs::path &exeDir, const fs::path &dataDir, std::string *error);
bool LaunchStudio(const fs::path &exeDir, const fs::path &dataDir, std::string *error);
void OpenFolder(const fs::path &folder);

} // namespace Launcher
