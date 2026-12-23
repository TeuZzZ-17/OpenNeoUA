// Why a client connection attempt failed, as windp::Connect records it: one
// reason for each of the transport's EVENT_CONNERR codes (errcode.h) and for
// the failures that have no code, with a name for the log.
#ifndef ZNDNET_CONNFAIL_H_INCLUDED
#define ZNDNET_CONNFAIL_H_INCLUDED

#include <cstdint>
#include "errcode.h"

namespace ZNDNet
{

enum ConnectFailure
{
    CONNFAIL_NONE = 0,
    CONNFAIL_ADDRESS,   // the host name or address does not resolve
    CONNFAIL_NO_ANSWER, // no CONNECTED within the wait, or the transport's own timeout
    CONNFAIL_FULL,      // no free seat, or the match has started
    CONNFAIL_NAME,      // the host found no free name for this player
    CONNFAIL_VERSION,   // the host has another version of the network messages
    CONNFAIL_DROPPED,   // the transport disconnected during the handshake
};

inline ConnectFailure ConnectFailureFromRefusal(uint32_t code)
{
    switch (code)
    {
    case ERR_CONN_FULL:    return CONNFAIL_FULL;
    case ERR_CONN_NAME:    return CONNFAIL_NAME;
    case ERR_CONN_VERSION: return CONNFAIL_VERSION;
    default:               return CONNFAIL_NO_ANSWER; // ERR_CONN_TIMEOUT
    }
}

inline const char *ConnectFailureName(int failure)
{
    switch (failure)
    {
    case CONNFAIL_NONE:      return "none";
    case CONNFAIL_ADDRESS:   return "address";
    case CONNFAIL_NO_ANSWER: return "no_answer";
    case CONNFAIL_FULL:      return "full";
    case CONNFAIL_NAME:      return "name";
    case CONNFAIL_VERSION:   return "version";
    case CONNFAIL_DROPPED:   return "dropped";
    default:                 return "unknown";
    }
}

}

#endif
