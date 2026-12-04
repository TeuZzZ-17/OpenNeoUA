// OpenNeoUA POSIX launcher (Linux / macOS).
#include "launcher_core.h"

#include <cstdlib>
#include <iostream>
#include <limits.h>
#include <sys/types.h>
#include <unistd.h>
#include <vector>

namespace Launcher
{
namespace
{

bool SpawnDetached(const std::vector<std::string> &argv, const fs::path &workDir,
                   const std::string *onuaDataEnv, std::string *error)
{
    const pid_t pid = fork();
    if (pid < 0)
    {
        if (error)
            *error = "fork() failed.";
        return false;
    }
    if (pid == 0)
    {
        if (!workDir.empty())
            (void)chdir(workDir.c_str());
        if (onuaDataEnv)
            setenv("ONUA_DATA", onuaDataEnv->c_str(), 1);
        std::vector<char *> cargs;
        for (const std::string &a : argv)
            cargs.push_back(const_cast<char *>(a.c_str()));
        cargs.push_back(nullptr);
        execvp(cargs[0], cargs.data());
        _exit(127);
    }
    return true;
}

} // namespace

fs::path ExecutableDir()
{
    char buf[PATH_MAX] = {};
    const ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n > 0)
    {
        buf[n] = '\0';
        return fs::path(buf).parent_path();
    }
    return fs::current_path();
}

bool LaunchEngine(const fs::path &exeDir, const fs::path &dataDir, std::string *error)
{
    const fs::path engineExe = exeDir / "bin" / "OpenNeoUA_Engine";
    std::error_code ec;
    if (!fs::is_regular_file(engineExe, ec))
    {
        if (error)
            *error = "Engine binary not found: " + engineExe.u8string();
        return false;
    }
    const fs::path gameRoot = GameRootFromDataDir(dataDir);
    return SpawnDetached({engineExe.string(), "--gamedir", gameRoot.string()}, gameRoot, nullptr, error);
}

bool LaunchStudio(const fs::path &exeDir, const fs::path &dataDir, std::string *error)
{
    const fs::path studioDir = exeDir / "OpenNeoUAStudio";
    const fs::path runner = studioDir / "run_OpenNeoUAStudio.sh";
    std::error_code ec;
    const std::string envVal = dataDir.string();
    if (fs::is_regular_file(runner, ec))
        return SpawnDetached({"bash", runner.string()}, studioDir, &envVal, error);

    const fs::path mainPy = studioDir / "main.py";
    if (fs::is_regular_file(mainPy, ec))
        return SpawnDetached({"python3", mainPy.string()}, studioDir, &envVal, error);

    if (error)
        *error = "OpenNeoUA Studio not found in: " + studioDir.u8string();
    return false;
}

void OpenFolder(const fs::path &folder)
{
    std::string err;
    SpawnDetached({"xdg-open", folder.string()}, fs::path(), nullptr, &err);
}

} // namespace Launcher

int main(int argc, char *argv[])
{
    using namespace Launcher;

    std::vector<std::string> cliArgs;
    for (int i = 1; i < argc; ++i)
        cliArgs.emplace_back(argv[i]);

    const Args args = ParseArgs(cliArgs);
    const fs::path exeDir = ExecutableDir();
    const std::string version = ReadVersion(exeDir);

    if (!args.error.empty())
    {
        std::cerr << args.error << "\n\n" << HelpText();
        return 1;
    }
    if (args.help)
    {
        std::cout << HelpText();
        return 0;
    }
    if (args.version)
    {
        std::cout << version << "\n";
        return 0;
    }

    fs::path dataDir = args.dataGiven ? args.dataDir : LoadDataDir(exeDir);
    if (args.dataGiven)
        SaveDataDir(exeDir, dataDir);

    if (args.play || args.studio)
    {
        std::string err;
        if (args.play && !LaunchEngine(exeDir, dataDir, &err))
        {
            std::cerr << "Error: " << err << "\n";
            return 1;
        }
        if (args.studio && !LaunchStudio(exeDir, dataDir, &err))
        {
            std::cerr << "Error: " << err << "\n";
            return 1;
        }
        return 0;
    }

    while (true)
    {
        const DataCheck chk = CheckDataDir(dataDir);
        std::cout << "\n=== OpenNeoUA Launcher (" << version << ") ===\n"
                  << "Data: " << dataDir.string() << "\n"
                  << "Status: " << chk.message << "\n\n"
                  << "  [1] Play OpenNeoUA\n"
                  << "  [2] Open OpenNeoUA Studio\n"
                  << "  [3] Change Data folder\n"
                  << "  [Q] Quit\n> ";
        std::string choice;
        if (!std::getline(std::cin, choice))
            break;
        if (choice == "1")
        {
            std::string err;
            if (!LaunchEngine(exeDir, dataDir, &err))
                std::cerr << "Error: " << err << "\n";
        }
        else if (choice == "2")
        {
            std::string err;
            if (!LaunchStudio(exeDir, dataDir, &err))
                std::cerr << "Error: " << err << "\n";
        }
        else if (choice == "3")
        {
            std::cout << "Enter Data folder path: ";
            std::string next;
            if (std::getline(std::cin, next) && !next.empty())
            {
                dataDir = fs::path(next);
                SaveDataDir(exeDir, dataDir);
            }
        }
        else if (choice == "q" || choice == "Q")
        {
            break;
        }
    }
    return 0;
}
