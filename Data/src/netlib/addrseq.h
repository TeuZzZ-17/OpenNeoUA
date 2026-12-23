// zndNet: address and sequence number pair, identifies a multipart packet.
#ifndef ZNDNET_ADDRSEQ_H_INCLUDED
#define ZNDNET_ADDRSEQ_H_INCLUDED


namespace ZNDNet
{

struct AddrSeq
{
    IPaddress addr;
    uint32_t seq = 0;

    AddrSeq() = default;
    AddrSeq(const IPaddress &_addr, uint32_t _seq) : addr(_addr), seq(_seq) {}

    void set(const IPaddress &_addr, uint32_t _seq)
    {
        addr = _addr;
        seq = _seq;
    }

    bool operator== (const AddrSeq& b) const noexcept
    {
        return addr.host == b.addr.host && addr.port == b.addr.port && seq == b.seq;
    }
};

}

#endif
