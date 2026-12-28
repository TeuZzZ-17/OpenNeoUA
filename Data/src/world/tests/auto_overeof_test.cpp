// Automatic overeof: hull and living Unit Guns decide the ground height.
#include "../collision_shape.h"
#include "game/yw.h"
#include "game/ypatank.h"
#include <cmath>
#include <cstdio>
#undef main

namespace {
int checks=0, failures=0;
void Check(bool ok,const char *name) { ++checks; if(!ok) { ++failures; std::printf("FAIL %s\n",name); } }

World::rbcolls Sphere(float y,float radius) {
    World::rbcolls c;
    World::TRoboColl s; s.coll_pos=vec3d(0,y,0); s.robo_coll_radius=radius;
    c.roboColls.push_back(s);
    return c;
}
}

int main() {
    std::setvbuf(stdout,nullptr,_IONBF,0);

    NC_STACK_ypatank tank, gun;
    tank._bact_type=BACT_TYPES_TANK; tank._rotation=mat3x3::Ident();
    tank._position=vec3d(0,-25,0); tank._overeof=25; tank._radius=0; gun._radius=0;

    tank.EnableAutoOvereof(25);
    tank.UpdateAutoOvereof(16);
    Check(tank._overeof==25,"no collisions keeps the default");

    tank._radius=30;
    tank.EnableAutoOvereof(25);
    Check(tank._overeof==30,"the vanilla radius gives the height");

    tank.ApplyCompoundCollision(Sphere(2,10));
    tank.EnableAutoOvereof(25);
    Check(tank._overeof==12,"hull spheres give the height");

    World::TRoboGun mount;
    mount.pos=vec3d(0,20,0);
    tank.SetUnitGuns({mount});
    gun.ApplyCompoundCollision(Sphere(0,6));
    tank._unitGuns[0].gun_obj=&gun;
    Check(tank.ComputeAutoOvereof()==26,"the lowest gun wins");

    // At spawn the guns are not there yet: they appear on the first update.
    tank._unitGuns[0].gun_obj=nullptr;
    tank.EnableAutoOvereof(25);
    tank._unitGuns[0].gun_obj=&gun;
    tank.UpdateAutoOvereof(16);
    Check(tank._overeof==26,"first evaluation snaps");
    Check(std::fabs(tank._position.y-(-25-(26-12)))<0.01,"a grounded unit is lifted with its new height");

    tank.ClearUnitGunPointer(&gun);
    const float y=tank._position.y;
    tank.UpdateAutoOvereof(16);
    Check(tank._overeof<26 && tank._overeof>12,"a lost gun lowers the unit gradually");
    for(int i=0;i<100;++i) tank.UpdateAutoOvereof(16);
    Check(tank._overeof==12,"the unit settles on its hull");
    Check(std::fabs(tank._position.y-(y+14))<0.01,"a grounded unit settles down");

    tank._overeofAuto=false; tank._overeof=33;
    tank.SetUnitGuns({mount});
    tank.UpdateAutoOvereof(16);
    Check(tank._overeof==33,"an authored value is never recalculated");

    tank._unitGuns.clear();
    std::printf("CHECKS=%d FAILED=%d\n",checks,failures); return failures?1:0;
}
