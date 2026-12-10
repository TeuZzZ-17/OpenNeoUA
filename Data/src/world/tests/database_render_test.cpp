// Hidden GPU validation of the production menu, real assets and UI composition.
#include <bits/stdc++.h>
#define protected public
#define private public
#include "game/yw.h"
#include "game/database_session.h"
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
    check(user.db_session->card.versus.size()==11,"real Weasel includes all eleven authored combat classes");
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
        check(user.db_session->catalog.Describe(*user.db_session->definitions,category,id).score>=1&&user.db_session->catalog.Describe(*user.db_session->definitions,category,id).score<=10,"real catalog score lies in 1..10");
    check(layout.previewTop+(DatabaseLayout::StatSlots+1)*layout.statLine<=layout.textTop+8,"every stat slot and Score fit above detail text");
    {
        using M=World::Database::Metric;
        const auto unit=user.db_session->catalog.Describe(*user.db_session->definitions,0,user.db_session->catalog.Entries(0)[0]);
        const std::vector<M> unitOrder{M::Attack,M::AttackSpeed,M::Speed,M::Defense,M::Health,M::Radar};
        bool ordered=true;size_t at=0;
        for(const auto &r:unit.ratings){while(at<unitOrder.size()&&unitOrder[at]!=r.kind)++at;ordered=ordered&&at<unitOrder.size();}
        check(ordered&&!unit.ratings.empty()&&unit.ratings.back().kind==M::Radar,"unit bars: Combat Power, Combat Speed, Speed, Defense, Energy, Radar");
        const auto building=user.db_session->catalog.Describe(*user.db_session->definitions,2,user.db_session->catalog.Entries(2)[0]);
        std::vector<M> kinds;for(const auto &r:building.ratings)kinds.push_back(r.kind);
        // Defense sits above Energy like vehicles; Power Production under it. Both are shown for every building.
        const std::vector<M> expected{M::Attack,M::AttackSpeed,M::Defense,M::Health,M::PowerProduction,M::Radar};
        check(kinds==expected,"building bars: Combat Power, Combat Speed, Defense, Energy, Power Production, Radar");
        for(int id:user.db_session->catalog.Entries(2))
        {
            const int power=user.db_session->definitions->GetBuildProtos()[id].Power;
            if(power<=0)continue;
            const auto base=user.db_session->catalog.Describe(*user.db_session->definitions,2,id);
            const World::Database::Rating *bar=nullptr;for(const auto &r:base.ratings)if(r.kind==M::PowerProduction)bar=&r;
            check(bar&&bar->value==power&&bar->blocks>=1&&bar->blocks<=10&&bar->upgraded==0,"power station shows an un-upgraded Power Production bar");
            break;
        }
        for(int id:user.db_session->catalog.Entries(2))
            if(user.db_session->definitions->GetBuildProtos()[id].Power<=0)
            {
                const auto none=user.db_session->catalog.Describe(*user.db_session->definitions,2,id);
                const World::Database::Rating *flat=nullptr;for(const auto &r:none.ratings)if(r.kind==M::PowerProduction)flat=&r;
                check(flat&&flat->value==0.0&&flat->blocks==0,"a building without power shows an empty Power Production line");
                break;
            }
    }
    draw("database-units");
    check(user.db_session->preview.Available(),"normal-state unit preview");
    user.db_session->card.description="Compact shared card with every authored combat class visible. Description stays beside the complete VS grid instead of pushing ratings below the screen.";
    user.PopulateDetailPane();draw("database-full-card");
    for(const auto &line:user.db_session->text)
    {int w=0,h=0;TTF_GetStringSize(user.db_session->detailFont, line.c_str(), 0, &w, &h);check(w<=layout.width*62/100-12,"detail text wraps to measured font width");}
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
    // Upgrades: saved at once, refused when unaffordable, maxed or not owned.
    world->_plasmaCurrencyBank=1000;
    check(world->WorkshopUpgrade(0,1,Workshop::Stat::Attack,400)&&world->GetVehicleLevels(1).Get(Workshop::Stat::Attack)==1&&world->GetPlasmaCurrencyBank()==600,"upgrade raises the level and debits the bank");
    world->_plasmaCurrencyBank=100;
    check(!world->WorkshopUpgrade(0,1,Workshop::Stat::Attack,400)&&world->GetVehicleLevels(1).Get(Workshop::Stat::Attack)==1&&world->GetPlasmaCurrencyBank()==100,"unaffordable upgrade changes nothing");
    world->_plasmaCurrencyBank=100000;
    world->_workshopVehicleLevels[1].Set(Workshop::Stat::Radar,Workshop::MaxLevel(Workshop::Stat::Radar));
    check(!world->WorkshopUpgrade(0,1,Workshop::Stat::Radar,10)&&world->GetPlasmaCurrencyBank()==100000,"maxed stat cannot be upgraded");
    check(!world->WorkshopUpgrade(0,2,Workshop::Stat::Attack,10)&&world->GetPlasmaCurrencyBank()==100000,"unowned unit cannot be upgraded");
    {
        // At most Workshop::MaxUpgrades upgrades per vehicle, summed over all its stats.
        const auto before=world->_workshopVehicleLevels[1];
        auto &levels=world->_workshopVehicleLevels[1];
        levels.Set(Workshop::Stat::Attack,3);levels.Set(Workshop::Stat::Defense,3);
        levels.Set(Workshop::Stat::Energy,3);levels.Set(Workshop::Stat::Radar,1);levels.Set(Workshop::Stat::Speed,0);
        check(levels.Used()==10&&levels.Left()==0,"ten upgrades bought leaves none");
        check(!world->WorkshopUpgrade(0,1,Workshop::Stat::Speed,10)&&world->GetVehicleLevels(1).Get(Workshop::Stat::Speed)==0&&
              world->GetPlasmaCurrencyBank()==100000,"no upgrade past the per-vehicle limit");
        world->_workshopVehicleLevels[1]=before;
    }
    {
        auto file=uaOpenFile("save:probe/user.txt","r");std::string text;
        while(file.ReadLine(&line))text+=line;
        check(text.find("workshop_upgrade = 1|1")!=std::string::npos,"upgrade level persisted in user profile");
    }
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
    check(user.db_session->card.valid&&user.db_session->card.score>=1,"workshop uses the shared scored card");
    check(!user.db_session->statRows.empty(),"Workshop card shows stat rows");
    check(workshopLayout.line+2+world->_guiTiles[15]->h+2*std::max(4,world->_guiTiles[15]->h/3)<=workshopLayout.previewTop,"unchanged plasma badge fits below navigation above preview");
    check(workshopLayout.statsTop+DatabaseLayout::StatRows*workshopLayout.line<=workshopLayout.bottom,"every Workshop stat line fits on screen");
    int unitRow=-1;
    for(size_t i=0;i<user.db_session->workshopRows.size();++i)
        if(!user.db_session->workshopRows[i].header&&user.db_session->workshopRows[i].category==0&&user.db_session->workshopRows[i].id==1){unitRow=(int)i;break;}
    check(unitRow>=0,"owned unit is listed in Workshop");
    if(unitRow>=0)
    {
        user.db_page=unitRow/workshopLayout.rows;user.db_selected=unitRow%workshopLayout.rows;user.PopulateDatabasePage();
        int plus=-1;
        for(size_t i=0;i<user.db_session->statRows.size();++i)if(user.db_session->statRows[i].stat==Workshop::Stat::Defense)plus=(int)i;
        check(plus>=0&&user.db_session->statRows[plus].upgradable&&user.db_session->statRows[plus].cost>=0,"Defense line offers an upgrade with its cost");
        check(!user.db_session->statRows.empty()&&user.db_session->statRows[0].label=="Combat Power","Attack Power is renamed to Combat Power");
        {
            bool hasCombatSpeed=false;
            for(const auto &r:user.db_session->statRows)if(r.stat==Workshop::Stat::AttackSpeed&&r.label=="Combat Speed")hasCombatSpeed=true;
            check(hasCombatSpeed,"Attack Speed is renamed to Combat Speed");
        }
        {
            // Upgrades Left: a blue bar under the deploy limit, full minus the upgrades already bought.
            const WorkshopStatRow *left=nullptr;
            for(const auto &r:user.db_session->statRows)if(r.stat==Workshop::Stat::Count&&r.blue)left=&r;
            check(left&&left->label=="Upgrades Left"&&left->total==Workshop::MaxUpgrades&&
                  left->base==world->GetVehicleLevels(1).Left()&&!left->upgradable,"Upgrades Left is a blue, non-upgradable row");
            if(left)check(left->value==std::to_string(left->base)+"/"+std::to_string(Workshop::MaxUpgrades),
                          "Upgrades Left reads the remaining upgrades out of ten");
            // Deployable Units right above the total Score, with the current deploy count only.
            const WorkshopStatRow *deploy=nullptr,*score=nullptr;
            int deployAt=-1,scoreAt=-1;
            for(size_t i=0;i<user.db_session->statRows.size();++i)
            {
                const auto &r=user.db_session->statRows[i];
                if(r.stat==Workshop::Stat::Deploy){deploy=&r;deployAt=(int)i;}
                if(r.label=="Score"){score=&r;scoreAt=(int)i;}
            }
            check(deploy&&deploy->label=="Deployable Units"&&score,
                  "the card shows Deployable Units and the total Score");
            check(deployAt>=0&&scoreAt==deployAt+1,"Deployable Units sits right above Score");
            if(deploy)
            {
                const auto &vp=user.db_session->definitions->GetVhclProtos()[1];
                const int limit=Workshop::DeployLimit(vp.max_active_at_once,
                    world->GetVehicleLevels(1).Get(Workshop::Stat::Deploy));
                check(deploy->value==std::to_string(limit),
                      "Deployable Units reads only the number of units deployable now");
            }
            for(const auto &r:user.db_session->statRows)check(r.label!="Max Deployable Units","deploy row is named Deployable Units");
        }
        if(plus>=0)
        {
            // Regression: disabling + when unaffordable must not permanently zero its hitbox height.
            const auto savedBank=world->_plasmaCurrencyBank;
            world->_plasmaCurrencyBank=0;
            user.PopulateDatabasePage();
            const int plusBtnIdx=user.database_button->GetIndexByID(DatabaseLayout::PlusButton+plus);
            check(user.database_button->buttons[plusBtnIdx].h==0,"unaffordable + button has disabled hitbox");
            world->_plasmaCurrencyBank=savedBank;
            user.PopulateDatabasePage();
            check(user.database_button->buttons[plusBtnIdx].w>0&&user.database_button->buttons[plusBtnIdx].h>0,
                  "re-enabled + button restores its clickable hitbox");

            const auto cost=user.db_session->statRows[plus].cost;
            user.db_session->rotationTime=8000;user.db_session->angle=200;
            click(DatabaseLayout::PlusButton+plus);
            check(user.db_session->rotationTime==8000&&user.db_session->angle==200,"upgrade keeps the model rotation");
            {
                const WorkshopStatRow *left=nullptr;
                for(const auto &r:user.db_session->statRows)if(r.stat==Workshop::Stat::Count&&r.blue)left=&r;
                check(left&&left->base==world->GetVehicleLevels(1).Left()&&
                      left->value==std::to_string(left->base)+"/"+std::to_string(Workshop::MaxUpgrades),
                      "Upgrades Left follows the purchase");
            }
            check(world->GetVehicleLevels(1).Get(Workshop::Stat::Defense)==1&&world->GetPlasmaCurrencyBank()==(uint64_t)(100000-cost),"+ buys the next Defense level");
            check(user.db_session->flashStatRow==plus,"clicking + triggers a momentary glow flash on that row");
            check(user.db_session->card.ratings.size()>0,"card refreshes after the upgrade");
            // Auto-MAX: a stat whose bar is already full (10/10 blocks) is automatically MAX and cannot be upgraded further.
            {
                const int savedPage=user.db_page,savedSel=user.db_selected;
                for(size_t i=0;i<user.db_session->workshopRows.size();++i)
                    if(!user.db_session->workshopRows[i].header&&user.db_session->workshopRows[i].category==0&&user.db_session->workshopRows[i].id==NC_STACK_ypaworld::WorkshopResistanceHost)
                    {user.db_page=(int)i/workshopLayout.rows;user.db_selected=(int)i%workshopLayout.rows;break;}
                user.PopulateDatabasePage();
                bool fullIsMaxed=true;
                for(const auto &r:user.db_session->statRows)
                    if(r.upgradable&&r.base+r.glow>=r.total&&(!r.maxed||r.cost>=0))fullIsMaxed=false;
                check(fullIsMaxed,"a full 10/10 stat bar automatically enters MAX state");
                user.db_page=savedPage;user.db_selected=savedSel;user.PopulateDatabasePage();
            }
            // Mounted guns align identically to other rows (no leading indentation or "> " prefix).
            int gunRow=-1;
            for(size_t i=0;i<user.db_session->workshopRows.size();++i)
                if(!user.db_session->workshopRows[i].header&&user.db_session->workshopRows[i].parent==NC_STACK_ypaworld::WorkshopResistanceHost){gunRow=(int)i;break;}
            if(gunRow>=0&&gunRow<workshopLayout.rows)
            {
                const int gIdx=user.database_button->GetIndexByID(DatabaseLayout::ListButton+gunRow);
                const std::string &gCap=user.database_button->field_d8[gIdx].caption;
                const std::string &expectedName=user.db_session->definitions->GetVhclProtos()[user.db_session->workshopRows[gunRow].id].name;
                check(gCap==expectedName,"mounted gun row uses the exact name without extra indentation");
            }
            // Deployable Units can upgrade all the way from base through 75 -> 85 -> unlimited (level 9).
            world->_plasmaCurrencyBank=500000;
            world->_workshopVehicleLevels[1]=Workshop::VehicleLevels();
            user.PopulateDatabasePage();
            int deployIdx=-1;
            for(size_t i=0;i<user.db_session->statRows.size();++i)if(user.db_session->statRows[i].stat==Workshop::Stat::Deploy)deployIdx=(int)i;
            if(deployIdx>=0)
            {
                for(int step=1;step<=9;++step)click(DatabaseLayout::PlusButton+deployIdx);
                const auto &deployRow=user.db_session->statRows[deployIdx];
                check(world->GetVehicleLevels(1).Get(Workshop::Stat::Deploy)==9&&
                      deployRow.maxed&&deployRow.value=="\xE2\x88\x9E"&&
                      deployRow.total==10&&deployRow.base+deployRow.glow>=10,
                      "Deployable Units ends at ∞ with a full 10-block bar");
                draw("workshop-deploy-max");
            }
            // Reset unit 1 to Defense=1 for the screenshot and remaining checks.
            world->_workshopVehicleLevels[1]=Workshop::VehicleLevels();
            world->_workshopVehicleLevels[1].Set(Workshop::Stat::Defense,1);
            world->_plasmaCurrencyBank=100000-cost;
            user.PopulateDatabasePage();
        }
        draw("workshop-upgrade");
    }
    // Unarmed units cannot upgrade Combat or Attack Speed.
    {
        int unarmed=-1;
        for(int id:user.db_session->catalog.Entries(0))
        {
            const auto &vp=user.db_session->definitions->GetVhclProtos()[id];
            if(vp.model_id==BACT_TYPES_UFO&&vp.weapon<0&&!vp.mgun_set&&vp.mgun_shot_time<=0&&!vp.radial_shot_enable&&vp.orbiter_weapon<=0)
            {unarmed=id;break;}
        }
        if(unarmed>=0)
        {
            world->_workshopOwned.insert(unarmed);
            check(!world->WorkshopUpgrade(0,unarmed,Workshop::Stat::Attack,0)&&
                  !world->WorkshopUpgrade(0,unarmed,Workshop::Stat::AttackSpeed,0),
                  "unarmed unit cannot upgrade Combat or Attack Speed");
            user.db_session->LoadWorkshopList(*world);
            for(size_t i=0;i<user.db_session->workshopRows.size();++i)
                if(!user.db_session->workshopRows[i].header&&user.db_session->workshopRows[i].parent<0&&user.db_session->workshopRows[i].id==unarmed)
                {user.db_page=(int)i/workshopLayout.rows;user.db_selected=(int)i%workshopLayout.rows;break;}
            user.PopulateDatabasePage();
            bool combatUp=false,speedUp=false;
            for(const auto &r:user.db_session->statRows)
            {
                if(r.stat==Workshop::Stat::Attack)combatUp=r.upgradable;
                if(r.stat==Workshop::Stat::AttackSpeed)speedUp=r.upgradable;
            }
            check(!combatUp&&!speedUp,"unarmed unit leaves Combat and Attack Speed + slots empty");
        }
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
        if(!world->GetWorkshopOwned().count(id)&&id!=NC_STACK_ypaworld::WorkshopResistanceHost&&defs._vhclProtos[id].model_id!=BACT_TYPES_GUN){rare=id;break;}
    if(rare>=0)defs._vhclProtos[rare].purchase_cost=250;
    user.db_session->LoadWorkshopList(*world);
    bool purchasable=false;
    for(const auto &row:user.db_session->workshopRows)purchasable=purchasable||(row.purchasable&&row.id==rare);
    check(rare>=0&&purchasable,"Workshop lists units for sale alongside owned units");
    // Buildings only upgrade Max Placements (attached guns upgrade as vehicles).
    {
        int bWithLimit=-1,bPower=-1;
        for(int bid:user.db_session->catalog.Entries(2))
        {
            const auto &bp=defs._buildProtos[bid];
            if(bWithLimit<0&&bp.max_placements>0)bWithLimit=bid;
            if(bPower<0&&bp.Power>0)bPower=bid;
        }
        if(bPower>=0)
        {
            world->_workshopBuildings.insert(bPower);
            check(!world->WorkshopUpgrade(2,bPower,Workshop::Stat::Energy,0)&&
                  !world->WorkshopUpgrade(2,bPower,Workshop::Stat::Defense,0)&&
                  !world->WorkshopUpgrade(2,bPower,Workshop::Stat::Radar,0),
                  "buildings cannot upgrade non-placement stats");
        }
        if(bWithLimit>=0)
        {
            world->_workshopBuildings.insert(bWithLimit);
            check(world->WorkshopUpgrade(2,bWithLimit,Workshop::Stat::Placements,0)&&
                  world->GetBuildingLevels(bWithLimit).placements==1,
                  "buildings can upgrade Max Placements");
            user.db_session->LoadWorkshopList(*world);
            for(size_t i=0;i<user.db_session->workshopRows.size();++i)
                if(!user.db_session->workshopRows[i].header&&user.db_session->workshopRows[i].category==2&&user.db_session->workshopRows[i].id==bWithLimit)
                {user.db_page=(int)i/workshopLayout.rows;user.db_selected=(int)i%workshopLayout.rows;break;}
            user.PopulateDatabasePage();
            int upCount=0;bool placementsUp=false;
            for(const auto &r:user.db_session->statRows)if(r.upgradable){++upCount;if(r.stat==Workshop::Stat::Placements)placementsUp=true;}
            check(upCount==1&&placementsUp,"building Workshop card offers only Max Placements as upgradable");
        }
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
    const int last=DatabaseLayout::For(*world).rows-1;
    click(DatabaseLayout::ListButton+last);
    check(user.db_selected==last&&user.db_entry_id==user.db_session->catalog.Entries(0)[last],"new bottom list row selects its real unit");
    click(UIWidgets::DB_BTN_BUILDINGS);
    check(user.db_tab==2&&user.db_session->card.valid,"Buildings button selects the building catalog");
    user.Input=nullptr;
    if(databaseBackground)databaseBackground->Delete();
    if(workshopBackground)workshopBackground->Delete();
    user.CloseDatabaseMenu();
    std::printf("DATABASE_RENDER CHECKS %d FAILURES %d\n",checks,failures);
    return failures?1:0;
}
