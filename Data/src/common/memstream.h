// Byte buffers (ByteArray) with little/big-endian append helpers.
#ifndef MEBLOCK_H_INCLUDED
#define MEBLOCK_H_INCLUDED

#include <stdlib.h>
#include <inttypes.h>
#include <cstring>
#include <algorithm>
#include <deque>
#include <vector>

namespace Common
{

using ByteArray = std::vector<uint8_t>;

inline void Append(ByteArray* a, const ByteArray& b)
{
    if (b.size())
        a->insert(a->end(), b.begin(), b.end());
}

inline void AppendByteUL16(ByteArray* a, uint16_t v)
{
    a->push_back(v & 0xFF);
    a->push_back((v >> 8) & 0xFF);
}

inline void AppendByteUL32(ByteArray* a, uint32_t v)
{
    a->push_back(v & 0xFF);
    a->push_back((v >> 8) & 0xFF);
    a->push_back((v >> 16) & 0xFF);
    a->push_back((v >> 24) & 0xFF);
}

inline ByteArray ByteUL16(uint16_t v)
{
    ByteArray tmp(2);
    tmp[0] = v & 0xFF;
    tmp[1] = (v >> 8) & 0xFF;
    return tmp;
}

inline ByteArray ByteUL32(uint32_t v)
{
    ByteArray tmp(4);
    tmp[0] = v & 0xFF;
    tmp[1] = (v >> 8) & 0xFF;
    tmp[2] = (v >> 16) & 0xFF;
    tmp[3] = (v >> 24) & 0xFF;
    return tmp;
}


class MeBlock
{
protected:
    ByteArray _mem;
    size_t _endPos = 0;
    bool _finish = false;
    size_t _pos = 0;

public:
    const size_t _reservedSize;

    explicit MeBlock(size_t sz = 0x400) : _mem(sz), _reservedSize(sz) {}

    size_t GetUnusedSize()
    {
        return _reservedSize - _endPos;
    }

    size_t GetSize()
    {
        return _endPos;
    }

    void *Alloc(size_t sz)
    {
        if (_finish)
            return nullptr;

        if (_reservedSize - _endPos < sz)
            return nullptr;

        void *tmp = _mem.data() + _endPos;
        _endPos += sz;
        return tmp;
    }

    /***
     * Return number writed bytes
     ***/
    size_t Write(const void *data, size_t sz)
    {
        size_t e = _reservedSize;

        if (_finish)
            e = _endPos;

        if (!data || !sz || _pos >= e)
            return 0;

        size_t maxWrite = e - _pos;

        if (maxWrite > sz)
            maxWrite = sz; //Can write all

        memcpy(_mem.data() + _pos, data, maxWrite);

        _pos += maxWrite;
        if (!_finish && _endPos < _pos)
            _endPos = _pos;

        return maxWrite;
    }

    size_t Write(const ByteArray &data)
    {
        return Write(data.data(), data.size());
    }

    size_t Read(size_t pos, void *dst, size_t sz) const
    {
        if (!dst || pos >= _endPos)
            return 0;
        const auto count = std::min(sz, _endPos - pos);
        std::memcpy(dst, _mem.data() + pos, count);
        return count;
    }

    ByteArray Read(size_t pos, size_t sz) const
    {
        if (pos >= _endPos)
            return {};
        const auto first = _mem.begin() + pos;
        return {first, first + std::min(sz, _endPos - pos)};
    }

    bool SetWritePos(size_t pos)
    {
        if (pos > _endPos)
            return false;

        _pos = pos;
        return true;
    }

    void Lock()
    {
        _finish = true;
    }

    bool IsLocked()
    {
        return _finish;
    }

    void Clean()
    {
        _finish = false;
        _pos = 0;
        _endPos = 0;
    }
};

class BlocksStream
{
public:
class Reader;
friend class Reader;

    class Reader
    {
    friend class BlocksStream;
    public:
        size_t Size()
        {
            return _o.Size();
        }

        size_t Tell()
        {
            return _pos;
        }

        bool SetPos(size_t pos)
        {
            if (pos > _o.Size())
                return false;

            size_t off = 0;
            size_t i = 0;
            for(auto &blk : _o._blocks)
            {
                if (pos >= off && pos < off + blk.GetSize() )
                {
                    _blockPos = pos - off;
                    _idx = i;
                    _pos = pos;
                    return true;
                }

                off += blk.GetSize();
                i++;
            }
            return false;
        }

        size_t Read(void *data, size_t sz)
        {
            if (!data || _o._blocks.empty())
                return 0;

            size_t readed = 0;
            while(readed != sz && _idx < _o._blocks.size())
            {
                auto &blk = _o._blocks[_idx];

                size_t r = blk.Read(_blockPos, static_cast<uint8_t *>(data) + readed, sz - readed);

                readed += r;

                _pos += r;
                _blockPos += r;

                if (_blockPos >= blk.GetSize())
                {
                    _blockPos = 0;
                    _idx++;
                }
            }

            return readed;
        }

        ByteArray Read(size_t sz)
        {
            if (_pos >= Size())
                return {};
            ByteArray data(std::min(sz, Size() - _pos));
            data.resize(Read(data.data(), data.size()));
            return data;
        }

        bool ReadU8(uint8_t *v)
        {
            return Read(v, 1) == 1;
        }

        bool ReadUL16(uint16_t *v)
        {
            return Read(v, 2) == 2;
        }

        bool ReadUL32(uint32_t *v)
        {
            return Read(v, 4) == 4;
        }

        uint8_t ReadU8()
        {
            uint8_t v = 0;
            Read(&v, 1);
            return v;
        }

        uint16_t ReadUL16()
        {
            uint16_t v = 0;
            if ( Read(&v, 2) == 2 )
                return v;
            return 0;
        }

        uint32_t ReadUL32()
        {
            uint32_t v = 0;
            if ( Read(&v, 4) == 4 )
                return v;
            return 0;
        }

        bool Eof()
        {
            return _pos >= _o.Size();
        }

    protected:
        Reader(BlocksStream &o)
        : _o(o)
        {
            _pos = 0;
            _idx = 0;
            _blockPos = 0;
        };

    protected:
        BlocksStream & _o;
        size_t _pos;
        size_t _idx;
        size_t _blockPos;
    };

public:
    BlocksStream(size_t blkSize = 4096)
    : _blkSize(blkSize)
    {
        _size = 0;
    }

    size_t Write(const void *data, size_t sz)
    {
        if (!data || !_blkSize)
            return 0;
        const auto *bytes = static_cast<const uint8_t *>(data);
        size_t written = 0;
        while (written < sz)
        {
            if (_blocks.empty() || !_blocks.back().GetUnusedSize())
                _blocks.emplace_back(_blkSize);
            written += _blocks.back().Write(bytes + written, sz - written);
        }
        _size += written;
        return written;
    }

    size_t Write(const ByteArray &data)
    {
        return Write(data.data(), data.size());
    }

    bool WriteU8(uint8_t v)
    {
        return Write(&v, 1) == 1;
    }

    bool WriteUL16(uint16_t v)
    {
        return Write(&v, 2) == 2;
    }

    bool WriteUL32(uint32_t v)
    {
        return Write(&v, 4) == 4;
    }

    size_t Size()
    {
        return _size;
    }

    void Clear()
    {
        _blocks.clear();

        _size = 0;
    }

    Reader GetReader()
    {
        return Reader(*this);
    }

protected:
    using _tBlockList = std::deque<MeBlock>;

    _tBlockList    _blocks;
    size_t         _size;

    const size_t _blkSize;
};

}

#endif