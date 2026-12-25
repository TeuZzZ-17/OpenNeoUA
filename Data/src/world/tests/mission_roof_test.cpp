// Real-map regression: authored roof placement, idle stability and roof descent.
// Run from the game root with the installed Test_Map-TeuZzZ assets.
#include <cstdlib>
#include <bits/stdc++.h>
#define protected public
#define private public
#include "game/yw.h"
#include "game/yw_internal.h"
#include "common/env.h"
#include "common/utils.h"
#include "system/system.h"
#include "system/movie.h"
#include "system/inivals.h"
#include "nucleus/loaders.h"
#include "world/parsers.h"
#include "world/collision_shape.h"
#include "game/ypatank.h"
#include "game/yparobo.h"
#undef protected
#undef private
#undef main

extern int RegisterNucleusClasses();


int main(int argc, char **argv)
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
    // GFX initialization persists its selected mode. Keep the user's exact file.
    RegisterNucleusClasses();System::RescanFonts();TF::Engine.Init();GFX::Engine.Init();
    if(hadVideoFile)std::ofstream("Data/Env/vid.def",std::ios::binary|std::ios::trunc)<<videoMode;
    else std::remove("Data/Env/vid.def");
    const Common::Point resolution(640,480);
    // Keep the native probe hidden at a small fixed drawable size.
    System::SetVideoMode(resolution,false);
    GFX::Engine.SetResVariables(resolution);
    GFX::Engine.ApplyResolution();GFX::Engine.RecreateScreenSurface();GFX::Engine.UpdateFBOSizes();
    SDL_PumpEvents();System::ProcessEvents();
    auto actual=System::GetResolution();
    int windowWidth=0,windowHeight=0;SDL_GetWindowSize(window,&windowWidth,&windowHeight);
    std::printf("Requested %dx%d; drawable %dx%d; window %dx%d\n",resolution.x,resolution.y,actual.x,actual.y,windowWidth,windowHeight);
    if(actual!=resolution)return 8;
    if (argc > 1 && std::string(argv[1]) == "--no-audio")
    {
        SDL_setenv_unsafe("ALSOFT_DRIVERS", "nonexistent", 1);
        auto &audio = SFXEngine::SFXe;
        audio.init();
        if (audio.AudioStream || audio.audio_channels)
            return 9;
        audio.setMasterVolume(0);
        audio.deinit();
        audio.deinit();
        System::Movie.Init();
        const auto start = SDL_GetTicks();
        System::Movie.PlayMovie("Data/Mov/Lose.mpg", 0);
        const auto elapsed = SDL_GetTicks() - start;
        std::printf("Silent movie elapsed %llu ms\n", static_cast<unsigned long long>(elapsed));
        return elapsed < 200 ? 10 : 0;
    }
    _putenv_s("ALSOFT_DRIVERS","null");SFXEngine::SFXe.init();SFXEngine::SFXe.setMasterVolume(0);
    std::printf("GL initialized\n");
    auto world=std::unique_ptr<NC_STACK_ypaworld>(new NC_STACK_ypaworld);
    UserData user;user.clear();user.p_YW=world.get();world->_GameShell=&user;
    world->_screenSize=GFX::Engine.GetVirtualUIResolution();world->_initScriptFilePath="data:scripts/Startup.cfg";
    world->_iniColors[68]=SDL_Color{180,205,209,255};
    if(!world->ypaworld_func166("language"))return 7;
    if(!world->ProtosInit()||!world->yw_LoadSet(3)){std::puts("Cold shell load failed");return 3;}
    std::printf("Shell loaded, font %d\n",world->_fontH);


    int checks=0,failures=0;
    auto check=[&](bool ok,const char *label){++checks;if(!ok){++failures;printf("FAIL %s\n",label);}};
    TLevelDescription map;
    check(world->sub_4DA41C(&map,"levels:single/L0101.LDF"),"real Test_Map-TeuZzZ parses");
    if(failures)return 9;
    check(world->LoadTypeMap(map.TypStr)&&world->LoadOwnerMap(map.OwnStr)&&world->LoadHightMap(map.HgtStr),"real level terrain maps load");
    check(world->yw_createRobos(map.Robos)&&world->LoadBlgMap(map.BlgStr),"real hosts and buildings load");
    if(failures)return 10;
    world->_collisionScene.reset(new Collision::Scene(*world));
    std::vector<MapSquad> squads;
    for(auto squad:map.Squads)if(squad.VhclID==1)squads.push_back(squad);
    const bool air=argc>1 && std::string(argv[1])=="--air-landing";
    const bool traffic=argc>1 && std::string(argv[1])=="--ground-traffic";
    if(traffic) squads.clear();
    if(air) {
        squads.clear();
        MapSquad squad;
        squad.Owner=1; squad.Count=1; squad.Useable=true;
        squad.VhclID=101; squad.X=3075; squad.Z=-18675;
        squads.push_back(squad);
        squad.VhclID=23; squad.Z=-19875;
        squads.push_back(squad);
    }
    world->yw_InitSquads(squads);
    for(int y=0;y<world->_mapSize.y;++y)for(int x=0;x<world->_mapSize.x;++x)
        world->CellCheckHealth(&world->_cells(x,y),World::OWNER_RECALC,nullptr);
    world->yw_InitTechUpgradeBuildings();world->InitGates();world->InitSuperItems();world->UpdatePowerEnergy();world->PrepareAllFillers();
    if(traffic) {
        System::IniConf::GameNewAI.Value=true;
        NC_STACK_yparobo *host=nullptr;
        for(auto *u:world->_unitsList)
            if(u->_bact_type==BACT_TYPES_ROBO && u->_owner==4) host=dynamic_cast<NC_STACK_yparobo*>(u);
        if(!host)return 11;
        std::set<NC_STACK_ypabact*> existing;
        for(auto *u:host->GetKidList())existing.insert(u);
        const int types[]={1,3,12,22,32,11};
        std::vector<MapSquad> army;
        for(int i=0;i<6;++i) {
            MapSquad s;s.Owner=4;s.VhclID=types[i];s.Count=8;s.Useable=true;
            s.X=7600+(i%2)*500;s.Z=-6000-(i/2)*600;army.push_back(s);
        }
        world->yw_InitSquads(army);
        std::vector<NC_STACK_ypabact*> leaders,units;
        const auto collect=[&](const auto &visit,NC_STACK_ypabact *u)->void {
            if(u->IsGroundUnit()) units.push_back(u);
            for(auto *child:u->GetKidList())visit(visit,child);
        };
        const vec3d goal(7800,0,-1800);
        world->SectorAt(World::PositionToSectorID(goal)).owner=2;
        for(auto *u:host->GetKidList())if(!existing.count(u)) {
            leaders.push_back(u);collect(collect,u);
            host->_roboState|=NC_STACK_yparobo::ROBOSTATE_SETDOCKTARGET;
            host->_roboDockTargetType=BACT_TGT_TYPE_CELL;host->_roboDockTargetPos=goal;
            host->_roboDockAggr=60;host->sub_4A9F24(u);
        }
        check(units.size()==48,"six mixed native squads created");
        TInputState input{};input.Period=20;user.Input=&input;
        double maxStep=0;std::set<NC_STACK_ypabact*> reached;
        for(int frame=0;frame<9000 && reached.size()<units.size();++frame) {
            std::vector<vec3d> before;for(auto *u:units)before.push_back(u->_position);
            world->_timeStamp+=20;world->_frameTime=20;
            update_msg step{};step.frameTime=20;step.gTime=world->_timeStamp;step.inpt=&input;
            for(auto *u:leaders)u->Update(&step);
            for(size_t i=0;i<units.size();++i) {
                auto *u=units[i];
                auto *t=dynamic_cast<NC_STACK_ypatank*>(u);
                const double stepLen=(u->_position-before[i]).XZ().length();
                if(stepLen>12.0 || (u->_gid==65695 && frame>=2127 && frame<=2133))
                    printf("JUMP frame=%d id=%d gid=%d step=%.2f land=%d from=(%.1f,%.1f,%.1f) to=(%.1f,%.1f,%.1f) phase=%d flags=%u way=%.1f ang=%.2f spd=%.2f wait=%d\n",
                        frame,u->_vehicleID,u->_gid,stepLen,!!(u->_status_flg&BACT_STFLAG_LAND),
                        before[i].x,before[i].y,before[i].z,u->_position.x,u->_position.y,u->_position.z,
                        t?t->_groundUnstuckPhase:-1,t?t->_tankCollisionFlag:0,t?t->_tankCollisionWay:0.f,
                        t?t->_tankCollisionAngle:0.f,u->_fly_dir_length,u->_waitCol_time);
                // Frame 0 settles freshly spawned squads apart; only motion after it is a march.
                if(frame>0)maxStep=std::max(maxStep,stepLen);
                if((u->_position-goal).XZ().length()<1200)reached.insert(u);
            }
            if(frame%1500==1499)printf("TRAFFIC_0101 t=%d reached=%zu/%zu maxStep=%.2f\n",(frame+1)*20,reached.size(),units.size(),maxStep);
            if(frame==2999 || frame==4499 || frame==5999 || frame==7499 || frame==8999) {
                for(auto *u:units) if(!reached.count(u)) {
                    auto *t=dynamic_cast<NC_STACK_ypatank*>(u);
                    const auto fwd=u->_rotation.AxisZ().XZ();
                    const auto tdir=u->_target_dir.XZ();
                    printf("STUCK t=%d id=%d gid=%d pos=(%.1f,%.1f,%.1f) fwd=(%.2f,%.2f) tdir=(%.2f,%.2f) phase=%d flags=%u way=%.1f ang=%.2f spd=%.1f wait=%d\n",
                        (frame+1)*20,u->_vehicleID,u->_gid,u->_position.x,u->_position.y,u->_position.z,
                        fwd.x,fwd.y,tdir.x,tdir.y,t?t->_groundUnstuckPhase:-1,t?t->_tankCollisionFlag:0,
                        t?t->_tankCollisionWay:0.f,t?t->_tankCollisionAngle:0.f,u->_fly_dir_length,u->_waitCol_time);
                }
            }
        }
        for(auto *u:units) {
            auto *t=dynamic_cast<NC_STACK_ypatank*>(u);
            printf("GROUND_0101 id=%d reached=%d x=%.1f z=%.1f primary=%d secondary=%d hp=%d target=%.1f,%.1f wp=%d/%d phase=%d flags=%u way=%.1f angle=%.1f speed=%.1f\n",
                u->_vehicleID,int(reached.count(u)),u->_position.x,u->_position.z,u->_primTtype,u->_secndTtype,u->_energy,
                u->_primTpos.x,u->_primTpos.z,u->_current_waypoint,u->_waypoints_count,t?t->_groundUnstuckPhase:-1,
                t?t->_tankCollisionFlag:0,t?t->_tankCollisionWay:0,t?t->_tankCollisionAngle:0,u->_fly_dir_length);
        }
        check(reached.size()==units.size(),"all native Host squads reach the attack sector");
        check(maxStep<12,"native traffic has no artificial position jumps");
        printf("MISSION_TRAFFIC CHECKS=%d FAILED=%d\n",checks,failures);
        world.release(); return failures?1:0;
    }
    if(air) {
        TInputState input{}; user.Input=&input;
        int tested=0;
        for(auto *host:world->_unitsList) for(auto *unit:host->GetKidList()) {
            if(unit->_vehicleID!=101 && unit->_vehicleID!=23) continue;
            ++tested;
            unit->_status=BACT_STATUS_IDLE;
            unit->_status_flg&=~BACT_STFLAG_LAND;
            unit->_position.y-=100;
            unit->_old_pos=unit->_position;
            for(bool manual:{false,true}) {
                if(manual) { unit->setBACT_viewer(true); unit->setBACT_inputting(true); }
                double low=1e9,high=-1e9;
                for(int frame=0;frame<700;++frame) {
                    const int dt=frame%2?13:27;
                    input.Period=dt; world->_timeStamp+=dt; world->_frameTime=dt;
                    update_msg step{}; step.frameTime=dt; step.gTime=world->_timeStamp; step.inpt=&input;
                    unit->_newtarget_time=unit->_clock;
                    unit->Update(&step);
                    if(frame>=450) {
                        low=std::min(low,double(unit->_position.y));
                        high=std::max(high,double(unit->_position.y));
                    }
                }
                printf("AIR_0101 id=%d manual=%d x=%.2f z=%.2f y=%.5f..%.5f land=%d shape=%d exact=%d\n",
                    unit->_vehicleID,manual,unit->_position.x,unit->_position.z,low,high,
                    !!(unit->_status_flg&BACT_STFLAG_LAND),unit->HasCollisionShape(),unit->getBACT_exactCollisions());
                check(unit->HasCollisionShape() && (unit->_status_flg&BACT_STFLAG_LAND) &&
                      unit->_energy>0 && high-low<.05,"landed aircraft stays at rest on 0101");
            }
            unit->setBACT_inputting(false); unit->setBACT_viewer(false); world->_viewerBact=nullptr;
        }
        check(tested==2,"both aircraft exercised");
        world.release(); return failures?1:0;
    }
    std::vector<NC_STACK_ypabact*> tanks;
    const auto collect=[&](const auto &visit,NC_STACK_ypabact *unit)->void {
        if(unit->_vehicleID==1)tanks.push_back(unit);
        for(auto *child:unit->GetKidList())visit(visit,child);
    };
    for(auto *unit:world->_unitsList)collect(collect,unit);
    check(tanks.size()==10,"the ten authored Weasel squad members are reached, including followers");
    int supportedRoofs=0,descentCases=0;
    for(auto *unit:tanks) {
        ypaworld_arg136 ray;ray.stPos=vec3d(unit->_position.x,-50000,unit->_position.z);ray.vect=vec3d::OY(100000);ray.flags=0;
        world->ypaworld_func136(&ray);
        check(ray.isect&&unit->GetBodyPosition().y<ray.isectPos.y,"authored Weasel starts above the collision surface");
        if(ray.isect&&ray.isectPos.y<unit->_pSector->height-50&&(unit->_status_flg&BACT_STFLAG_LAND))++supportedRoofs;
    }
    check(supportedRoofs>=3,"raised roof units start supported by the native ground controller");
    // Mission start with no vehicle selection, no driving and live squad collisions.
    // Updating the commander also updates all authored followers through AI_layer1.
    std::vector<int> settledEnergy;
    TInputState initialInput{};initialInput.Period=20;user.Input=&initialInput;
    for(int frame=0;frame<1900&&!tanks.empty();++frame) {
        world->_timeStamp+=20;update_msg update{};update.frameTime=20;update.gTime=world->_timeStamp;update.inpt=&initialInput;
        tanks.front()->Update(&update);
        if(frame==99)for(auto *unit:tanks)settledEnergy.push_back(unit->_energy);
    }
    for(size_t i=0;i<tanks.size();++i) {
        printf("AI_START_IDLE gid=%d hp=%d/%d\n",tanks[i]->_gid,settledEnergy[i],tanks[i]->_energy);
        check(tanks[i]->_energy>0&&tanks[i]->_energy==settledEnergy[i],"untouched initial AI squad stays alive with stable energy and live unit collisions");
    }
    user.cockpitCameraRuntimeMode=true;
    for(auto *unit:tanks) {
        unit->setBACT_viewer(true);unit->setBACT_inputting(true);
        // Isolate terrain acceptance from optional squad-to-squad collisions.
        const bool unitCollisions=unit->getBACT_bactCollisions();unit->setBACT_bactCollisions(false);
        TInputState input{};input.Period=20;user.Input=&input;
        auto tick=[&](){world->_timeStamp+=20;update_msg update{};update.frameTime=20;update.gTime=world->_timeStamp;update.inpt=&input;unit->Update(&update);};
        for(int frame=0;frame<100;++frame)tick();
        const int settledEnergy=unit->_energy;int maxRebounds=0;
        for(int frame=0;frame<1800;++frame){tick();maxRebounds=std::max(maxRebounds,(int)unit->_reb_count);}
        check(unit->_energy==settledEnergy&&unit->_energy>0&&maxRebounds<50,"idle Weasel does not keep losing energy or enter a fatal rebound loop");
        printf("ROOF_IDLE gid=%d hp=%d/%d rebounds=%d\n",unit->_gid,settledEnergy,unit->_energy,maxRebounds);
        ypaworld_arg136 roof;roof.stPos=unit->_position;roof.vect=vec3d::OY(100);roof.flags=0;world->ypaworld_func136(&roof);
        if(unit->_position.x>4100&&unit->_position.x<4300&&roof.isect&&roof.isectPos.y<unit->_pSector->height-100) {
            ++descentCases;const auto start=unit->_position;bool airborne=false;double furthest=start.z;
            input.Sliders[4]=1;
            for(int frame=0;frame<500;++frame){tick();airborne|=!(unit->_status_flg&BACT_STFLAG_LAND);furthest=std::max(furthest,unit->_position.z);}
            printf("ROOF_DESCENT gid=%d z=%.3f->%.3f airborne=%d hp=%d\n",unit->_gid,start.z,furthest,airborne,unit->_energy);
            check(airborne&&furthest>start.z+200&&unit->_energy>0,"real sloping-roof edge is crossed and the Weasel falls alive");
        }
        unit->setBACT_bactCollisions(unitCollisions);unit->setBACT_viewer(false);unit->setBACT_inputting(false);
        world->_viewerBact=nullptr;
    }
    check(descentCases>=2,"both real high-edge regression cases were exercised");
    user.Input=nullptr;
    printf("MISSION_ROOF CHECKS=%d FAILED=%d\n",checks,failures);
    // The fixture intentionally initialized only the loading/physics services.
    // The process owns their teardown rather than the interactive shell lifecycle.
    world.release();
    // The audio and driver threads are still running: skip the static destructors, which can deadlock with them.
    std::_Exit(failures != 0);
}
