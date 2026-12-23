// zndNet: incoming raw, partial and complete packets.
#ifndef ZNDNET_INPKT_H_INCLUDED
#define ZNDNET_INPKT_H_INCLUDED

#include <algorithm>
#include <cstring>
#include <list>
#include <memory>
#include <vector>

#include "types.h"
#include "addrseq.h"
#include "utils.h"

namespace ZNDNet
{

struct InRawPktHdr
{
    uint8_t   flags = 0;
    uint32_t  fsize = 0;    //Full size
    uint32_t  offset = 0;   //Offset
    uint32_t  seqid = 0;
    uint8_t  *data = nullptr;
    size_t    datasz = 0;
    uint8_t   uchnl = PKT_CHNL_NOT_SET;

    bool Parse(uint8_t *_data, size_t len)
    {
        if (!_data || !len)
            return false; // No data

        flags = _data[HDR_OFF_FLAGS];

        if (flags & PKT_FLAG_SYSTEM)
        {
            if (flags & (~PKT_FLAG_MASK_SYSTEM)) // Only system flags must be setted
                return false;

            if (len < HDR_OFF_SYS_MINSZ)
                return false;

            data = &_data[HDR_OFF_SYS_DATA];
            datasz = len - HDR_OFF_SYS_DATA;
        }
        else
        {
            // Incorrect flags
            if ( (flags & (~PKT_FLAG_MASK_NORMAL)) )
                return false;

            if (len < HDR_OFF_SEQID + 4)
                return false;

            seqid  = readU32( &_data[HDR_OFF_SEQID] );
            uchnl  = _data[HDR_OFF_CHANNEL];

            if (uchnl >= ZNDNET_USER_SCHNLS)
                uchnl = PKT_CHNL_NOT_SET;

            if (flags & PKT_FLAG_PART)
            {
                if (len < HDR_OFF_PART_MINSZ)
                    return false;

                fsize  = readU32( &_data[HDR_OFF_PART_FSIZE] );
                offset = readU32( &_data[HDR_OFF_PART_OFFSET] );
                data   = &_data[HDR_OFF_PART_DATA];
                datasz = len - HDR_OFF_PART_DATA;
            }
            else
            {
                if (len < HDR_OFF_MINSZ)
                    return false;

                offset = 0;
                fsize  = len - HDR_OFF_DATA;
                data   = &_data[HDR_OFF_DATA];
                datasz = fsize;
            }

            // The size is what the sender claims: don't let it ask for any amount of memory
            if (fsize > EVENTS_DATA_MAX || datasz > fsize || offset > fsize - datasz)
                return false;
        }

        return true;
    }
};

// Raw input packets
struct InRawPkt
{
    IPaddress addr;
    std::vector<uint8_t> data;

    // Fill by parser, points into data (moving the vector keeps it valid)
    InRawPktHdr hdr;

    explicit InRawPkt(const UDPpacket &pkt)
    {
        if (pkt.len > 0 && pkt.data)
        {
            data.assign(pkt.data, pkt.data + pkt.len);
            addr = pkt.address;
        }
    }

    InRawPkt(const InRawPkt &) = delete;
    InRawPkt &operator=(const InRawPkt &) = delete;

    bool Parse() { return hdr.Parse(data.data(), data.size()); }
};

using InRawPktPtr = std::unique_ptr<InRawPkt>;
using InRawList = std::list<InRawPktPtr>;


// Used for packets assembly
struct InPartedPkt
{
    AddrSeq   ipseq;
    uint64_t  timeout = 0;
    size_t    nextOff = 0;
    std::vector<uint8_t> data;
    uint8_t   flags;
    uint8_t   uchnl;
    uint8_t   retry = RETRY_GARANT;
    InRawList parts; // Arrived before the part at nextOff

    InPartedPkt(const AddrSeq& _ipseq, size_t _len, uint8_t _flags, uint8_t _channel)
    : ipseq(_ipseq), data(_len), flags(_flags), uchnl(_channel)
    {}

    // True when the whole message is here
    bool Feed(InRawPktPtr pkt, uint64_t timestamp)
    {
        if (!pkt || !pkt->hdr.data || !pkt->hdr.datasz ||
            pkt->hdr.seqid != ipseq.seq ||
            pkt->hdr.offset < nextOff ||
            data.size() < pkt->hdr.offset + pkt->hdr.datasz)
            return false;

        if (pkt->hdr.offset == nextOff)
        {
            const bool garant = pkt->hdr.flags & PKT_FLAG_GARANT;
            timeout = timestamp + (garant ? TIMEOUT_PENDING_GARANT : TIMEOUT_PENDING); // For retry

            Append(*pkt);

            // Check applicability of other parts
            for (auto it = parts.begin(); it != parts.end(); )
            {
                const size_t offset = (*it)->hdr.offset;
                if (offset > nextOff)
                {
                    ++it;
                    continue;
                }

                const bool next = offset == nextOff;
                if (next)
                    Append(**it);

                it = parts.erase(it); // Used, or already covered by another part
                if (next)
                    it = parts.begin();
            }
        }
        else
        {
            parts.push_back(std::move(pkt));
        }

        return nextOff >= data.size();
    }

    // End of the hole at nextOff, 0 if there is no hole
    size_t RetryUpTo() const
    {
        size_t upto = data.size();
        for (const InRawPktPtr &pkt : parts)
            upto = std::min<size_t>(pkt->hdr.offset, upto);

        return upto > nextOff ? upto : 0;
    }

private:
    void Append(const InRawPkt &pkt)
    {
        memcpy(&data[nextOff], pkt.hdr.data, pkt.hdr.datasz);
        nextOff += pkt.hdr.datasz;
    }
};

using InPartedPktPtr = std::unique_ptr<InPartedPkt>;
using PartedList = std::list<InPartedPktPtr>;


// Complete message, ready to be processed
struct Pkt
{
    IPaddress addr;

    uint8_t   flags;
    uint32_t  seqid;
    uint8_t  *data; // Points into the bytes kept below
    size_t    datasz;

    uint8_t   uchnl;

    NetUser  *user;

    Pkt(InRawPkt &&pk, NetUser *usr)
    : addr(pk.addr), flags(pk.hdr.flags), seqid(pk.hdr.seqid)
    , data(pk.hdr.data), datasz(pk.hdr.datasz), uchnl(pk.hdr.uchnl)
    , user(usr), _bytes(std::move(pk.data))
    {}

    Pkt(InPartedPkt &&pk, NetUser *usr)
    : addr(pk.ipseq.addr), flags(pk.flags), seqid(pk.ipseq.seq)
    , data(pk.data.data()), datasz(pk.data.size()), uchnl(pk.uchnl)
    , user(usr), _bytes(std::move(pk.data))
    {}

    Pkt(const Pkt &) = delete;
    Pkt &operator=(const Pkt &) = delete;

private:
    std::vector<uint8_t> _bytes;
};

using PktPtr = std::unique_ptr<Pkt>;


}

#endif
