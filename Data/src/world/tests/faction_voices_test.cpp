// The voices of the factions in network games: who has one, what comes before it, and
// whether every file is there. Runs in the project folder without the original game.
#include "world/speech.h"
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>
#undef main

static int checks=0, failures=0;
#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; std::printf("FAIL %d %s\n", __LINE__, #expr); } } while (false)

int main()
{
    using namespace World::Speech;
    namespace fs = std::filesystem;
    const int ready = EventIndexFromKey("unit_ready");
    CHECK(ready >= 0);

    for (int owner = 0; owner <= 8; ++owner)
    {
        const bool own = owner == 2 || owner == 4 || owner == 5 || owner == 6;
        const std::string root = FactionPackRoot(owner);
        CHECK(root.empty() == !own);
        // Only in network games, and only for these four.
        CHECK(UnitEventPaths("", ready, owner, false).empty());
        CHECK(UnitEventPaths("0", ready, owner, true).size() == (own ? 1u : 0u));
        // What a script names comes first.
        const std::vector<std::string> both = UnitEventPaths("sounds/custom/", ready, owner, true);
        CHECK(both.size() == (own ? 2u : 1u) && both[0] == "sounds/custom/unit_ready");
        CHECK(!own || both[1] == root + "/unit_ready");
        // The same folder is not tried twice.
        CHECK(!own || UnitEventPaths(root + "/", ready, owner, true).size() == 1);
        CHECK(UnitEventPaths("sounds/custom", EventCount, owner, true).empty());
        if (!own)
            continue;

        // The path is written in lower case, the folders on the disk are not.
        const fs::path folder = fs::path("Data/Sounds/Speech/Voicesets") / fs::path(root).filename();
        for (size_t event = 0; event < EventCount; ++event)
        {
            int variants = 0;
            for (const auto &file : fs::directory_iterator(folder))
                variants += IsVariantFilename(file.path().filename().string(), EventKey(event));
            // The Taerkasten have nothing to say when they are idle.
            CHECK(variants == (owner == 4 && std::string(EventKey(event)) == "unit_idle" ? 0 : 2));
        }
    }

    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    return failures ? 1 : 0;
}
