// State of the open Database/Workshop screen (lists, card, preview, font, audio), its layout and the benchmark run mode.
#include "game/database_session.h"
#include "world/workshop_benchmark.h"
#include "game/yw.h"
#include "game/yw_internal.h"
#include "common/env.h"
#include "platform/wav.h"
#include <algorithm>
#include <set>
#include "world/parsers.h"
#include <functional>
#include <cctype>
#include <cstdlib>
#include <new>
#include <cmath>
#include <fstream>
#include <iomanip>
#include "system/system.h"
#include "locale/locale.h"

namespace {
template<class Prototype> void ResetCatalogPrototype(const Prototype &prototype)
{
    // Another script may redefine this ID. Release its owned models first.
    auto &value=const_cast<Prototype &>(prototype);
    value.~Prototype();new(&value) Prototype();
}
bool CatalogID(const std::string &text,size_t count,long &id)
{
    char *end=nullptr;id=std::strtol(text.c_str(),&end,0);
    return !text.empty()&&end!=text.c_str()&&!*end&&id>=0&&(size_t)id<count;
}

}

extern int vertMenuSpace;
extern int yw_MBLoadSet(NC_STACK_ypaworld *, int);

DatabaseSession::DatabaseSession() { carrier.Resize(1); }

DatabaseSession::~DatabaseSession()
{
    StopAudio();
    for(auto &entry:captions)SDL_DestroySurface(entry.second);
    if(detailFont)TTF_CloseFont(detailFont);
    preview.Clear();
    if (resources)
    {
        resources->ClearProceduralEnergyFX();
        resources->ClearSharedExternalBases();
        resources->ClearSharedExternalMeshes();
        resources->ClearOverrideModels();
        resources->_vhclModels.clear();
        resources->FreeLegos();
        resources->FreeFillers();
        if (resources->_setData) resources->_setData->Delete();
        resources->_setData = nullptr;
    }
}

bool DatabaseSession::LoadResources()
{
    if (resources) return loaded;
    resources.reset(new NC_STACK_ypaworld());
    resources->_normalVizLimit = 16000;
    resources->_normalFadeLength = 100;
    const std::string previous = Common::Env.GetPrefix("rsrc");
    loaded = yw_MBLoadSet(resources.get(),1) != 0;
    // Gameplay loads type_ns.font from Data/Fonts, not the shell's Set46 fonts.
    Common::Env.SetPrefix("rsrc","data:fonts");
    icons.reset(resources->yw_LoadFont("type_ns.font"));
    Common::Env.SetPrefix("rsrc",previous);
    return loaded;
}

void DatabaseSession::LoadDetailFont(int size)
{
    if(detailFont&&detailFontSize==size)return;
    for(auto &entry:captions)SDL_DestroySurface(entry.second);
    captions.clear();
    if(detailFont)TTF_CloseFont(detailFont);
    const auto parts=Stok::Split(System::ResolveMenuFontDescr(Locale::Text::Font()),",");
    detailFont=parts.empty()?nullptr:System::LoadFont(parts[0],size);
    detailFontSize=size;
}

void DatabaseSession::StopAudio()
{
    SFXEngine::SFXe.StopCarrier(&carrier);
    carrier.Resize(1);
    sound.ClearSounds();
}

void DatabaseSession::SelectAudio(const World::TVhclSound *definition, bool loop)
{
    StopAudio();
    if (!definition) return;
    // Copy only authored metadata. Loaded sample pointers remain owned by their
    // original carrier; the preview owns and frees its own sample references.
    sound.MainSample.Name = definition->MainSample.Name;
    sound.ExtSamples.resize(definition->ExtSamples.size());
    for (size_t i=0;i<sound.ExtSamples.size();++i)
        sound.ExtSamples[i].Name = definition->ExtSamples[i].Name;
    sound.extS = definition->extS;
    for (auto &fragment : sound.extS)
    {
        fragment.Sample = nullptr;
        fragment.rlOffset = 0;
        fragment.rlSmplCnt = 0;
    }
    sound.volume = definition->volume;
    sound.SetPitchRange(definition->pitch_min,definition->pitch_max);
    sound.LoadSamples();
    auto &output = carrier.Sounds[0];
    output.Volume = sound.volume;
    output.PSample = sound.MainSample.Sample ? sound.MainSample.Sample->GetSampleData() : nullptr;
    output.PFragments = sound.extS.empty() ? nullptr : &sound.extS;
    output.SetFragmented(output.PFragments != nullptr);
    output.SetLoop(loop);
    sound.ConfigureSoundSource(output);
    // Menu previews have no world-space attenuation, shakes or palette effects.
    if (output.PSample || output.PFragments) SFXEngine::SFXe.startSound(&carrier,0);
}

bool DatabaseSession::LoadDefinitions(const NC_STACK_ypaworld &source)
{
    definitions.reset(new NC_STACK_ypaworld());
    definitions->_vhclProtos.resize(source.GetVhclProtos().size());
    definitions->_weaponProtos.resize(source.GetWeaponsProtos().size());
    definitions->_buildProtos.resize(source.GetBuildProtos().size());
    definitions->_roboProtos.reserve(NC_STACK_ypaworld::NUM_ROBO_PROTO);
    definitions->_roboProtos.resize(1);
    Engine::StringList lines;
    std::set<std::string> visited;
    std::vector<std::string> geometryDefinitions;
    // Expand the manifest in authored order, then add loose scripts once.
    std::function<void(const std::string &)> read = [&](const std::string &path) {
        const auto *node=FSMgr::iDir::findNode(Common::Env.ApplyPrefix(path));
        std::string key=node?node->getPath():Common::Env.ApplyPrefix(path);
        std::transform(key.begin(),key.end(),key.begin(),[](unsigned char c){return std::tolower(c);});
        if(!visited.insert(key).second)return;
        auto file=uaOpenFile(path,"r");if(!file.OK())return;
        std::string line;
        while(file.ReadLine(&line))
        {
            Stok tokens(line," \t\r\n=");std::string command,value;
            tokens.GetNext(&command);tokens.GetNext(&value);
            if(!StriCmp(command,"include"))read(value);
            else lines.push_back(line);
        }
    };
    read(source._initScriptFilePath);
    Engine::StringList manifestLines;manifestLines.swap(lines);
    // The original single-player manifest keeps its own include order and wins
    // over the other original scripts (multiplayer NET_*/INET* and the like).
    if(uaFileExist("data:scripts/startup.scr"))read("data:scripts/startup.scr");
    Engine::StringList originalLines;originalLines.swap(lines);
    std::function<void(const std::string &)> scan = [&](const std::string &dir) {
        std::vector<std::string> dirs,files;
        auto it=uaOpenDir(dir);FSMgr::iNode *node=nullptr;
        while(it&&it.getNext(&node))
        {
            if(!node)continue;
            const auto path=dir+node->getName();
            if(node->getType()==FSMgr::iNode::NTYPE_DIR)
            {
                const auto name=node->getName();
                if(!name.empty()&&name[0]!='.'&&StriCmp(name,"Save")&&StriCmp(name,"Build")&&StriCmp(name,"src"))
                    dirs.push_back(path+"/");
            }
            else
            {
                const auto dot=path.find_last_of('.');
                if(dot!=std::string::npos&&(!StriCmp(path.substr(dot),".scr")||!StriCmp(path.substr(dot),".cfg")))files.push_back(path);
                else if(dot!=std::string::npos&&(!StriCmp(path.substr(dot),".collision")||
                                                !StriCmp(path.substr(dot),".sector")))
                    geometryDefinitions.push_back(path);
            }
        }
        std::sort(files.begin(),files.end());std::sort(dirs.begin(),dirs.end());
        for(const auto &path:files)read(path);
        for(const auto &path:dirs)scan(path);
    };
    scan("");
    // Active-manifest definitions win when other game modes reuse the same IDs.
    lines.splice(lines.end(),originalLines);
    lines.splice(lines.end(),manifestLines);
    definitionHash = 14695981039346656037ull;
    auto hash = [&](const std::string &value) {
        for (const unsigned char ch : value)
            definitionHash = (definitionHash ^ ch) * 1099511628211ull;
        definitionHash = (definitionHash ^ 10) * 1099511628211ull;
    };
    // Bump when a change to the benchmark invalidates existing measurements.
    hash("workshop-benchmark-v9-opening");
    for (const auto &line : lines)
        hash(line);
    for (const auto *name : {"data:set1/scripts/set.sdf", "data:set2/scripts/set.sdf", "data:set3/scripts/set.sdf",
                            "data:set4/scripts/set.sdf", "data:set5/scripts/set.sdf", "data:set6/scripts/set.sdf"})
    {
        auto file = uaOpenFile(name, "r");
        std::string line;
        while (file.OK() && file.ReadLine(&line))
            hash(line);
    }
    std::sort(geometryDefinitions.begin(), geometryDefinitions.end());
    for (const auto &name : geometryDefinitions)
    {
        hash(name);
        auto file = uaOpenFile(name, "r");
        std::string line;
        while (file.OK() && file.ReadLine(&line))
            hash(line);
    }
    const auto previous=Common::Env.SetPrefix("rsrc","data:");
    // Named special prototypes use a forced ID in their gameplay loader.
    // The catalog accepts the numeric IDs of ordinary script definitions.
    struct CatalogVehicleParser : World::Parsers::VhclProtoParser {
        const NC_STACK_ypaworld &source;
        size_t count;
        CatalogVehicleParser(NC_STACK_ypaworld *world,size_t size):World::Parsers::VhclProtoParser(world),source(*world),count(size){}
        bool IsScope(ScriptParser::Parser &parser,const std::string &word,const std::string &opt) override
        {
            if(!StriCmp(word,"new_vehicle")||!StriCmp(word,"modify_vehicle"))
            {
                long id=0;
                if(!CatalogID(opt,count,id))return false;
                if(!StriCmp(word,"new_vehicle"))ResetCatalogPrototype(source.GetVhclProtos()[id]);
            }
            return World::Parsers::VhclProtoParser::IsScope(parser,word,opt);
        }
    };
    struct CatalogWeaponParser : World::Parsers::WeaponProtoParser {
        const NC_STACK_ypaworld &source;
        CatalogWeaponParser(NC_STACK_ypaworld *w):World::Parsers::WeaponProtoParser(w),source(*w){}
        bool IsScope(ScriptParser::Parser &parser,const std::string &word,const std::string &opt) override
        {
            if(!StriCmp(word,"new_weapon")||!StriCmp(word,"modify_weapon"))
            {
                long id=0;if(!CatalogID(opt,source.GetWeaponsProtos().size(),id))return false;
                if(!StriCmp(word,"new_weapon"))ResetCatalogPrototype(source.GetWeaponsProtos()[id]);
            }
            return World::Parsers::WeaponProtoParser::IsScope(parser,word,opt);
        }
    };
    // Status and decal profiles resolve exactly as in LoadProtosScript, so the
    // score sees every Buff and Debuff the units really carry.
    ScriptParser::HandlersList handlers{
        new World::Parsers::BuffProfileParser(&definitions->_buffProfiles),
        new World::Parsers::DebuffProfileParser(&definitions->_debuffProfiles),
        new World::Parsers::DecalProfileParser(&definitions->_decalProfiles),
        new CatalogVehicleParser(definitions.get(),definitions->GetVhclProtos().size()),
        new CatalogWeaponParser(definitions.get()),
        new World::Parsers::BuildProtoParser(definitions.get())};
    const bool ok=ScriptParser::ParseStringList(lines,handlers,ScriptParser::FLAG_NO_INCLUDE);
    definitions->ResolveStatusProfileLinks();
    Common::Env.SetPrefix("rsrc",previous);
    catalog.Build(*definitions);
    return ok;
}

int RunWorkshopBenchmark(NC_STACK_ypaworld &world, int argument)
{
    const auto &arguments = System::GetCmdLineArray();
    if (argument + 6 >= static_cast<int>(arguments.size()))
        return 2;
    const int requestedCategory = std::atoi(arguments[argument + 2].c_str());
    const int requestedId = std::atoi(arguments[argument + 3].c_str());
    if (requestedCategory != -1 && requestedCategory != 0 && requestedCategory != 2)
        return 2;
    DatabaseSession session;
    session.LoadDefinitions(world);
    if (session.catalog.Entries(0).empty() && session.catalog.Entries(2).empty())
    {
        std::ofstream diagnostic(arguments[argument + 1], std::ios::trunc);
        diagnostic << "No catalogue entries. Manifest hash " << session.definitionHash
                   << ", vehicle slots " << world.GetVhclProtos().size() << '\n';
        if (world.GetVhclProtos().size() > 1)
        {
            const auto &active = world.GetVhclProtos()[1];
            const auto &parsed = session.definitions->GetVhclProtos()[1];
            diagnostic << "Active unit 1: " << active.Index << ' ' << active.type_icon << ' ' << active.type_icon_defined
                       << ", parsed: " << parsed.Index << ' ' << parsed.type_icon << ' ' << parsed.type_icon_defined << '\n';
        }
        return 3;
    }
    const bool set1Loaded = requestedCategory == 0 || world.yw_LoadSet(1);
    Workshop::VehicleLevels vehicle;
    Workshop::BuildingLevels building;
    using Workshop::Stat;
    vehicle.Set(Stat::Attack, std::atoi(arguments[argument + 4].c_str()));
    vehicle.Set(Stat::Defense, std::atoi(arguments[argument + 5].c_str()));
    vehicle.Set(Stat::Speed, std::atoi(arguments[argument + 6].c_str()));
    if (argument + 7 < static_cast<int>(arguments.size()))
        vehicle.Set(Stat::Radar, std::atoi(arguments[argument + 7].c_str()));
    building.Set(Stat::Attack, vehicle.Get(Stat::Attack));
    building.Set(Stat::Defense, vehicle.Get(Stat::Defense));
    building.Set(Stat::Radar, vehicle.Get(Stat::Radar));
    std::ofstream output(arguments[argument + 1], std::ios::trunc);
    output << session.definitionHash << '\n' << std::setprecision(17);
    auto measure = [&](int category, int id) {
        World::Database::TrialResult trial;
        try
        {
            trial = World::Database::Benchmark(*session.definitions, world, category, id, vehicle, building);
        }
        catch (const std::exception &error)
        {
            std::fprintf(stderr, "Workshop trial %d/%d: %s\n", category, id, error.what());
        }
        output << category << ' ' << id << ' ' << trial.valid << ' ' << trial.dps << ' '
               << trial.opening << ' ' << trial.defense << ' ' << trial.agility << ' ' << trial.recovery << '\n';
        output.flush();
    };
    if (requestedCategory <= 0)
        for (const int id : session.catalog.Entries(0))
            if (requestedCategory < 0 || requestedId == id)
                measure(0, id);

    std::vector<int> buildings;
    if (requestedCategory != 0)
        for (const int id : session.catalog.Entries(2))
            if (requestedCategory < 0 || requestedId == id)
                buildings.push_back(id);
    for (const int set : {1, 2, 3, 4, 5, 6})
    {
        if (buildings.empty())
            break;
        if (set == 1 ? !set1Loaded : !world.yw_LoadSet(set))
            continue;
        buildings.erase(std::remove_if(buildings.begin(), buildings.end(), [&](int id) {
            auto &proto = session.definitions->GetBuildProtos()[id];
            if (!proto.sector_file.empty())
            {
                const int slot = world.ResolveExternalSector(proto.sector_file);
                if (slot < 0)
                    return false;
                proto.SecType = slot;
            }
            const auto *sector = world.GetSectorDescriptor(proto.SecType);
            const int size = sector && sector->SectorType == 1 ? 1 : 3;
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x)
                    if (!sector || !sector->SubSectors.Get(x, y))
                        return false;
            measure(2, id);
            return true;
        }), buildings.end());
    }
    for (const int id : buildings)
        output << "2 " << id << " 0 0 0 0 -1 0\n";
    output.close();
    if (!output)
        return 5;
    if (requestedCategory < 0 && argument + 9 < static_cast<int>(arguments.size()) &&
        arguments[argument + 8] == "--cache-workshop-benchmark")
    {
        if (!SDL_RenamePath(arguments[argument + 1].c_str(), arguments[argument + 9].c_str()))
            return 5;
    }
    return 0;
}

// Workshop: Host Stations, Units and Buildings under their titles, each element
// followed by its mounted guns (one row per gun type), plus authored vehicle offers.
void DatabaseSession::LoadWorkshopList(const NC_STACK_ypaworld &profile)
{
    workshopRows.clear();
    if(!definitions)return;
    const auto &vehicles=definitions->GetVhclProtos();
    const auto &buildings=definitions->GetBuildProtos();
    auto visibleVehicle=[&](int id){
        return id>0&&id<(int)vehicles.size()&&vehicles[id].Index>=0&&!vehicles[id].disable_database;
    };
    auto less=[&](int category,int a,int b){return World::Database::EntryNameLess(*definitions,category,a,b);};
    auto element=[&](int category,int id,int parent,bool forSale=false,int parentCategory=-1){
        WorkshopRow row;row.category=category;row.id=id;row.parent=parent;row.parentCategory=parentCategory;row.forSale=forSale;
        workshopRows.push_back(row);
    };
    auto guns=[&](int category,int parent){
        std::set<int> seen;
        auto add=[&](int gun){if(visibleVehicle(gun))seen.insert(gun);};
        if(category==World::Database::Vehicle)
        {
            for(const auto &gun:vehicles[parent].unit_guns)add(gun.robo_gun_type);
            if(vehicles[parent].RoboProto)for(const auto &gun:vehicles[parent].RoboProto->guns)add(gun.robo_gun_type);
        }
        else for(const auto &gun:buildings[parent].Guns){if(!gun.VhclID)break;add(gun.VhclID);}
        std::vector<int> sorted(seen.begin(),seen.end());
        std::sort(sorted.begin(),sorted.end(),[&](int a,int b){return less(0,a,b);});
        for(int gun:sorted)element(0,gun,parent,false,category);
    };
    std::vector<int> groups[3];
    auto owned=profile.GetWorkshopOwned();
    owned.insert(NC_STACK_ypaworld::WorkshopResistanceHost);
    for(int id:owned)
        if(visibleVehicle(id)&&vehicles[id].model_id!=BACT_TYPES_GUN)
            groups[vehicles[id].model_id==BACT_TYPES_ROBO?0:1].push_back(id);
    for(int id:profile.GetWorkshopBuildings())
        if(id>0&&id<(int)buildings.size()&&buildings[id].Index>=0&&!buildings[id].disable_database)groups[2].push_back(id);
    std::vector<int> forSale[2];
    for(int id:catalog.Entries(World::Database::Vehicle))
        if(vehicles[id].model_id!=BACT_TYPES_GUN&&vehicles[id].purchase_cost>=0)
        {
            const int group=vehicles[id].model_id==BACT_TYPES_ROBO?0:1;
            if(std::find(groups[group].begin(),groups[group].end(),id)==groups[group].end())forSale[group].push_back(id);
        }
    for(int group=0;group<3;++group)
    {
        const int category=group==2?World::Database::Building:World::Database::Vehicle;
        if(groups[group].empty()&&(group==2||forSale[group].empty()))continue;
        WorkshopRow title;title.category=category;title.id=group;title.header=true;workshopRows.push_back(title);
        auto ids=groups[group];
        if(group<2)ids.insert(ids.end(),forSale[group].begin(),forSale[group].end());
        std::sort(ids.begin(),ids.end(),[&](int a,int b){return less(category,a,b);});
        for(int id:ids)
        {
            const bool sale=group<2&&std::find(forSale[group].begin(),forSale[group].end(),id)!=forSale[group].end();
            element(category,id,-1,sale);if(!sale)guns(category,id);
        }
    }
}

DatabaseLayout DatabaseLayout::For(const NC_STACK_ypaworld &world, bool workshop)
{
    DatabaseLayout r;
    const int w=world._screenSize.x,h=world._screenSize.y;
    r.line=std::max(12,world._fontH+vertMenuSpace);
    r.detailLine=std::max(12,world._fontH*3/4+2);
    r.bottom=h-world._fontH;
    // Workshop: sopra la lista c'è il tasto Equip (sotto l'etichetta pagina).
    r.listTop=(workshop?4:2)*r.line;
    // La lista scende fino ai tasti di navigazione; i messaggi del Workshop stanno nel pannello destro.
    r.rows=std::max(1,std::min((int)MaxRows,(r.bottom-r.listTop)/r.line));
    r.listWidth=w*32/100;r.right=w*34/100;r.width=w-r.right-8;
    r.previewTop=3*r.line;
    r.previewWidth=r.width*54/100;
    r.statLine=r.detailLine+r.detailLine/2+3;
    r.previewHeight=std::max((StatSlots+1)*r.statLine,h*28/100);
    r.statsLeft=r.right+r.previewWidth+8;r.statsWidth=w-r.statsLeft-8;
    r.textTop=r.previewTop+r.previewHeight+8;
    r.statsTop=r.textTop;
    if(workshop)
    {
        // Workshop: full-width preview, then one line per stat (label, blocks, value, +, cost).
        // Leaves room below the facts for the full VS grid on small screens.
        r.previewWidth=r.width;r.previewHeight=std::max(5*r.detailLine,h*18/100);
        r.statsLeft=r.right;r.statsWidth=r.width;
        r.statsTop=r.textTop=r.previewTop+r.previewHeight+4;
    }
    return r;
}
