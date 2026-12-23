// Sound engine (SFXEngine): carriers, volume/pitch handling, music and sound events.
#ifndef ENGINE_MILES_H_INCLUDED
#define ENGINE_MILES_H_INCLUDED

#include <array>
#include "gfx.h"
#include "platform/wrapal.h"

inline constexpr int AUDIO_CHANNELS = 256;

struct TSndCarrier;

struct TSndFXParam
{
    int time = 0;
    int slot = 0;
    float mag0 = 0.0;
    float mag1 = 0.0;
    // <pal|shk>_<event>_fade_inout = in|out (ms). 0 = no fade (vanilla).
    int fade_in = 0;
    int fade_out = 0;
};

struct TSndFxPosParam : TSndFXParam
{
    float mute = 0.0;
    vec3d pos;

    // Shakes activate from their authored intensity; legacy shk_*_slot is only
    // kept for vanilla scripts that relied on slot = 1 with default mag0 = 1.
    bool IsActive() const
    {
        return mag0 != 0.0f || mag1 != 0.0f;
    }

    void ApplyLegacySlot(int legacySlot)
    {
        if ( legacySlot > 0 && !IsActive() )
            mag0 = 1.0f;
    }
};

struct TSampleData
{
    void *Data = nullptr;
    int bufsz = 0;
    int field_8 = 0;
    int SampleRate = 0;
    int field_10 = 0;
    ALenum Format = AL_FORMAT_MONO8;
    std::vector<uint8_t> _Buffer;
};

// Bytes per sample frame of an OpenAL buffer format (unknown formats count as 1).
int SFX_SampleFrameSize(ALenum format);

struct TSampleParams
{
    TSampleData *Sample = nullptr;
    uint8_t Loop = 0;
    int16_t Vol = 0;
    int SampleRate = 0;
    size_t Offset = 0;
    int SampleCnt = 0;
    int rlOffset = 0;
    int rlSmplCnt = 0;
};

struct TSoundSource
{
    enum Flags
    {
        FLAG_LOOP     = (1 << 0),
        FLAG_ENABLED  = (1 << 1),
        FLAG_PLAY     = (1 << 2),

        FLAG_PFX      = (1 << 3),
        FLAG_PFXEN    = (1 << 4),
        FLAG_PFXPL    = (1 << 5),

        FLAG_SHK      = (1 << 6),
        FLAG_SHKEN    = (1 << 7),
        FLAG_SHKPL    = (1 << 8),

        FLAG_FRAGM    = (1 << 9),
    };


    TSampleData *PSample = nullptr;
    TSndFXParam *PPFx = nullptr;
    TSndFxPosParam *PShkFx = nullptr;
    std::vector<TSampleParams> *PFragments = nullptr;
    int16_t Volume = 0;
    // Optional internal gameplay-zone radius (e.g. Mobile Power power_radius_xyz).
    // Not a script sound radius parameter; 0 = standard sound attenuation.
    float ZoneRadius = 0.0f;
    // snd_<event>_fade_inout = in|out (ms) volume fade. 0 = no fade (vanilla).
    int FadeIn = 0;
    int FadeOut = 0;
    // Optional runtime lifetime for finite looped effects whose sample itself
    // has no natural end (for example a propagating SuperItem wave).
    double FadeDuration = 0.0;
    // Release phase of a looping PAL/SHK source (see SFXEngine::ReleaseCarrier):
    // the loop is already told to stop and only plays its fade_out.
    bool Releasing = false;
    size_t ReleaseTime = 0;
    uint16_t Flags = 0;
    int Pitch = 0;
    // OpenNeoUA authored pitch range. Fixed values use min == max; min~max
    // ranges are resolved once per playback by SFXEngine::startSound().
    int PitchBase = 0;
    int PitchMin = 0;
    int PitchMax = 0;
    bool PitchConfigured = false;
    // Some runtime effects intentionally raise a loop above the legacy 44.1 kHz
    // playback ceiling. Disabled by default so vanilla sounds keep their exact
    // historical rate limit.
    bool AllowExtendedRate = false;
    TSndCarrier *PCarrier = nullptr;
    int16_t Priority = 0;
    int16_t PriorityBias = 0;
    bool IgnoreTimeScale = false;
    size_t CurrentFrag = 0;
    size_t StartTime = 0;
    float PFxMag = 0.0;
    float ShkMag = 0.0;
    int16_t ResultVol = 0;
    int16_t ResultPan = 0;
    int ResultRate = 0;

    void ConfigurePitchRange(int minPitch, int maxPitch);
    // Copies pitch and volume fade of another sound.
    void CopyConfig(const TSoundSource &source);

    inline bool IsLoop()
    {
        return (Flags & FLAG_LOOP) != 0;
    }

    inline bool IsEnabled()
    {
        return (Flags & FLAG_ENABLED) != 0;
    }

    inline bool IsPlay()
    {
        return (Flags & FLAG_PLAY) != 0;
    }

    inline bool IsPFx()
    {
        return (Flags & FLAG_PFX) != 0;
    }

    inline bool IsPFxEnabled()
    {
        return (Flags & FLAG_PFXEN) != 0;
    }

    inline bool IsPFxPlay()
    {
        return (Flags & FLAG_PFXPL) != 0;
    }

    inline bool IsShk()
    {
        return (Flags & FLAG_SHK) != 0;
    }

    inline bool IsShkEnabled()
    {
        return (Flags & FLAG_SHKEN) != 0;
    }

    inline bool IsShkPlay()
    {
        return (Flags & FLAG_SHKPL) != 0;
    }

    inline bool IsFragmented()
    {
        return (Flags & FLAG_FRAGM) != 0;
    }



    inline void SetLoop(bool en)
    {
        if (en)
            Flags |= FLAG_LOOP;
        else
            Flags &= ~FLAG_LOOP;
    }

    inline void SetEnabled(bool en)
    {
        if (en)
            Flags |= FLAG_ENABLED;
        else
            Flags &= ~FLAG_ENABLED;
    }

    inline void SetPlay(bool en)
    {
        if (en)
            Flags |= FLAG_PLAY;
        else
            Flags &= ~FLAG_PLAY;
    }

    inline void SetPFx(bool en)
    {
        if (en)
            Flags |= FLAG_PFX;
        else
            Flags &= ~FLAG_PFX;
    }

    inline void SetPFxEnable(bool en)
    {
        if (en)
            Flags |= FLAG_PFXEN;
        else
            Flags &= ~FLAG_PFXEN;
    }

    inline void SetPFxPlay(bool en)
    {
        if (en)
            Flags |= FLAG_PFXPL;
        else
            Flags &= ~FLAG_PFXPL;
    }

    inline void SetShk(bool en)
    {
        if (en)
            Flags |= FLAG_SHK;
        else
            Flags &= ~FLAG_SHK;
    }

    inline void SetShkEnable(bool en)
    {
        if (en)
            Flags |= FLAG_SHKEN;
        else
            Flags &= ~FLAG_SHKEN;
    }

    inline void SetShkPlay(bool en)
    {
        if (en)
            Flags |= FLAG_SHKPL;
        else
            Flags &= ~FLAG_SHKPL;
    }

    inline void SetFragmented(bool en)
    {
        if (en)
            Flags |= FLAG_FRAGM;
        else
            Flags &= ~FLAG_FRAGM;
    }

    TSoundSource(TSndCarrier *parent)
    : PCarrier(parent)
    {}
};

struct TSndCarrier
{
    bool DebugRealtime = false; // Runtime-only F2 exception for the player's actor and projectiles.
    vec3d Position;
    vec3d Vector;
    std::vector<TSoundSource> Sounds;

    void Clear()
    {
        Position = vec3d();
        Vector = vec3d();
        Sounds.clear();
    }

    void Resize(size_t sz)
    {
        Clear();

        for(size_t i = 0; i < sz; i++)
            Sounds.emplace_back(this);
    }
};

class SFXEngine
{
public:
    int init();
    void deinit();

    void setMasterVolume(int);
    void setReverseStereo(bool);

    int getMasterVolume();


    void startSound(TSndCarrier *a1, size_t);
    void sub_424000(TSndCarrier *smpls, size_t);
    void StopCarrier(TSndCarrier *smpls);
    void StopSource(TSoundSource *snd);
    // Like StopCarrier, but a looping PAL/SHK source with fade_out > 0 keeps
    // playing for its fade-out first. Returns true while any source is releasing
    // (the owner must keep calling UpdateSoundCarrier for it).
    bool ReleaseCarrier(TSndCarrier *carr);
    void StopPlayingSounds();

    void ForceStopSource(TSndCarrier *smpls, size_t id)
    {
        if (id < smpls->Sounds.size())
            StopSource(&smpls->Sounds.at(id));
    }

    void SetMusicVolume(int vol);
    void SetMusicIgnoreCommandsFlag(bool flag);
    void SetMusicTrack(int trackID, int minDelay, int maxDelay);
    void StopMusicTrack(bool reset = true);
    void PlayMusicTrack();
    void SetTimeScale(float scale, bool forceAllTimeScaled = false);

    void UpdateSoundCarrier(TSndCarrier *smpls);
    const mat3x3 &sb_0x424c74(); //Update sounds and return shake matrix

    void sub_423EFC(int a1, const vec3d &a2, const vec3d &a3, const mat3x3 &a4);
    TSoundSource *SndGetTopShake();

protected:

    float audio_rnd();
    void audio_InsertSoundSource(TSoundSource *smpl);
    int sub_423B3C(TSoundSource *smpl, int a2, int *a3);
    void SoundCarrierProcessSounds(TSndCarrier *smpls, float a2);
    void audio_InsertPalFX(TSoundSource *smpl);
    void SoundCarrierProcessPFx(TSndCarrier *smpls, float a2);
    void InsertShakeFX(TSoundSource *smpl);
    void SoundCarrierProcessShake(TSndCarrier *smpls, float a2);
    void sb_0x424c74__sub0();
    void sb_0x424c74__sub1();
    void sb_0x424c74__sub2__sub1(TSoundSource *smpl);
    void sb_0x424c74__sub2__sub0(int id, TSoundSource *smpl);
    void sb_0x424c74__sub2();
    void sb_0x424c74__sub3();
    void sb_0x424c74__sub4();
    void UpdateMusic();

    static void sound_eos_clbk(void *_smpl);

private:
    SFXEngine() {}; // Private constructor for only one instance declared in this class

public:
    struct TSoundChannel
    {
        walsmpl *hSample = nullptr;
        TSoundSource *sndSouce = nullptr;

        TSoundChannel()
        {
            hSample = nullptr;
            sndSouce = nullptr;
        }
    };

    waldev *digDriver = nullptr;
    int audio_volume = 0;
    int audio_channels = 0;
    int audio_num_palfx = 0;
    int dword_546E14 = 0; // num_shakeFX
    std::array<TSoundChannel, AUDIO_CHANNELS> snd_channels;
    std::array<TSoundSource *, AUDIO_CHANNELS> soundSources = Common::ArrayInit<TSoundSource *, AUDIO_CHANNELS>(nullptr);
    std::array<TSoundSource *, 8> palFXs = Common::ArrayInit<TSoundSource *, 8>(nullptr);
    std::array<TSoundSource *, 4> ShakeFXs = Common::ArrayInit<TSoundSource *, 4>(nullptr);
    bool audio_rev_stereo = false;
    int dword_546F0C = 0;
    size_t currentTime = 0;
    float timeScale = 0.0f;
    bool forceAllTimeScaled = false;
    int dword_546F14 = 0;
    bool smartEffectFalloff = false;
    float smartFalloffScale = 0.0f;
    float mixLimiterGain = 1.0f;
    float mixVoiceDuckGain = 1.0f;
    int lastFrameMs = 16;
    float flt_546F18[64] = {};
    vec3d stru_547018;
    vec3d stru_547024;
    mat3x3 stru_547030;
    mat3x3 shakeMatrix;

    walmus *musPlayer = nullptr;
    bool musWait = false;
    bool musOn = false;
    size_t musWaitSTime = 0;
    size_t musWaitDelay = 0;
    int musMinDelay = 0;
    int musMaxDelay = 0;
    int musTrack = 0;

    WALStream *AudioStream = nullptr;

public:
    static SFXEngine SFXe;
};

#endif // ENGINE_MILES_H_INCLUDED
