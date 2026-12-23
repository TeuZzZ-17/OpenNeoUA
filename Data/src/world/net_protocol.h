#ifndef WORLD_NET_PROTOCOL_H_INCLUDED
#define WORLD_NET_PROTOCOL_H_INCLUDED

namespace World { namespace NetProtocol {
// Names the game in the transport handshake. A host does not answer other programs.
constexpr char ServiceId[] = "UA:SOURCE TEST NETWORK";
static_assert(sizeof(ServiceId) - 1 <= 255, "service identity fits handshake length");

// Version of the network messages, sent in the same handshake. Raise it with every
// change of a message (yw_net.h) or of what it means: a host refuses other versions,
// instead of playing with somebody who reads the messages differently.
constexpr unsigned ProtoVer = 2;    // 2: up to six players
inline bool ProtoCompatible(unsigned peer) { return peer == ProtoVer; }

// Two bytes after the player's name, low byte first. A version of the game that
// does not send them yet reads as 0.
inline void EncodeProtoVer(unsigned ver, unsigned char out[2])
{
    out[0] = (unsigned char)(ver & 0xFF);
    out[1] = (unsigned char)((ver >> 8) & 0xFF);
}
inline unsigned DecodeProtoVer(const unsigned char in[2]) { return (unsigned)in[0] | ((unsigned)in[1] << 8); }
} }

#endif
