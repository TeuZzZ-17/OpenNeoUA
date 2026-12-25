// Hidden GPU validation of the production menu, real assets and UI composition.
#include <cstdlib>
#include <bits/stdc++.h>
#define protected public
#define private public
#include "game/yw.h"
#include "game/database_session.h"
#include "world/workshop_benchmark.h"
#include "gui/button.h"
#include "common/env.h"
#include "common/utils.h"
#include "system/system.h"
#include "system/gpu.h"
#include "system/inivals.h"
#include "nucleus/loaders.h"
#include "locale/locale.h"
#include "world/parsers.h"
#include <SDL3_image/SDL_image.h>
#include <SDL3_ttf/SDL_ttf.h>
#include <direct.h>
#undef protected
#undef private
#undef main

extern int RegisterNucleusClasses();
extern int yw_write_user(FSMgr::FileHandle *,UserData *);
extern NC_STACK_bitmap *yw_LoadDatabaseBackground(bool);


// Saves the frame last shown by GPU::Present (rows come bottom first).
static void Capture(const std::string &path,int width,int height)
{
    std::vector<uint8_t> pixels;
    if(!GPU::ReadLastFrameRGB(&pixels,&width,&height))return;
    auto *surface=SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGB24);
    for(int y=0;y<height;++y)
        std::memcpy((char*)surface->pixels+y*surface->pitch,pixels.data()+(height-y-1)*width*3,width*3);
    const auto filename=path.substr(0,path.size()-4)+"_"+std::to_string(width)+"x"+std::to_string(height)+".png";
    IMG_SavePNG(surface,filename.c_str());SDL_DestroySurface(surface);
}

int main(int argc,char **argv)
{
    std::setvbuf(stdout,nullptr,_IONBF,0);
    // System initialization can also persist a mode, before GFX::Init runs.
    std::ifstream videoInput("Data/Env/vid.def",std::ios::binary);
    const bool hadVideoFile=videoInput.good();
    const std::string videoMode((std::istreambuf_iterator<char>(videoInput)),std::istreambuf_iterator<char>());
    videoInput.close();
    struct RestoreVideo
    {
        bool existed;const std::string &contents;
        ~RestoreVideo()
        {
            if(existed)std::ofstream("Data/Env/vid.def",std::ios::binary|std::ios::trunc)<<contents;
            else std::remove("Data/Env/vid.def");
        }
    } restoreVideo{hadVideoFile,videoMode};
    System::Init();auto *window=System::GetWindow();
    if(!window){std::printf("No window: %s\n",SDL_GetError());return 2;}
    SDL_HideWindow(window);
    FSMgr::iDir::setBaseDir("");
    Common::Env.SetPrefix("data","Data");Common::Env.SetPrefix("env","Data/Env");
    Common::Env.SetPrefix("levels","data:levels");Common::Env.SetPrefix("locale","data:locale");
    Common::Env.SetPrefix("rsrc","data:mc2res");
    if(argc>3)
    {
        System::IniConf::GfxColorEffects.Value=(int32_t)std::atoi(argv[3]);
        System::IniConf::GfxColorEffects.WasSet=true;
    }
    // GFX initialization persists its selected mode. Keep the user's exact file.
    RegisterNucleusClasses();System::RescanFonts();TF::Engine.Init();GFX::Engine.Init();
    if(hadVideoFile)std::ofstream("Data/Env/vid.def",std::ios::binary|std::ios::trunc)<<videoMode;
    else std::remove("Data/Env/vid.def");
    const Common::Point resolution(argc>1?std::atoi(argv[1]):640,argc>2?std::atoi(argv[2]):480);
    // Exercise arbitrary drawable sizes without depending on the monitor's
    // advertised video modes or writing the user's env/vid.def.
    System::SetVideoMode(resolution,false);
    GFX::Engine.SetResVariables(resolution);
    GFX::Engine.ApplyResolution();GFX::Engine.RecreateScreenSurface();GFX::Engine.UpdateFBOSizes();
    SDL_PumpEvents();System::ProcessEvents();
    auto actual=System::GetResolution();
    int windowWidth=0,windowHeight=0;SDL_GetWindowSize(window,&windowWidth,&windowHeight);
    std::printf("Requested %dx%d; drawable %dx%d; window %dx%d\n",resolution.x,resolution.y,actual.x,actual.y,windowWidth,windowHeight);
    if(actual!=resolution)return 8;
    _putenv_s("ALSOFT_DRIVERS","null");SFXEngine::SFXe.init();SFXEngine::SFXe.setMasterVolume(0);
    std::printf("GL initialized\n");
    auto world=std::unique_ptr<NC_STACK_ypaworld>(new NC_STACK_ypaworld);
    UserData user;user.clear();user.p_YW=world.get();world->_GameShell=&user;
    world->_screenSize=GFX::Engine.GetVirtualUIResolution();world->_initScriptFilePath="data:scripts/Startup.cfg";
    world->_iniColors[29]=SDL_Color{217,241,245,255};
    world->_iniColors[68]=SDL_Color{180,205,209,255};
    if(!world->ypaworld_func166("language"))return 7;
    if(!world->ProtosInit()||!world->yw_LoadSet(46)){std::puts("Cold shell load failed");return 3;}
    std::printf("Shell loaded, font %d\n",world->_fontH);
    System::IniConf::GamePlasmaCurrencyEnable.Value=true;
    System::IniConf::GamePlasmaCurrencyEnable.WasSet=true;
    if(!world->CreateTitleControls()||!world->CreateDatabaseControls()||!world->CreateAboutControls())return 4;

    int failures=0,checks=0;
    auto check=[&](bool ok,const char *label){++checks;if(!ok){++failures;std::printf("FAIL %s\n",label);}};
    user.ShowDatabaseMenu();
    check(user.db_session&&user.db_session->loaded,"real model resources load");
    check(!user.db_session->catalog.Entries(0).empty(),"loose scripts produce units");
    bool realOffense = false;
    for (const int id : user.db_session->catalog.Entries(0))
    {
        const double dps = World::Database::MeasureOffense(*user.db_session->definitions, 0, id, {}, {});
        if (std::isfinite(dps) && dps > 0) { realOffense = true; break; }
    }
    check(realOffense, "forced-hit benchmark measures a real armed unit");
    const auto serpTrial = World::Database::Benchmark(*user.db_session->definitions, *world, 0, 31, {}, {});
    std::printf("Serp benchmark: valid=%d offense=%g defense=%g\n", serpTrial.valid, serpTrial.dps, serpTrial.defense);
    check(serpTrial.valid && serpTrial.dps > 0 && serpTrial.defense > 0,
          "real Serp has one kamikaze hit and survives the first defense tick");
    check(std::abs(serpTrial.dps - 3000.0) < 0.001 && std::abs(serpTrial.opening - 60000.0) < 0.001,
          "real Serp deals its single 60000-energy payload once over 20 seconds");
    World::Database::Catalog measuredCatalog;
    measuredCatalog.Build(*user.db_session->definitions);
    const auto serpCard = measuredCatalog.Describe(*user.db_session->definitions, 0, 31);
    const auto positiveRating = [&](World::Database::Metric metric) {
        const auto rating = std::find_if(serpCard.ratings.begin(), serpCard.ratings.end(),
            [metric](const World::Database::Rating &item) { return item.kind == metric; });
        return rating != serpCard.ratings.end() && rating->value > 0;
    };
    check(positiveRating(World::Database::Metric::Attack) && positiveRating(World::Database::Metric::Defense),
          "real Serp displays nonzero Offense and Defense ratings");
    check(user.db_session->catalog.Entries(1).empty(),"no weapons tab/catalog");
    check(!user.db_session->catalog.Entries(2).empty(),"loose scripts produce buildings");
    auto *databaseBackground=yw_LoadDatabaseBackground(false);
    auto *workshopBackground=yw_LoadDatabaseBackground(true);
    auto draw=[&](const char *name){
        user.DTime=40;user.GlobalTime+=40;
        GFX::Engine.BeginFrame();GFX::Engine.BeginVirtualUI(world->_screenSize);
        auto *background=user.db_mode!=UserData::DB_DATABASE?workshopBackground:databaseBackground;
        if(background)world->GameShellBlitBkg(background);
        user.database_button->Draw();user.RenderDatabaseEntryMedia();
        GFX::Engine.EndVirtualUI();GFX::Engine.EndFrame();
        const std::string path=std::string(std::getenv("OPENNEOUA_PROBE_OUTPUT")?std::getenv("OPENNEOUA_PROBE_OUTPUT"):".")+"/"+name+".png";
        Capture(path,resolution.x,resolution.y);
    };
    const auto layout=DatabaseLayout::For(*world);
    check(layout.listTop+layout.rows*layout.line<=layout.bottom&&layout.bottom-(layout.listTop+layout.rows*layout.line)<layout.line,"unit list uses every complete available row");
    const int tabs[]={UIWidgets::DB_BTN_UNITS,UIWidgets::DB_BTN_BUILDINGS};
    int right=0;
    for(int tab:tabs)
    {
        const auto &button=user.database_button->field_d8[user.database_button->GetIndexByID(tab)];
        check(button.xpos==right,"top navigation has no gaps");right=button.xpos+button.width;
    }
    check(right==world->_screenSize.x,"top navigation spans the full screen");
    check(user.database_button->GetIndexByID(2007)<0&&user.database_button->GetIndexByID(2040)<0,"Database has no Workshop button nor owned Host block");
    check(user.db_session->statRows.empty(),"Database shows no Workshop stat or limit rows");
    for(int i=0;i<DatabaseLayout::StatRows;++i)
    {const int b=user.database_button->GetIndexByID(DatabaseLayout::PlusButton+i);check(b>=0&&!(user.database_button->field_d8[b].flags&NC_STACK_button::FLAG_DRAW),"Database hides upgrade buttons");}
    check(user.db_session->icons&&user.db_session->detailFont,"gameplay icon atlas and compact font loaded");
    const auto prefix=Common::Env.SetPrefix("rsrc","data:fonts");
    std::unique_ptr<TileMap> gameplayIcons(world->yw_LoadFont("type_ns.font"));
    Common::Env.SetPrefix("rsrc",prefix);
    const auto expected=gameplayIcons->Glyph(user.db_session->card.icon);
    const auto iconGlyph=user.db_session->icons->Glyph(user.db_session->card.icon);
    check(expected.x==iconGlyph.x&&expected.y==iconGlyph.y&&expected.w==iconGlyph.w&&expected.h==iconGlyph.h,"unit icon resolves exactly like gameplay");
    for(int id:user.db_session->catalog.Entries(0))
    {
        const auto &definition=user.db_session->definitions->GetVhclProtos()[id];
        if(definition.model_id!=BACT_TYPES_ROBO)continue;
        ModelPreview host;
        if(!host.Select(*user.db_session->resources,*user.db_session->definitions,0,id))continue;
        for(int yaw=0;yaw<360;yaw+=30)
        {
            const auto fitted=host.FitPosition(vec3d(300,-400,1000),vec2d(.2,.1),yaw,-18);
            const auto rotation=ModelPreview::ViewOrientation(fitted,yaw,-18,true);
            bool inside=true;
            for(const auto &vertex:host.framePoints_)
            {
                const auto point=fitted+rotation.Transform(vertex-host.center_);
                inside=inside&&point.z>0&&std::abs(point.x/point.z-.3)<.2&&std::abs(point.y/point.z+.4)<.1;
            }
            check(inside,"real Host Station assembly fits at every sampled rotation");
        }
    }
    for(int category:{0,2})for(int id:user.db_session->catalog.Entries(category))
        check(user.db_session->catalog.Describe(*user.db_session->definitions,category,id).scoreReady &&
              user.db_session->catalog.BaseScore(category,id)>=0&&user.db_session->catalog.BaseScore(category,id)<=10,
              "measured catalog score lies in 0..10");
    check(layout.previewTop+(DatabaseLayout::StatSlots+1)*layout.statLine<=layout.textTop+8,"every stat slot and Score fit above detail text");
    {
        using M=World::Database::Metric;
        const auto unit=user.db_session->catalog.Describe(*user.db_session->definitions,0,user.db_session->catalog.Entries(0)[0]);
        const std::vector<M> unitOrder{M::Attack,M::Defense,M::Agility,M::Radar,M::Power,M::Control};
        bool ordered=true;size_t at=0;
        for(const auto &r:unit.ratings){while(at<unitOrder.size()&&unitOrder[at]!=r.kind)++at;ordered=ordered&&at<unitOrder.size();}
        check(ordered&&!unit.ratings.empty()&&unit.ratings.back().kind==M::Control,"unit bars: offense, defense, agility, support");
        const auto building=user.db_session->catalog.Describe(*user.db_session->definitions,2,user.db_session->catalog.Entries(2)[0]);
        std::vector<M> kinds;for(const auto &r:building.ratings)kinds.push_back(r.kind);
        const std::vector<M> expected{M::Attack,M::Defense,M::Radar,M::Power,M::Control};
        check(kinds==expected,"building bars: offense, defense, support");
        for(int id:user.db_session->catalog.Entries(2))
        {
            const int power=user.db_session->definitions->GetBuildProtos()[id].Power;
            if(power<=0 || user.db_session->definitions->GetBuildProtos()[id].ModelID!=1)continue;
            const auto base=user.db_session->catalog.Describe(*user.db_session->definitions,2,id);
            const World::Database::Rating *bar=nullptr;for(const auto &r:base.ratings)if(r.kind==M::Power)bar=&r;
            check(bar&&bar->precise>0&&bar->precise<=10&&bar->upgraded==0,"power station shows its normalized power");
            break;
        }

    }
    for (size_t i=0;i<user.db_session->catalog.Entries(0).size();++i)
    {
        const int id=user.db_session->catalog.Entries(0)[i];
        if(user.db_session->catalog.Describe(*user.db_session->definitions,0,id).weaponWires.empty())continue;
        user.db_page=i/layout.rows;user.db_selected=i%layout.rows;user.PopulateDatabasePage();break;
    }
    check(!user.db_session->card.weaponWires.empty(),"armed unit has a weapon wireframe for the preview");
    draw("database-units");
    const auto hostEntry=std::find(user.db_session->catalog.Entries(0).begin(),
        user.db_session->catalog.Entries(0).end(),38);
    if(hostEntry!=user.db_session->catalog.Entries(0).end())
    {
        const int row=static_cast<int>(hostEntry-user.db_session->catalog.Entries(0).begin());
        user.db_page=row/layout.rows;user.db_selected=row%layout.rows;
        user.PopulateDatabasePage();
        draw("database-taerkasten-host");
        user.db_page=0;user.db_selected=0;
        user.PopulateDatabasePage();
    }
    check(user.db_session->preview.Available(),"normal-state unit preview");
    user.PopulateDetailPane();draw("database-full-card");
    const auto &units = user.db_session->catalog.Entries(0);
    for (size_t i = 0; i < units.size(); ++i)
    {
        const auto candidate = user.db_session->catalog.Describe(*user.db_session->definitions, 0, units[i]);
        if (candidate.weaponWires.size() < 2)
            continue;
        user.db_page = static_cast<int>(i) / layout.rows;
        user.db_selected = static_cast<int>(i) % layout.rows;
        user.PopulateDatabasePage();
        draw("database-multiple-weapons");
        break;
    }
    for(const auto &line:user.db_session->text)
    {int w=0,h=0;TTF_GetStringSize(user.db_session->detailFont, line.c_str(), 0, &w, &h);check(w<=layout.width-12,"detail text wraps to measured font width");}
    check(user.db_session->versusRows.empty(),"VS never enters the scrolling text flow");
    user.db_tab=2;user.db_page=0;user.db_selected=0;user.PopulateDatabasePage();draw("database-buildings");
    check(user.db_session->card.valid,"building card binds to shared definitions");
    user.CloseDatabaseMenu();
    // All transactions use a disposable profile under the test workspace.
    const char *savePath=std::getenv("OPENNEOUA_PROBE_SAVE");
    if(!savePath){std::puts("Set OPENNEOUA_PROBE_SAVE to a disposable directory containing probe/");return 9;}
    FSMgr::iDir::replacePath("Data/Save",savePath);
    Common::Env.SetPrefix("save","data:Save");
    user.UserName="probe";
    world->_plasmaCurrencyBank=100;
    world->_vhclProtos[1].purchase_cost=50;
    check(world->WorkshopPurchase(1,50,false),"purchase succeeds and saves profile");
    check(world->GetPlasmaCurrencyBank()==50&&world->GetWorkshopOwned().count(1),"purchase debits once and records ownership");
    check(!world->WorkshopPurchase(1,50,false)&&world->GetPlasmaCurrencyBank()==50,"duplicate purchase cannot debit");
    world->_vhclProtos[2].purchase_cost=100;
    check(!world->WorkshopPurchase(2,100,false)&&world->GetPlasmaCurrencyBank()==50,"insufficient funds cannot debit");
    int host=-1;
    for(size_t id=0;id<world->_vhclProtos.size();++id)
        if(world->_vhclProtos[id].Index>=0&&world->_vhclProtos[id].model_id==BACT_TYPES_ROBO){host=id;break;}
    check(host>=0,"real host definition exists");
    if(host>=0)
    {
        world->_workshopOwned.insert(host);
        check(world->WorkshopEquip(host)&&world->GetWorkshopHost()==host,"owned host equips and saves");
    }
    auto saved=uaOpenFile("save:probe/user.txt","r");std::string data,line;
    while(saved.ReadLine(&line))data+=line;
    check(data.find("workshop_owned = 1")!=std::string::npos,"ownership persisted in user profile");
    check(host<0||data.find("workshop_host = "+std::to_string(host))!=std::string::npos,"equipped host persisted");
    world->_plasmaCurrencyBank=1000;
    check(!world->WorkshopUpgrade(0,1,Workshop::Stat::Radar,400) &&
          world->GetVehicleLevels(1).Get(Workshop::Stat::Radar)==0 &&
          world->GetPlasmaCurrencyBank()==1000,"a locked profile rolls back the level and Plasma");
    saved.close();
    check(world->WorkshopUpgrade(0,1,Workshop::Stat::Radar,400) &&
          world->GetVehicleLevels(1).Get(Workshop::Stat::Radar)==1 &&
          world->GetPlasmaCurrencyBank()==600,"upgrade saves the new profile and debits Plasma");
    TInputState input{};user.Input=&input;
    auto click=[&](int id){
        input.KbdLastHit=0;input.ClickInf.selected_btn=user.database_button;
        input.ClickInf.selected_btnID=user.database_button->GetIndexByID(id);
        input.ClickInf.flag=TClickBoxInf::FLAG_OK|TClickBoxInf::FLAG_BTN_DOWN;
        user.HandleDatabaseInput();
        input.ClickInf.flag=TClickBoxInf::FLAG_OK|TClickBoxInf::FLAG_BTN_UP;
        user.HandleDatabaseInput();
    };
    user.ShowWorkshopMenu();
    check(user.db_mode==UserData::DB_WORKSHOP&&user.EnvMode==ENVMODE_WORKSHOP,"Workshop opens in single Workshop mode");
    {
        const int idxU=user.database_button->GetIndexByID(UIWidgets::DB_BTN_UNITS);
        const int idxB=user.database_button->GetIndexByID(UIWidgets::DB_BTN_BUILDINGS);
        const auto &bU=user.database_button->field_d8[idxU];
        const auto &bB=user.database_button->field_d8[idxB];
        check((bU.flags&NC_STACK_button::FLAG_DRAW)!=0&&bU.ypos==0&&bU.width==world->_screenSize.x&&bU.caption=="Workshop",
              "Workshop shows one full-width Workshop bar at the top");
        check(user.database_button->buttons[idxU].w==0&&user.database_button->buttons[idxU].h==0,
              "Workshop top bar is non-clickable");
        check(!(bB.flags&NC_STACK_button::FLAG_DRAW),"second tab is hidden in Workshop");
    }
    bool headers=false,headersNonClickable=true,hostGun=false;
    const auto workshopLayout=DatabaseLayout::For(*world,true);
    for(size_t i=0;i<user.db_session->workshopRows.size();++i)
    {
        const auto &row=user.db_session->workshopRows[i];
        headers=headers||row.header;
        if(row.header&&(int)i<workshopLayout.rows)
        {
            const int idx=user.database_button->GetIndexByID(DatabaseLayout::ListButton+(int)i);
            if(idx>=0&&(user.database_button->buttons[idx].w!=0||user.database_button->buttons[idx].h!=0))
                headersNonClickable=false;
        }
        hostGun=hostGun||(!row.header&&row.category==0&&row.parent==NC_STACK_ypaworld::WorkshopResistanceHost);
    }
    check(headers,"Workshop list has group titles");
    check(headersNonClickable,"blue group title bars are non-clickable");
    check(hostGun,"a Host Station gun sits under its Host Station");
    check(user.db_session->card.valid,"workshop uses the shared scored card");
    check(!user.db_session->statRows.empty(),"Workshop card shows stat rows");
    check(workshopLayout.line+2+world->_guiTiles[15]->h+2*std::max(4,world->_guiTiles[15]->h/3)<=workshopLayout.previewTop,"unchanged plasma badge fits below navigation above preview");
    check(workshopLayout.statsTop+DatabaseLayout::StatRows*workshopLayout.line<=workshopLayout.bottom,"every Workshop stat line fits on screen");
    int unitRow=-1;
    for(size_t i=0;i<user.db_session->workshopRows.size();++i)
        if(!user.db_session->workshopRows[i].header&&user.db_session->workshopRows[i].category==0&&user.db_session->workshopRows[i].id==1){unitRow=(int)i;break;}
    check(unitRow>=0,"owned unit is listed in Workshop");
    if(unitRow>=0)
    {
        user.db_page=unitRow/workshopLayout.rows;
        user.db_selected=unitRow%workshopLayout.rows;
        user.PopulateDatabasePage();
        const auto &rows=user.db_session->statRows;
        const std::vector<std::string> expectedRows{"Offense","Defense","Agility","Radar","Power","Control","Deployable Units","Score","Upgrade Points"};
        std::vector<std::string> visibleRows;
        for(const auto &row:rows)visibleRows.push_back(row.label);
        check(visibleRows==expectedRows,"Workshop displays all nine unit rows in order");
        check(rows.size()==9&&rows[6].total==4&&rows.back().blue,"deploy has four blocks and points remain blue");
        for(size_t i=0;i<rows.size();++i) if(rows[i].stat==Workshop::Stat::Radar && rows[i].cost>=0)
        {
            const int64_t price=rows[i].cost;
            const auto label=rows[i].label;
            const double previous=std::stod(rows[i].value);
            const int previousLevel=world->GetVehicleLevels(1).Get(Workshop::Stat::Radar);
            world->_plasmaCurrencyBank=100000;
            click(DatabaseLayout::PlusButton+static_cast<int>(i));
            check(world->GetVehicleLevels(1).Get(Workshop::Stat::Radar)==previousLevel+1 && world->GetPlasmaCurrencyBank()==100000-static_cast<uint64_t>(price),"linked utility upgrade debits Plasma once");
            check(user.db_session->transactionMessage==label+" upgraded","upgrade confirms transaction");
            check(std::stod(user.db_session->statRows[i].value)>=previous,"utility rating does not decrease");
            break;
        }
        draw("workshop-unit");
    }
    // Equip button: glowing bar with the same width as the list rows.
    {
        int otherHost=-1;
        for(int id:user.db_session->catalog.Entries(0))
            if(id!=NC_STACK_ypaworld::WorkshopResistanceHost&&user.db_session->definitions->GetVhclProtos()[id].model_id==BACT_TYPES_ROBO){otherHost=id;break;}
        if(otherHost>=0)
        {
            world->_workshopOwned.insert(otherHost);
            user.db_session->LoadWorkshopList(*world);
            for(size_t i=0;i<user.db_session->workshopRows.size();++i)
                if(!user.db_session->workshopRows[i].header&&user.db_session->workshopRows[i].parent<0&&user.db_session->workshopRows[i].id==otherHost)
                {user.db_page=(int)i/workshopLayout.rows;user.db_selected=(int)i%workshopLayout.rows;break;}
            user.PopulateDatabasePage();
            const int pi=user.database_button->GetIndexByID(UIWidgets::DB_BTN_PURCHASE);
            check(pi>=0&&user.database_button->field_d8[pi].caption=="Equip"&&user.database_button->field_d8[pi].width==workshopLayout.listWidth,
                  "Equip button is as wide as the list rows");
            draw("workshop-equip");
        }
    }
    auto &defs=*user.db_session->definitions;
    int rare=-1;
    for(int id:user.db_session->catalog.Entries(0))
        if(!world->GetWorkshopOwned().count(id)&&defs._vhclProtos[id].model_id!=BACT_TYPES_ROBO&&
           defs._vhclProtos[id].model_id!=BACT_TYPES_GUN){rare=id;break;}
    if(rare>=0)defs._vhclProtos[rare].purchase_cost=250;
    int station=-1;
    for(int id:user.db_session->catalog.Entries(0))
        if(!world->GetWorkshopOwned().count(id)&&id!=NC_STACK_ypaworld::WorkshopResistanceHost&&
           defs._vhclProtos[id].model_id==BACT_TYPES_ROBO){station=id;break;}
    if(station>=0)
        defs._vhclProtos[station].purchase_cost=world->_vhclProtos[station].purchase_cost=200;
    user.db_session->LoadWorkshopList(*world);
    const auto &owned = world->GetWorkshopOwned();
    const bool onlyOwned = std::all_of(user.db_session->workshopRows.begin(), user.db_session->workshopRows.end(),
        [&](const WorkshopRow &row) {
            return row.header || row.parent >= 0 || (row.forSale && row.category==0 && defs._vhclProtos[row.id].purchase_cost>=0 && defs._vhclProtos[row.id].model_id!=BACT_TYPES_GUN) ||
                (row.category == 0 ? row.id == NC_STACK_ypaworld::WorkshopResistanceHost || owned.count(row.id) :
                    world->GetWorkshopBuildings().count(row.id) != 0);
        });
    check(rare>=0 && onlyOwned,"only owned entries and authored vehicle offers appear");
    check(std::any_of(user.db_session->workshopRows.begin(),user.db_session->workshopRows.end(),
        [&](const WorkshopRow &row){return row.forSale&&row.id==rare&&row.category==0;}),"non-host authored offer appears");
    const auto &shop=user.db_session->workshopRows;
    const auto offer=std::find_if(shop.begin(),shop.end(),[&](const WorkshopRow &row){return row.forSale&&row.id==station;});
    check(offer!=shop.end(),"unowned Host Station can be sold");
    if(offer!=shop.end())
    {
        const int row=static_cast<int>(offer-shop.begin());
        user.db_page=row/workshopLayout.rows;
        user.db_selected=row%workshopLayout.rows;
        world->_plasmaCurrencyBank=100000;
        user.PopulateDatabasePage();
        const int purchaseButton=user.database_button->GetIndexByID(UIWidgets::DB_BTN_PURCHASE);
        const int offerButton=user.database_button->GetIndexByID(DatabaseLayout::ListButton+user.db_selected);
        check(offerButton>=0 && user.database_button->field_d8[offerButton].caption.find(" (Purchasable)")!=std::string::npos,
              "Host Station offer is labelled Purchasable");
        check(purchaseButton>=0 && user.database_button->field_d8[purchaseButton].caption=="Purchase Cost: 200" &&
              !(user.database_button->field_d8[purchaseButton].flags&NC_STACK_button::FLAG_DISABLED),
              "affordable Host Station has an enabled purchase-cost button");
        check(std::none_of(user.db_session->text.begin(),user.db_session->text.end(),
              [](const std::string &line){return line.find("Purchase Cost:")==0;}),
              "Workshop details do not repeat purchase cost");
        world->_plasmaCurrencyBank=0;
        user.PopulateDatabasePage();
        check(purchaseButton>=0 && (user.database_button->field_d8[purchaseButton].flags&NC_STACK_button::FLAG_DISABLED),
              "unaffordable Host Station disables the purchase button");
        draw("workshop-host-unaffordable");
        world->_plasmaCurrencyBank=100000;
        user.PopulateDatabasePage();
        draw("workshop-host-offer");
        click(UIWidgets::DB_BTN_PURCHASE);
        check(owned.count(station)&&world->GetPlasmaCurrencyBank()==99800,"buying a Host Station saves ownership and debits Plasma");
    }
    const auto &buildingEntries=user.db_session->catalog.Entries(2);
    if(!buildingEntries.empty())
    {
        const int id=buildingEntries.front();
        world->_workshopBuildings.insert(id);
        check(world->WorkshopUpgrade(2,id,Workshop::Stat::Placements,0) &&
              world->GetBuildingLevels(id).placements==1,"building placements level saves");
        user.db_session->LoadWorkshopList(*world);
        for(size_t i=0;i<user.db_session->workshopRows.size();++i)
            if(!user.db_session->workshopRows[i].header&&user.db_session->workshopRows[i].category==2&&user.db_session->workshopRows[i].id==id)
            {
                user.db_page=(int)i/workshopLayout.rows;
                user.db_selected=(int)i%workshopLayout.rows;
                user.PopulateDatabasePage();
                break;
            }
        const std::vector<std::string> expectedRows{"Offense","Gun Defense","Radar","Power","Control",
            "Deployable Buildings","Score","Upgrade Points"};
        std::vector<std::string> visibleRows;
        for(const auto &row:user.db_session->statRows)visibleRows.push_back(row.label);
        check(visibleRows==expectedRows,"Workshop displays the six building rows in order");
        draw("workshop-building");
    }
    user.CloseDatabaseMenu();
    System::IniConf::GamePlasmaCurrencyEnable.Value=false;
    user.ShowWorkshopMenu();
    check(!user.db_session&&user.EnvMode!=ENVMODE_WORKSHOP,"Plasma off: Workshop opens nothing");
    System::IniConf::GamePlasmaCurrencyEnable.Value=true;
    user.ShowDatabaseMenu();
    {
        const int idxU=user.database_button->GetIndexByID(UIWidgets::DB_BTN_UNITS);
        const int idxB=user.database_button->GetIndexByID(UIWidgets::DB_BTN_BUILDINGS);
        check(user.database_button->buttons[idxU].w>0&&user.database_button->buttons[idxU].h>0&&
              user.database_button->buttons[idxB].w>0&&user.database_button->buttons[idxB].h>0,
              "Database restores clickable Units and Buildings tabs after Workshop");
    }
    click(UIWidgets::DB_BTN_UNITS);
    check(user.db_mode==UserData::DB_DATABASE&&user.db_tab==0&&user.EnvMode==ENVMODE_DATABASE,"Units tab shows the unit database");
    const auto &unitEntries = user.db_session->catalog.Entries(0);
    const auto slime = std::find(unitEntries.begin(), unitEntries.end(), 50);
    if (slime != unitEntries.end())
    {
        const int position = static_cast<int>(slime - unitEntries.begin());
        const int pageRows = DatabaseLayout::For(*world).rows;
        user.db_page = position / pageRows;
        user.db_selected = position % pageRows;
        user.PopulateDatabasePage();
        draw("database-slime-orbiter");
    }
    user.db_page=0;
    user.PopulateDatabasePage();
    const int last=DatabaseLayout::For(*world).rows-1;
    click(DatabaseLayout::ListButton+last);
    check(user.db_selected==last&&user.db_entry_id==user.db_session->catalog.Entries(0)[last],"new bottom list row selects its real unit");
    click(UIWidgets::DB_BTN_BUILDINGS);
    check(user.db_tab==2&&user.db_session->card.valid,"Buildings button selects the building catalog");
    user.Input=nullptr;
    if(databaseBackground)databaseBackground->Delete();
    if(workshopBackground)workshopBackground->Delete();
    user.CloseDatabaseMenu();
    {
        std::ifstream ldf("Data/Levels/Single/L0101.LDF");
        std::list<std::string> roster;
        std::string line;
        while(std::getline(ldf,line))
        {
            if(roster.empty()&&line.find("begin_enable 1")!=0)continue;
            roster.push_back(line);
            if(line=="end")break;
        }
        world->ResetWorkshopProfile();
        ScriptParser::HandlersList parsers{new World::Parsers::LevelEnableParser(world.get())};
        check(!roster.empty()&&ScriptParser::ParseStringList(roster,parsers,0),"0101's Resistance roster parses");
        world->WorkshopCollectOwned();
        check(world->GetWorkshopOwned().size()>30&&world->GetWorkshopOwned().count(1)&&world->GetWorkshopOwned().count(80),
              "0101's enabled Resistance vehicles, including Weasel and Zeppelin, unlock together");
    }
    std::printf("DATABASE_RENDER CHECKS %d FAILURES %d\n",checks,failures);
    // The audio and driver threads are still running: skip the static destructors, which can deadlock with them.
    std::_Exit(failures != 0);
}
