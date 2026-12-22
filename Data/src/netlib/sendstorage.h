// zndNet: data waiting to be sent.
#ifndef ZNDNET_SENDSTORAGE_H_INCLUDED
#define ZNDNET_SENDSTORAGE_H_INCLUDED

#include <deque>
#include <vector>
#include <algorithm>
#include <list>
#include <string.h>

#include "addrseq.h"

namespace ZNDNet
{

class RefData
{
public:
    inline size_t size() {return _datasz;};
    inline int32_t unlink() {return --_refcnt;};
    inline void link() {++_refcnt;};
    inline int32_t refs() {return _refcnt;};

    void copy(void *dst) {copy(dst, 0, _datasz);};
    void copy(void *dst, size_t nbytes) {copy(dst, 0, nbytes);};

    virtual void copy(void *dst, size_t pos, size_t nbytes) = 0;
    virtual ~RefData() {};

protected:
    RefData(): _datasz(0), _refcnt(0) {};

protected:
    size_t    _datasz;
    int32_t   _refcnt;
};


class RefDataStatic: public RefData
{
public:
    uint8_t *get() { return _data.data(); }

    void copy(void *dst, size_t pos, size_t nbytes) override
    {
        if (dst && nbytes && pos <= _datasz && nbytes <= _datasz - pos)
            memcpy(dst, _data.data() + pos, nbytes);
    }

    static RefDataStatic *create(size_t sz)
    {
        return new RefDataStatic(sz);
    };
    static RefDataStatic *create(uint8_t *data, size_t sz)
    {
        return new RefDataStatic(data, sz);
    };
protected:

    RefDataStatic(uint8_t *data, size_t sz) : RefDataStatic(sz)
    {
        if (data && sz)
            memcpy(_data.data(), data, sz);
    }

    explicit RefDataStatic(size_t sz) : _data(sz) { _datasz = sz; }

private:
    std::vector<uint8_t> _data;
};

class RefDataWStream: public RefData
{
public:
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
        _datasz = _data.size();
    }

    void writeU8(uint8_t bt)
    {
        write(&bt, sizeof(bt));
    }

    void writeU32(uint32_t dw)
    {
        write(&dw, 4);
    }

    void writeU64(uint64_t qw)
    {
        write(&qw, 8);
    }

    void writeStr(const std::string &str)
    {
        if (str.size())
            write(str.c_str(), str.size());
    }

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
        const size_t base = mode == 0 ? 0 : (mode == 1 ? _pos : _datasz);
        const auto next = static_cast<int64_t>(base) + pos;
        if (next < 0 || static_cast<size_t>(next) > _datasz)
            return false;
        _pos = static_cast<size_t>(next);
        return true;
    }

    size_t tell() const { return _pos; }

    void copy(void *dst, size_t pos, size_t nbytes) override
    {
        if (dst && nbytes && pos <= _datasz && nbytes <= _datasz - pos)
            memcpy(dst, _data.data() + pos, nbytes);
    }

    static RefDataWStream *create(uint32_t blocksize = 0x4000)
    {
        return new RefDataWStream(blocksize);
    };
    static RefDataWStream *create(uint8_t *data, size_t sz, uint32_t blocksize = 0x4000)
    {
        return new RefDataWStream(data, sz, blocksize);
    };
protected:
    explicit RefDataWStream(uint32_t blocksize) : _initialCapacity(blocksize) {}

    RefDataWStream(uint8_t *data, size_t sz, uint32_t blocksize) : RefDataWStream(blocksize)
    {
        write(data, sz);
    }

private:
    std::vector<uint8_t> _data;
    size_t _pos = 0;
    const size_t _initialCapacity;
};

struct SendingData
{
    AddrSeq  addr;
    RefData *pdata;
    size_t   sended;
    size_t   retryUpTo;
    uint8_t  flags;

    uint16_t tr_cnt;
    uint64_t timeout;

    uint32_t  schnl;  //For sync sending
    uint8_t   uchnl;

    SendingData(const AddrSeq &_addr, RefData *_data, uint8_t _flags)
    {
        addr = _addr;
        pdata = _data;
        flags = _flags;

        sended = 0;
        retryUpTo = 0;
        tr_cnt = RETRY_GARANT;
        timeout = 0;

        schnl = PKT_NO_CHANNEL;
        uchnl = PKT_CHNL_NOT_SET;

        if (pdata)
            pdata->link();
    }

    SendingData(const IPaddress &_addr, uint32_t _seq, RefData *_data, uint8_t _flags)
    {
        addr.set(_addr, _seq);
        pdata = _data;
        flags = _flags;

        sended = 0;
        retryUpTo = 0;
        tr_cnt = RETRY_GARANT;
        timeout = 0;

        schnl = PKT_NO_CHANNEL;
        uchnl = PKT_CHNL_NOT_SET;

        if (pdata)
            pdata->link();
    }

    ~SendingData()
    {
        if (pdata)
        {
            if (pdata->unlink() == 0)
                delete pdata;
        }
    }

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

typedef std::list<SendingData *> SendingList;

}

#endif
