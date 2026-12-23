// zndNet: receive, send and update threads shared by client, server and single.
#include "receive_batch.h"

namespace ZNDNet
{

void ZNDNet::StartWorkers(uint32_t sendChannels)
{
    threadsEnd = false;
    recvThread = std::thread(&ZNDNet::RecvLoop, this);
    sendThread = std::thread(&ZNDNet::SendLoop, this, sendChannels);
    updateThread = std::thread(&ZNDNet::UpdateLoop, this);
}

void ZNDNet::Stop()
{
    threadsEnd = true;
    for (std::thread *thread : {&updateThread, &recvThread, &sendThread})
        if (thread->joinable())
            thread->join();
}

void ZNDNet::RecvLoop()
{
    ReceiveBatch batch;

    while (!threadsEnd)
    {
        const int numrecv = Net::UdpRecv(sock, batch.data());

        for (int i = 0; i < numrecv; i++)
        {
            const UDPpacket &pkt = *batch.data()[i];
            if (AcceptsFrom(pkt.address))
                Recv_PushInRaw(std::make_unique<InRawPkt>(pkt));
        }

        SDL_Delay(IdleDelay(std::max(numrecv, 0)));
    }
}

bool ZNDNet::SendNext(SendingData &dta, UDPpacket &pkt, bool &sent)
{
    const uint8_t res = PrepareOutPacket(dta, pkt);
    sent = res != 0;
    if (sent)
        Net::UdpSend(sock, &pkt);
    return res != 2; // 2: more parts to send
}

void ZNDNet::SendLoop(uint32_t channels)
{
    std::vector<uint8_t> sendBuffer(ZNDNET_BUFF_SIZE);
    std::vector<uint32_t> syncThings(channels + 1, 0); // +extra channel for incorrect channels

    UDPpacket pkt{};
    pkt.data = sendBuffer.data();
    pkt.maxlen = ZNDNET_BUFF_SIZE;
    pkt.channel = -1;

    uint32_t loop = 1;
    bool lastloop = false; // One more turn after the stop, for the system packets left

    while (!threadsEnd || !lastloop)
    {
        if (threadsEnd)
            lastloop = true;

        size_t left = 0;
        {
            std::scoped_lock modify(sendModifyMutex);
            Send_TakePushed();

            size_t sendedBytes = 0;
            for (auto it = sendActive.begin(); it != sendActive.end() && (!threadsEnd || lastloop); )
            {
                if (sendedBytes >= ZNDNET_TUNE_SEND_MAXDATA)
                {
                    sendedBytes = 0;
                    SDL_Delay(ZNDNET_TUNE_SEND_DELAY);
                }

                SendingData &dta = **it;
                const bool system = dta.flags & PKT_FLAG_SYSTEM;

                if (!system)
                {
                    const bool async = dta.schnl == PKT_NO_CHANNEL || (dta.flags & PKT_FLAG_ASYNC);
                    uint32_t &lastUse = syncThings[std::min(dta.schnl, channels)];

                    // One packet for every channel on each loop
                    if (lastloop || (!async && lastUse == loop))
                    {
                        ++it;
                        continue;
                    }

                    if (!async)
                        lastUse = loop;
                }

                bool sent = false;
                const bool done = SendNext(dta, pkt, sent);
                if (sent)
                    sendedBytes += pkt.len;

                if (!done && !system) // Not all data was sent, keep it for the next loop
                {
                    ++it;
                    continue;
                }

                if (sent && !system && (dta.flags & PKT_FLAG_GARANT) && dta.tr_cnt)
                {
                    dta.timeout = TIMEOUT_GARANT + ttime.GetTicks();
                    std::scoped_lock lock(confirmQueueMutex);
                    confirmQueue.push_back(std::move(*it));
                }
                it = sendActive.erase(it);
            }

            Send_TakePushed(); // They count for the next delay
            left = sendActive.size();
        }

        loop++;
        SDL_Delay(left > ZNDNET_TUNE_MAXPKTS ? 0 : IdleDelay(left));
    }
}

void ZNDNet::UpdateLoop()
{
    while (!threadsEnd)
    {
        uint32_t pktsRecv = 0;

        if (mode == MODE_SINGLE)
        {
            // The game calls this one often: lock for every packet, not for all of them
            const uint64_t forceBrake = ttime.GetTicks() + TIMEOUT_CLI_RECV_MAX;
            while (ttime.GetTicks() < forceBrake && ProcessNextPacket())
                pktsRecv++;

            std::scoped_lock sync(eSyncMutex);
            InterprocessUpdate();
        }
        else
        {
            std::scoped_lock sync(eSyncMutex);
            const uint64_t limit = mode == MODE_SERVER ? TIMEOUT_SRV_RECV_MAX : TIMEOUT_CLI_RECV_MAX;
            const uint64_t forceBrake = ttime.GetTicks() + limit;
            while (ttime.GetTicks() < forceBrake && ProcessNextPacket())
                pktsRecv++;

            InterprocessUpdate();
        }

        SDL_Delay(pktsRecv > ZNDNET_TUNE_MAXPKTS ? 1 : 1 + IdleDelay(pktsRecv));
    }

    recvThread.join();
    sendThread.join();

    OnWorkersEnd();

    Send_Clear();
    Confirm_Clear();
    Pending_Clear();
    Recv_Clear();

    Net::UdpClose(sock);
    sock = nullptr;
}

bool ZNDNet::ProcessNextPacket()
{
    InRawPktPtr raw = Recv_PopInRaw();
    if (!raw)
        return false; // No more packets -> do other things

    std::scoped_lock sync(eSyncMutex);
    const PktPtr pkt = Recv_PreparePacket(std::move(raw));
    if (!pkt)
        return true;

    if (pkt->flags & PKT_FLAG_SYSTEM)
    {
        ProcessSystemPkt(pkt.get());
    }
    else
    {
        if (pkt->flags & PKT_FLAG_GARANT)
            SendDelivered(pkt->seqid, pkt->addr);

        ProcessRegularPkt(pkt.get());
    }
    return true;
}

PktPtr ZNDNet::Recv_PreparePacket(InRawPktPtr raw)
{
    if (!raw->Parse())
        return nullptr; // Incorrect packet

    NetUser *from = FindSender(raw->addr);

    if (raw->hdr.flags & PKT_FLAG_SYSTEM)
        return std::make_unique<Pkt>(std::move(*raw), from);

    if (!from && KnownSendersOnly())
        return nullptr;

    if (!(raw->hdr.flags & PKT_FLAG_PART))
        return std::make_unique<Pkt>(std::move(*raw), from);

    // Incomplete data, do assembly
    const AddrSeq ipseq(raw->addr, raw->hdr.seqid);
    auto it = std::find_if(pendingPkt.begin(), pendingPkt.end(),
        [&ipseq](const InPartedPktPtr &parted) { return parted->ipseq == ipseq; });

    if (it == pendingPkt.end())
        it = pendingPkt.insert(pendingPkt.end(),
            std::make_unique<InPartedPkt>(ipseq, raw->hdr.fsize, raw->hdr.flags, raw->hdr.uchnl));

    if (!(*it)->Feed(std::move(raw), ttime.GetTicks()))
        return nullptr; // Not complete yet

    const InPartedPktPtr whole = std::move(*it);
    pendingPkt.erase(it);
    return std::make_unique<Pkt>(std::move(*whole), from);
}

}
