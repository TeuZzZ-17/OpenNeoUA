// State of the open Database/Workshop screen (lists, card, preview, font, audio), its layout and the benchmark run mode.
#ifndef GAME_DATABASE_SESSION_H
#define GAME_DATABASE_SESSION_H

#include "game/model_preview.h"
#include "world/database_catalog.h"

// One Workshop list row: a group title (header, id = group: 0 Host Stations,
// 1 Units, 2 Buildings) or an element; a mounted gun has parent = the id of
// the element it is mounted on, otherwise -1.
struct WorkshopRow
{
    int category = 0;
    int id = -1;
    int parent = -1;
    int parentCategory = -1;
    bool header = false;
    bool forSale = false;
};

// One Workshop stat line: blocks lit (base), glowing blocks gained (glow) out
// of total, optional value text and the cost of the next level (-1 = none).
struct WorkshopStatRow
{
    Workshop::Stat stat = Workshop::Stat::Attack;
    std::string label;
    int base = 0, glow = 0, total = 10;
    std::string value;
    bool upgradable = false;
    bool maxed = false; // upgradable stat already at its top level
    bool blue = false;  // blocks drawn deep blue (Upgrades Left)
    bool nullBar = false; // stat value is zero: draw a horizontal cyan line instead of empty blocks
    int64_t cost = -1;
};

struct DatabaseSession
{
    DatabaseSession();
    ~DatabaseSession();
    bool LoadResources();
    void LoadDetailFont(int size);
    bool LoadDefinitions(const NC_STACK_ypaworld &source);
    uint64_t definitionHash = 0;
    bool definitionsComplete = true;
    void LoadWorkshopList(const NC_STACK_ypaworld &profile);
    void StopAudio();
    void SelectAudio(const World::TVhclSound *definition, bool loop);

    std::unique_ptr<NC_STACK_ypaworld> resources;
    std::unique_ptr<NC_STACK_ypaworld> definitions;
    World::Database::Catalog catalog;
    World::Database::Card card;
    ModelPreview preview;
    std::unique_ptr<TileMap> icons;
    TTF_Font *detailFont = nullptr;
    int detailFontSize = 0;
    std::map<std::pair<TTF_Font *, std::string>, SDL_Surface *> captions;
    std::vector<WorkshopRow> workshopRows;
    std::vector<WorkshopStatRow> statRows;
    std::string transactionMessage;
    uint32_t transactionMessageTime = 0;
    static constexpr uint32_t MessageMs = 5000;
    int flashStatRow = -1;
    uint32_t flashStatTime = 0;
    static constexpr uint32_t FlashMs = 260;
    void Say(const std::string &message, uint32_t now) { transactionMessage = message; transactionMessageTime = now; }
    bool HasMessage(uint32_t now) const { return !transactionMessage.empty() && now - transactionMessageTime < MessageMs; }
    std::vector<std::string> text;
    std::vector<std::pair<int,int>> weaponRows;
    std::vector<std::pair<int,int>> versusRows;
    TSndCarrier carrier;
    World::TVhclSound sound;
    int angle = 0, rotationTime = 0;
    bool loaded = false;
};

int RunWorkshopBenchmark(NC_STACK_ypaworld &world, int argument);

// One layout is used for controls, model fitting and the information panel.
struct DatabaseLayout
{
    enum { ListButton=2200, ListEvent=2300, MaxRows=64, PlusButton=2050, PlusEvent=2150, StatRows=9, StatSlots=6 };
    // Database: StatSlots bars then Score, statLine apart, at the same place for units and buildings.
    // Workshop: stat lines run below the preview from statsTop, one per line.
    int line, rows, listTop, listWidth, right, width, previewTop, previewWidth,
        previewHeight, statsLeft, statsWidth, textTop, bottom, detailLine, statsTop, statLine;
    static DatabaseLayout For(const NC_STACK_ypaworld &world, bool workshop=false);
};

#endif
