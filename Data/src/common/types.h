// Shared list typedefs (BactList, MissileList...) and the player status record.
#ifndef TYPES_H_INCLUDED
#define TYPES_H_INCLUDED

#include <inttypes.h>
#include <string>
#include <list>
#include "common/listnode.h"


struct cellArea;
class NC_STACK_ypabact;
class NC_STACK_ypamissile;

namespace Engine
{
using StringList = std::list< std::string >;

}

namespace World
{
using RefBactList = RefList<NC_STACK_ypabact *>;
using BactList = std::list<NC_STACK_ypabact *>;
using MissileList = std::list<NC_STACK_ypamissile *>;

struct TPlayerStatus
{
    int32_t DestroyedUnits = 0;
    int32_t DestroyedByUser = 0;
    int32_t ElapsedTime = 0;
    int32_t SectorsTaked = 0;
    int32_t Score = 0;
    int32_t Power = 0;
    int32_t Upgrades = 0;
};

}
#endif // TYPES_H_INCLUDED
