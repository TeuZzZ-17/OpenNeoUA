#include "netlib/receive_batch.h"
#include <memory>
#include <cstdio>

int main()
{
    ZNDNet::ReceiveBatch batch;
    auto packets = batch.data();
    if (packets[ZNDNET_TUNE_MAXPKTS] != nullptr)
        return 1;
    for (int i = 0; i < ZNDNET_TUNE_MAXPKTS; ++i)
    {
        if (!packets[i] || packets[i]->maxlen != ZNDNET_BUFF_SIZE || packets[i]->channel != -1)
            return 2;
        packets[i]->data[0] = i;
    }
    for (int i = 0; i < ZNDNET_TUNE_MAXPKTS; ++i)
        if (packets[i]->data[0] != i)
            return 3;
    std::unique_ptr<ZNDNet::RefDataWStream> stream(ZNDNet::RefDataWStream::create(3));
    stream->writeStr("abcdef");
    if (!stream->seek(-3,2))
        return 4;
    stream->writeStr("12");
    char bytes[6]{};
    stream->copy(bytes,0,6);
    if (std::string(bytes,6) != "abc12f")
        return 5;
    stream->seek(0,2);
    stream->writeSzStr(std::string(256,'z'));
    stream->writeU8(42);
    uint8_t length = 0, last = 0;
    stream->copy(&length,6,1);
    stream->copy(&last,7+length,1);
    std::printf("length=%u next=%u expected=42\n",length,last);
    return length != 255 || last != 42;
}
