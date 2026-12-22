// Every installed level script must parse, even when it includes an original script
// that the modern .cfg layout replaced (Startup2.scr, Net_ypa.scr...).
#include <bits/stdc++.h>
#define protected public
#define private public
#include "game/yw.h"
#include "game/yw_internal.h"
#include "common/env.h"
#include "world/parsers.h"
#undef protected
#undef private
#undef main

extern int RegisterNucleusClasses();

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    FSMgr::iDir::setBaseDir("");
    Common::Env.SetPrefix("data", "Data");
    Common::Env.SetPrefix("env", "Data/Env");
    Common::Env.SetPrefix("levels", "data:levels");
    Common::Env.SetPrefix("rsrc", "data:");
    RegisterNucleusClasses();

    int checks = 0, failures = 0;
    for (const char *folder : {"single", "multi"})
    {
        const std::filesystem::path root = std::filesystem::path("Data/Levels") / folder;
        if ( !std::filesystem::is_directory(root) )
            continue;

        for (const auto &entry : std::filesystem::directory_iterator(root))
        {
            std::string extension = entry.path().extension().string();
            std::transform(extension.begin(), extension.end(), extension.begin(), ::tolower);
            if ( extension != ".ldf" )
                continue;

            // A fresh world per level: a script must not depend on the previous one.
            auto world = std::make_unique<NC_STACK_ypaworld>();
            world->_vhclProtos.resize(NC_STACK_ypaworld::NUM_VHCL_PROTO);
            world->_weaponProtos.resize(NC_STACK_ypaworld::NUM_WEAPON_PROTO);
            world->_buildProtos.resize(NC_STACK_ypaworld::NUM_BUILD_PROTO);
            world->_roboProtos.resize(1);

            TLevelDescription map;
            const std::string name = std::string("levels:") + folder + "/" + entry.path().filename().string();
            ++checks;
            if ( !world->sub_4DA41C(&map, name) || !map.IsOk() )
            {
                ++failures;
                std::printf("FAIL %s does not load\n", name.c_str());
            }
            // Network levels bring their own prototypes; an empty table means the include was lost.
            else if ( !std::strcmp(folder, "multi") && world->_vhclProtos[1].name.empty() )
            {
                ++failures;
                std::printf("FAIL %s loads without the network prototypes\n", name.c_str());
            }
        }
    }

    std::printf("%d level scripts, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
