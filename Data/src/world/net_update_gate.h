// When to ask a player for an update of all his units, and when to answer.
//
// Whoever gets a message about a unit he does not have asks its owner for
// everything he has (REQUPDATE). The answer (UPDATE) is up to 49 176 bytes and
// replaces all units of that player, so until it is there his messages about
// single units are ignored. There is one gate for every other player.
//
// Answers may follow each other a little faster than questions, so a question
// that was delayed on its way is not refused.
//
// Times are milliseconds of the world's clock. The differences are unsigned: they
// stay right when the clock wraps, and a clock that starts again counts as "long
// ago", never as a pause without an end.
#ifndef WORLD_NET_UPDATE_GATE_H_INCLUDED
#define WORLD_NET_UPDATE_GATE_H_INCLUDED

#include <cstdint>

namespace World { namespace NetUpdate {

constexpr std::uint32_t PendingHoldMs = 2000;     // how long a question waits for its answer
constexpr std::uint32_t RequestIntervalMs = 5000; // between REQUPDATEs to one peer
constexpr std::uint32_t AnswerIntervalMs = 4000;  // between UPDATEs to one peer

class PeerGate
{
public:
    // Requester side. While an update is pending, the peer's unit events are
    // ignored because the update will replace the tree they apply to.
    bool HoldsEvents(std::uint32_t nowMs) const
    {
        return pending_ && Within(requestedAtMs_, nowMs, PendingHoldMs);
    }
    bool MayRequest(std::uint32_t nowMs) const
    {
        return !HoldsEvents(nowMs) && !(requested_ && Within(requestedAtMs_, nowMs, RequestIntervalMs));
    }
    void Requested(std::uint32_t nowMs)
    {
        requested_ = true;
        pending_ = true;
        requestedAtMs_ = nowMs;
    }
    // The requested UPDATE (or any UPDATE from this peer) arrived.
    void UpdateArrived() { pending_ = false; }

    // Responder side: this peer asked us for our tree.
    bool MayAnswer(std::uint32_t nowMs) const
    {
        return !(answered_ && Within(answeredAtMs_, nowMs, AnswerIntervalMs));
    }
    void Answered(std::uint32_t nowMs)
    {
        answered_ = true;
        answeredAtMs_ = nowMs;
    }

private:
    static bool Within(std::uint32_t sinceMs, std::uint32_t nowMs, std::uint32_t spanMs)
    {
        return static_cast<std::uint32_t>(nowMs - sinceMs) < spanMs;
    }

    bool requested_ = false;
    bool pending_ = false;
    bool answered_ = false;
    std::uint32_t requestedAtMs_ = 0;
    std::uint32_t answeredAtMs_ = 0;
};

} }
#endif
