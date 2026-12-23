// zndNet: events queued for the game.
#ifndef ZNDNET_EVENT_H_INCLUDED
#define ZNDNET_EVENT_H_INCLUDED

#include <cstdint>
#include <list>
#include <memory>
#include <string>
#include <vector>

namespace ZNDNet
{

enum
{
    EVENT_DISCONNECT,   //On disconnect
    EVENT_CONNECTED,    //
    EVENT_CONNERR,
    EVENT_SESSION_LIST, //Sessions list receieved
    EVENT_SESSION_JOIN, //Success join
    EVENT_SESSION_FAIL, //Error join or create
    EVENT_SESSION_LEAVE,
    EVENT_SESSION_END,
    EVENT_SESSION_LEAD,  //
    EVENT_USER_LIST,
    EVENT_USER_ADD,
    EVENT_USER_LEAVE,
    EVENT_DATA,
};


class Event
{
public:
    const uint32_t type;
    const uint32_t value;
    uint32_t size = 0;
    uint32_t __id = 0;

    Event(uint32_t _type, uint32_t _value)
    : type(_type), value(_value)
    {}

    virtual ~Event() = default;
};

class EventNameID: public Event
{
public:
    std::string name;
    uint64_t id = 0;

    EventNameID(uint32_t _type, uint32_t _value, const std::string &_name, uint64_t _id)
    : Event(_type, _value), name(_name), id(_id)
    {}
};

class EventData: public Event
{
public:
    uint64_t from = 0;
    bool     cast = false;
    uint64_t to = 0;
    std::vector<uint8_t> data; // Same length as size
    uint8_t  channel = 0;

    EventData(uint32_t _type, uint32_t _value, uint64_t _from, bool _cast, uint64_t _to, uint32_t _sz, const uint8_t *_data, uint8_t _channel)
    : Event(_type, _value), from(_from), cast(_cast), to(_to), channel(_channel)
    {
        if (_sz && _data)
        {
            data.assign(_data, _data + _sz);
            size = _sz;
        }
    }
};

using EventPtr = std::unique_ptr<Event>;
using EventList = std::list<EventPtr>;

}

#endif
