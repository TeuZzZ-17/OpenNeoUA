// zndNet: 64-bit millisecond clock.
#ifndef ZNDNET_TICK_H_INCLUDED
#define ZNDNET_TICK_H_INCLUDED

#include <SDL3/SDL_timer.h>

namespace ZNDNet
{

// Milliseconds since the start. No state: every network thread reads it.
struct Tick64
{
    uint64_t GetTicks() const { return SDL_GetTicks(); }
};

}

#endif
