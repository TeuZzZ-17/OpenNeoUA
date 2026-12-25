// Level history events: conquests, kills, power, upgrades (debriefing and saves).
#ifndef WORLD_HISTORY_H_INCLUDED
#define WORLD_HISTORY_H_INCLUDED

#include <array>
#include "common/memstream.h"
#include "common/types.h"


namespace World
{
namespace History
{

enum TYPES
{
    TYPE_UNK        = 0,
    TYPE_FRAME      = 1,
    TYPE_CONQ       = 2,
    TYPE_VHCLKILL   = 3,
    TYPE_VHCLCREATE = 4,
    TYPE_PLASMA     = 5,
    TYPE_POWERST    = 6,
    TYPE_UPGRADE    = 7,

    // Num elements
    TYPES_COUNT      = 8
};

class Record
{
public:
    const uint8_t type;
    const size_t dataSize;

public:
    Record() : type(TYPE_UNK), dataSize(0) {};
    virtual ~Record() {};
    virtual Common::ByteArray MakeByteArray() const { return Common::ByteArray();};
    virtual void WriteBytes(void *dst) const {} ;
    virtual void ReadBytes(const void *bt) {};

    virtual void AddScore(std::array<TPlayerStatus, World::CVFractionsCount> *score) const {};

    Record& operator=(const Record& b)
    {
        return *this;
    }

    bool ReadByteArray(const Common::ByteArray &bt)
    {
        if (bt.size() < dataSize)
            return false;

        ReadBytes(bt.data());
        return true;
    }

protected:
    Record(uint8_t tp, size_t sz) : type(tp), dataSize(sz) {};
};

class Frame: public Record
{
public:
    uint32_t TimeStamp = 0;
public:
    Frame() : Record(TYPE_FRAME, 4) {};
    Frame(uint32_t ts)
    : Record(TYPE_FRAME, 4)
    {
        TimeStamp = ts;
    };

    Common::ByteArray MakeByteArray() const override
    {
        Common::ByteArray tmp;
        tmp.push_back(TYPE_FRAME);
        Common::AppendByteUL32(&tmp, TimeStamp);
        return tmp;
    }

    void WriteBytes(void *dst) const override
    {
        uint8_t *d = static_cast<uint8_t *>(dst);
        d[0] = TYPE_FRAME;
        Utils::ByteUL32(&d[1], TimeStamp);
    }

    void ReadBytes(const void *bt) override
    {
        TimeStamp = Utils::UL32Byte(bt);
    }
};

class Conq: public Record
{
public:
    int32_t secX = 0;
    int32_t secY = 0;
    uint8_t owner = 0;
public:
    Conq() : Record(TYPE_CONQ, 3) {};
    Conq(int32_t x, int32_t y, uint8_t ow)
     : Record(TYPE_CONQ, 3)
    {
        secX = x;
        secY = y;
        owner = ow;
    };

    Common::ByteArray MakeByteArray() const override
    {
        Common::ByteArray tmp;
        tmp.push_back(TYPE_CONQ);
        tmp.push_back(secX);
        tmp.push_back(secY);
        tmp.push_back(owner);
        return tmp;
    }

    void WriteBytes(void *dst) const override
    {
        uint8_t *d = static_cast<uint8_t *>(dst);
        d[0] = TYPE_CONQ;
        d[1] = secX;
        d[2] = secY;
        d[3] = owner;
    }

    void ReadBytes(const void *bt) override
    {
        const uint8_t *d = static_cast<const uint8_t *>(bt);
        secX = d[0];
        secY = d[1];
        owner = d[2];
    }

    void AddScore(std::array<TPlayerStatus, 8> *score) const override
    {
        if (owner >= score->size())
            return;

        score->at(owner).SectorsTaked++;
        score->at(owner).Score++;
    }
};

class VhclKill: public Record
{
public:
    uint8_t owners = 0; // 0..2 victim   3..5 killer   6  victim is user   7  killer is user
    uint16_t vp = 0;  // 0x8000 if robo
    uint8_t posX = 0;
    uint8_t posY = 0;
public:
    VhclKill() : Record(TYPE_VHCLKILL, 5) {};
    VhclKill(uint8_t owns, uint16_t vps, uint8_t x, uint8_t y)
    : Record(TYPE_VHCLKILL, 5)
    {
        owners = owns;
        vp = vps;
        posX = x;
        posY = y;
    };

    Common::ByteArray MakeByteArray() const override
    {
        Common::ByteArray tmp;
        tmp.push_back(TYPE_VHCLKILL);
        tmp.push_back(owners);
        Common::AppendByteUL16(&tmp, vp);
        tmp.push_back(posX);
        tmp.push_back(posY);
        return tmp;
    }

    void WriteBytes(void *dst) const override
    {
        uint8_t *d = static_cast<uint8_t *>(dst);
        d[0] = TYPE_VHCLKILL;
        d[1] = owners;
        Utils::ByteUL16(&d[2], vp);
        d[4] = posX;
        d[5] = posY;
    }

    void ReadBytes(const void *bt) override
    {
        const uint8_t *d = static_cast<const uint8_t *>(bt);
        owners = d[0];
        vp = Utils::UL16Byte(&d[1]);
        posX = d[3];
        posY = d[4];
    }

    void AddScore(std::array<TPlayerStatus, 8> *score) const override
    {
        uint8_t owner = (owners >> 3) & 7;
        int flags = owners & 0xC0;

        if (owner >= score->size())
            return;

        score->at(owner).DestroyedUnits++;

        if ( flags == 0x80 )
        {
            score->at(owner).DestroyedByUser++;
            score->at(owner).Score += 20;
        }
        else if ( flags == 0xC0 )
        {
            score->at(owner).DestroyedByUser++;
            score->at(owner).Score += 200;
        }
        else
        {
            score->at(owner).Score += 10;
        }

        if ( vp & 0x8000 )
            score->at(owner).Score += 1000;
    }
};


class VhclCreate: public Record
{
public:
    uint8_t owner = 0;
    uint16_t vp = 0;
    uint8_t posX = 0;
    uint8_t posY = 0;
public:
    VhclCreate() : Record(TYPE_VHCLCREATE, 5) {};
    VhclCreate(uint8_t own, uint16_t visual, uint8_t x, uint8_t y)
    : Record(TYPE_VHCLCREATE, 5)
    {
        owner = own;
        vp = visual;
        posX = x;
        posY = y;
    };

    Common::ByteArray MakeByteArray() const override
    {
        Common::ByteArray tmp;
        tmp.push_back(TYPE_VHCLCREATE);
        tmp.push_back(owner);
        Common::AppendByteUL16(&tmp, vp);
        tmp.push_back(posX);
        tmp.push_back(posY);
        return tmp;
    }

    void WriteBytes(void *dst) const override
    {
        uint8_t *d = static_cast<uint8_t *>(dst);
        d[0] = TYPE_VHCLCREATE;
        d[1] = owner;
        Utils::ByteUL16(&d[2], vp);
        d[4] = posX;
        d[5] = posY;
    }

    void ReadBytes(const void *bt) override
    {
        const uint8_t *d = static_cast<const uint8_t *>(bt);
        owner = d[0];
        vp = Utils::UL16Byte(&d[1]);
        posX = d[3];
        posY = d[4];
    }
};


class Plasma: public Record
{
public:
    uint64_t amount = 0;
    uint8_t posX = 0;
    uint8_t posY = 0;
    uint8_t owner = 0;

public:
    Plasma() : Record(TYPE_PLASMA, 11), amount(0), posX(0), posY(0), owner(0) {};
    Plasma(uint64_t value, uint8_t x, uint8_t y, uint8_t own)
    : Record(TYPE_PLASMA, 11), amount(value), posX(x), posY(y), owner(own) {};

    Common::ByteArray MakeByteArray() const override
    {
        Common::ByteArray tmp;
        tmp.push_back(TYPE_PLASMA);
        Common::AppendByteUL32(&tmp, (uint32_t)(amount & 0xFFFFFFFFULL));
        Common::AppendByteUL32(&tmp, (uint32_t)(amount >> 32));
        tmp.push_back(posX);
        tmp.push_back(posY);
        tmp.push_back(owner);
        return tmp;
    }

    void WriteBytes(void *dst) const override
    {
        uint8_t *d = static_cast<uint8_t *>(dst);
        d[0] = TYPE_PLASMA;
        Utils::ByteUL32(&d[1], (uint32_t)(amount & 0xFFFFFFFFULL));
        Utils::ByteUL32(&d[5], (uint32_t)(amount >> 32));
        d[9] = posX;
        d[10] = posY;
        d[11] = owner;
    }

    void ReadBytes(const void *bt) override
    {
        const uint8_t *d = static_cast<const uint8_t *>(bt);
        amount = (uint64_t)Utils::UL32Byte(&d[0]) |
                 ((uint64_t)Utils::UL32Byte(&d[4]) << 32);
        posX = d[8];
        posY = d[9];
        owner = d[10];
    }
};


class PowerST: public Record
{
public:
    int32_t secX = 0;
    int32_t secY = 0;
    uint8_t owner = 0;
public:
    PowerST() : Record(TYPE_POWERST, 3) {};
    PowerST(int32_t x, int32_t y, uint8_t ow)
     : Record(TYPE_POWERST, 3)
    {
        secX = x;
        secY = y;
        owner = ow;
    };

    Common::ByteArray MakeByteArray() const override
    {
        Common::ByteArray tmp;
        tmp.push_back(TYPE_POWERST);
        tmp.push_back(secX);
        tmp.push_back(secY);
        tmp.push_back(owner);
        return tmp;
    }

    void WriteBytes(void *dst) const override
    {
        uint8_t *d = static_cast<uint8_t *>(dst);
        d[0] = TYPE_POWERST;
        d[1] = secX;
        d[2] = secY;
        d[3] = owner;
    }

    void ReadBytes(const void *bt) override
    {
        const uint8_t *d = static_cast<const uint8_t *>(bt);
        secX = d[0];
        secY = d[1];
        owner = d[2];
    }

    void AddScore(std::array<TPlayerStatus, 8> *score) const override
    {
        if (owner >= score->size())
            return;

        score->at(owner).Score += 100;
        score->at(owner).Power++;
    }
};


class Upgrade: public Record
{
public:
    int32_t secX = 0;
    int32_t secY = 0;
    uint8_t owner = 0;
    uint8_t upgradeType = 0;
    uint16_t lastVhcl = 0;
    uint16_t lastWeapon = 0;
    uint16_t lastBuild = 0;
    uint8_t lastAbility = 0; // lives in the padding byte of the vanilla record

public:
    Upgrade()
    : Record(TYPE_UPGRADE, 11)
    {
        secX = 0;
        secY = 0;
        owner = 0;
        upgradeType = UPGRADE_NONE;
        lastVhcl = 0;
        lastWeapon = 0;
        lastBuild = 0;
    };

    Upgrade(int32_t sctX, int32_t sctY, uint8_t own, uint8_t tp, uint16_t lastV, uint16_t lastW, uint16_t lastB, uint8_t lastA = 0)
    : Record(TYPE_UPGRADE, 11)
    {
        secX = sctX;
        secY = sctY;
        owner = own;
        upgradeType = tp;
        lastVhcl = lastV;
        lastWeapon = lastW;
        lastBuild = lastB;
        lastAbility = lastA;
    }

    Common::ByteArray MakeByteArray() const override
    {
        Common::ByteArray tmp;
        tmp.push_back(TYPE_UPGRADE);
        tmp.push_back(secX);
        tmp.push_back(secY);
        tmp.push_back(owner);
        tmp.push_back(upgradeType);
        tmp.push_back(lastAbility);
        Common::AppendByteUL16(&tmp, lastVhcl);
        Common::AppendByteUL16(&tmp, lastWeapon);
        Common::AppendByteUL16(&tmp, lastBuild);
        return tmp;
    }

    void WriteBytes(void *dst) const override
    {
        uint8_t *d = static_cast<uint8_t *>(dst);
        d[0] = TYPE_UPGRADE;
        d[1] = secX;
        d[2] = secY;
        d[3] = owner;
        d[4] = upgradeType;
        d[5] = lastAbility;
        Utils::ByteUL16(&d[6], lastVhcl);
        Utils::ByteUL16(&d[8], lastWeapon);
        Utils::ByteUL16(&d[10], lastBuild);
    }

    void ReadBytes(const void *bt) override
    {
        const uint8_t *d = static_cast<const uint8_t *>(bt);
        secX = d[0];
        secY = d[1];
        owner = d[2];
        upgradeType = d[3];
        lastAbility = d[4];
        lastVhcl = Utils::UL16Byte(&d[5]);
        lastWeapon = Utils::UL16Byte(&d[7]);
        lastBuild = Utils::UL16Byte(&d[9]);
    }

    void AddScore(std::array<TPlayerStatus, 8> *score) const override
    {
        if (owner >= score->size())
            return;

        score->at(owner).Score += 500;
        score->at(owner).Upgrades++;
    }
};



class Instance
{
public:
    Instance()
    {
        instances[TYPE_FRAME] = std::make_unique<Frame>();
        instances[TYPE_CONQ] = std::make_unique<Conq>();
        instances[TYPE_VHCLKILL] = std::make_unique<VhclKill>();
        instances[TYPE_VHCLCREATE] = std::make_unique<VhclCreate>();
        instances[TYPE_PLASMA] = std::make_unique<Plasma>();
        instances[TYPE_POWERST] = std::make_unique<PowerST>();
        instances[TYPE_UPGRADE] = std::make_unique<Upgrade>();
    }

    Record *operator[](size_t i)
    {
        return i < instances.size() ? instances[i].get() : nullptr;
    }


protected:
    std::array<std::unique_ptr<Record>, TYPES_COUNT> instances;
};


inline bool FillDecoderBStrm(Record *d, Common::BlocksStream::Reader *r)
{
    return d->ReadByteArray( r->Read( d->dataSize ) );
}


}
}

#endif
