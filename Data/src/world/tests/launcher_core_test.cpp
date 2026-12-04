// Standalone unit test for OpenNeoUA launcher_core logic.
#include "launcher/launcher_core.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace fs = std::filesystem;

static std::string ReadAll(const fs::path &p)
{
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

static void WriteAll(const fs::path &p, const std::string &text)
{
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << text;
}

int main()
{
    const fs::path tmp = fs::temp_directory_path() / "openneoua_launcher_core_test";
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);

    // 1. ReadVersion: fallback and explicit VERSION file
    assert(Launcher::ReadVersion(tmp) == "Experimental");
    WriteAll(tmp / "VERSION", "\n  0.1.0-exp  \r\nignored line\n");
    assert(Launcher::ReadVersion(tmp) == "0.1.0-exp");

    // 2. GameRootFromDataDir
    assert(Launcher::GameRootFromDataDir(tmp / "Data") == tmp);
    assert(Launcher::GameRootFromDataDir(tmp / "data/") == tmp);
    assert(Launcher::GameRootFromDataDir(tmp / "CustomRoot") == tmp / "CustomRoot");

    // 3. CheckDataDir states
    const fs::path dataDir = tmp / "Data";
    assert(Launcher::CheckDataDir(dataDir).status == Launcher::DataStatus::InvalidFolder);
    fs::create_directories(dataDir, ec);
    WriteAll(dataDir / "OpenNeoUA.ini", "gfx.vsync = 2\n");
    assert(Launcher::CheckDataDir(dataDir).status == Launcher::DataStatus::MissingOriginalGame);

    fs::create_directories(dataDir / "Sets" / "Set1" / "Objects", ec);
    WriteAll(dataDir / "Sets" / "Set1" / "Objects" / "SET.BAS", "stub");
    assert(Launcher::CheckDataDir(dataDir).status == Launcher::DataStatus::Ready);

    // 4. LoadDataDir / SaveDataDir & LoadTheme / SaveTheme
    assert(Launcher::LoadDataDir(tmp) == tmp / "Data");
    assert(Launcher::LoadTheme(tmp) == Launcher::Theme::Dark);
    const fs::path customData = tmp / "OtherData";
    assert(Launcher::SaveDataDir(tmp, customData));
    assert(Launcher::LoadDataDir(tmp) == customData);
    assert(Launcher::SaveTheme(tmp, Launcher::Theme::Light));
    assert(Launcher::LoadTheme(tmp) == Launcher::Theme::Light);
    assert(Launcher::LoadDataDir(tmp) == customData);
    assert(Launcher::SaveTheme(tmp, Launcher::Theme::Dark));
    assert(Launcher::LoadTheme(tmp) == Launcher::Theme::Dark);

    // 5. Comment-preserving QuickSettings round-trip
    const fs::path iniPath = dataDir / "OpenNeoUA.ini";
    WriteAll(iniPath,
             "; Header comment\r\n"
             "gfx.vsync = 1 ; keep inline comment\r\n"
             "gfx.maxfps = 144\r\n"
             "gfx.dynamic_lights = no\r\n"
             "gfx.bloom = 0.25\r\n"
             "custom.unrelated = 42\r\n");

    Launcher::QuickSettings loaded = Launcher::LoadQuickSettings(iniPath);
    assert(loaded.vsync == 1);
    assert(loaded.maxFps == 144);
    assert(loaded.dynamicLights == false);
    assert(loaded.bloom > 0.24 && loaded.bloom < 0.26);

    loaded.vsync = 2;
    loaded.maxFps = 9999; // clamped to 1000
    loaded.dynamicLights = true;
    loaded.bloom = 0.85;
    loaded.crashDiagnostics = true;
    std::string err;
    assert(Launcher::SaveQuickSettings(iniPath, loaded, &err));

    const std::string saved = ReadAll(iniPath);
    assert(saved.find("; Header comment\r\n") != std::string::npos);
    assert(saved.find("gfx.vsync = 2 ; keep inline comment\r\n") != std::string::npos);
    assert(saved.find("gfx.maxfps = 1000\r\n") != std::string::npos);
    assert(saved.find("gfx.dynamic_lights = yes\r\n") != std::string::npos);
    assert(saved.find("gfx.bloom = 0.85\r\n") != std::string::npos);
    assert(saved.find("custom.unrelated = 42\r\n") != std::string::npos);
    assert(saved.find("game.crash_diagnostics = yes\r\n") != std::string::npos);

    // 6. ParseArgs
    const Launcher::Args a1 = Launcher::ParseArgs({"--play", "--data", "C:/Game/Data"});
    assert(a1.error.empty() && a1.play && !a1.studio && a1.dataGiven && a1.dataDir == fs::path("C:/Game/Data"));
    const Launcher::Args a2 = Launcher::ParseArgs({"--bogus"});
    assert(!a2.error.empty());

    fs::remove_all(tmp, ec);
    std::cout << "launcher_core_test PASSED\n";
    return 0;
}
