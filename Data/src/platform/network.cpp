// NC_STACK_network: network object interface.
#include <cinttypes>
#include <cstdio>
#include <cstddef>
#include <cstring>
#include "platform/network.h"



size_t NC_STACK_network::Init(IDVList &stak)
{
    if ( !NC_STACK_nucleus::Init(stak) )
        return 0;

    return 1;
}

size_t NC_STACK_network::Deinit()
{
    return NC_STACK_nucleus::Deinit();
}

