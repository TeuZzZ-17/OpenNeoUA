// Helpers shared by the yw_net*.cpp files (not a public interface).
#ifndef YW_NET_INTERNAL_H_INCLUDED
#define YW_NET_INTERNAL_H_INCLUDED

// Internal header of the network game implementation (yw_net*.cpp).
// Not part of the public interface: helpers defined in yw_net.cpp and shared with
// yw_net_normmsg.cpp (message handling) and yw_net_session.cpp (session upkeep).

#include <string>
#include "game/yw.h"
#include "game/yw_net.h"
#include "platform/windp.h"

extern uint32_t bact_id;
extern bool SPEED_DOWN_NET;

void netDebug_AddCreated(uint8_t owner, uint32_t id);
void netDebug_addDestroyed(uint8_t owner, uint32_t id);

NC_STACK_ypabact *NetGetBactByID(NC_STACK_ypabact *host, uint32_t id);
NC_STACK_ypabact *yw_netGetMissileByID(NC_STACK_ypabact *host, uint32_t id);
NC_STACK_ypabact *yw_netGetMissileOfBact(NC_STACK_ypabact *host, uint32_t mslId, uint32_t bactId);
NC_STACK_ypabact *yw_netFindReorderUnit(NC_STACK_ypabact *bact_host, uint32_t ID);
int yw_netGetUnitsCount(NC_STACK_ypabact *host);

void yw_cleanPlayer(NC_STACK_ypaworld *yw, const std::string &name, uint8_t owner, uint8_t mode);
void yw_netSendUpdate(NC_STACK_ypaworld *yw, uint8_t owner, const char *recvID);
bool yw_netRecvUpdate(NC_STACK_ypaworld *yw, uamessage_update *msg, int owner);

// yw_net_normmsg.cpp
size_t yw_handleNormMsg(NC_STACK_ypaworld *yw, windp_recvMsg *msg, size_t remaining, std::string *err);

#endif // YW_NET_INTERNAL_H_INCLUDED
