// zndNet: receive buffers handed to UdpRecv in one batch.
#pragma once

#include "zndNet.h"
#include <array>
#include <vector>

namespace ZNDNet
{
// UdpRecv expects a null-terminated list of pointers with stable backing storage.
class ReceiveBatch
{
    std::vector<std::array<uint8_t, ZNDNET_BUFF_SIZE>> buffers;
    std::array<UDPpacket, ZNDNET_TUNE_MAXPKTS> packets{};
    std::array<UDPpacket *, ZNDNET_TUNE_MAXPKTS + 1> pointers{};

public:
    ReceiveBatch() : buffers(ZNDNET_TUNE_MAXPKTS)
    {
        for (size_t i = 0; i < packets.size(); ++i)
        {
            packets[i].data = buffers[i].data();
            packets[i].maxlen = ZNDNET_BUFF_SIZE;
            pointers[i] = &packets[i];
        }
    }

    ReceiveBatch(const ReceiveBatch &) = delete;
    ReceiveBatch &operator=(const ReceiveBatch &) = delete;
    UDPpacket **data() { return pointers.data(); }
};
}
