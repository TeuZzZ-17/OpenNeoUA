// zndNet: data waiting to be sent.
#ifndef ZNDNET_SENDSTORAGE_H_INCLUDED
#define ZNDNET_SENDSTORAGE_H_INCLUDED

#include <deque>
#include <vector>
#include <algorithm>
#include <cstring>
#include <list>
#include <memory>
#include <string>

#include "addrseq.h"

namespace ZNDNet
{

// Read only once it is queued: a broadcast shares one copy between all its receivers, and those are
// released by different threads, so the owner is always a RefDataPtr.
class RefData
{
public:
    virtual ~RefData() = default;

    RefData(const RefData &) = delete;
    RefData &operator=(const RefData &) = delete;

    size_t size() const { return _data.size(); }

    void copy(void *dst) const { copy(dst, 0, size()); }
    void copy(void *dst, size_t nbytes) const { copy(dst, 0, nbytes); }

    void copy(void *dst, size_t pos, size_t nbytes) const
    {
        if (dst && nbytes && pos <= size() && nbytes <= size() - pos)
            memcpy(dst, _data.data() + pos, nbytes);
    }

protected:
    RefData() = default;
    explicit RefData(size_t sz) : _data(sz) {}

    std::vector<uint8_t> _data;
};

using RefDataPtr = std::shared_ptr<const RefData>;


class RefDataStatic: public RefData
{
public:
    explicit RefDataStatic(size_t sz) : RefData(sz) {}

    RefDataStatic(const void *data, size_t sz) : RefData(sz)
    {
        if (data && sz)
            memcpy(_data.data(), data, sz);
    }

    uint8_t *get() { return _data.data(); }
};

class RefDataWStream: public RefData
{
public:
    explicit RefDataWStream(size_t blocksize = 0x4000) : _initialCapacity(blocksize) {}

    void write(const void *src, size_t nbytes)
    {
        if (!src || !nbytes || nbytes > _data.max_size() - _pos)
            return;
        const auto end = _pos + nbytes;
        if (_data.empty())
            _data.reserve(std::max(end, _initialCapacity));
        if (end > _data.size())
            _data.resize(end);
        memcpy(_data.data() + _pos, src, nbytes);
        _pos = end;
    }

    void writeU8(uint8_t bt) { write(&bt, sizeof(bt)); }
    void writeU32(uint32_t dw) { write(&dw, sizeof(dw)); }
    void writeU64(uint64_t qw) { write(&qw, sizeof(qw)); }
    void writeStr(const std::string &str) { write(str.data(), str.size()); }

    void writeSzStr(const std::string &str)
    {
        const auto length = std::min<size_t>(str.size(), UINT8_MAX);
        writeU8(static_cast<uint8_t>(length));
        write(str.data(), length);
    }

    bool seek(int32_t pos, uint8_t mode)
    {
        if (mode > 2)
            return false;
        const size_t base = mode == 0 ? 0 : (mode == 1 ? _pos : size());
        const auto next = static_cast<int64_t>(base) + pos;
        if (next < 0 || static_cast<size_t>(next) > size())
            return false;
        _pos = static_cast<size_t>(next);
        return true;
    }

    size_t tell() const { return _pos; }

private:
    size_t _pos = 0;
    const size_t _initialCapacity;
};

struct SendingData
{
    AddrSeq    addr;
    RefDataPtr pdata;
    size_t     sended = 0;
    size_t     retryUpTo = 0;
    uint8_t    flags = 0;

    uint16_t   tr_cnt = RETRY_GARANT;
    uint64_t   timeout = 0;

    uint32_t   schnl = PKT_NO_CHANNEL;  //For sync sending
    uint8_t    uchnl = PKT_CHNL_NOT_SET;

    SendingData(const AddrSeq &_addr, RefDataPtr _data, uint8_t _flags)
    : addr(_addr), pdata(std::move(_data)), flags(_flags)
    {}

    SendingData(const IPaddress &_addr, uint32_t _seq, RefDataPtr _data, uint8_t _flags)
    : SendingData(AddrSeq(_addr, _seq), std::move(_data), _flags)
    {}

    void SetChannel(uint32_t userIDX, uint32_t userChnl = 0)
    {
        if (userChnl != PKT_CHNL_NOT_SET && userIDX < ZNDNET_USERS_MAX && userChnl < ZNDNET_USER_SCHNLS)
        {
            schnl = userIDX * ZNDNET_USER_SCHNLS + userChnl;
            uchnl = userChnl;
        }
        else
        {
            schnl = PKT_NO_CHANNEL;
            uchnl = PKT_CHNL_NOT_SET;
        }
    }
};

using SendingDataPtr = std::unique_ptr<SendingData>;
using SendingList = std::list<SendingDataPtr>;

}

#endif
