// Sound engine (SFXEngine): carriers, volume/pitch handling, music and sound events.
#include "../fmtlib/printf.h"
#include "common/common.h"
#include "common/ini.h"
#include "common/log.h"
#include <cmath>
#include <cstdlib>
#include "sound.h"
#include "common/common.h"
#include "inivals.h"
#include "common/utils.h"
#include "../world/tools.h"
#include <algorithm>
#include <limits>


SFXEngine SFXEngine::SFXe;

int SFX_SampleFrameSize(ALenum format)
{
    switch (format)
    {
        case AL_FORMAT_MONO8:
            return 1;

        case AL_FORMAT_STEREO8:
        case AL_FORMAT_MONO16:
            return 2;

        case AL_FORMAT_STEREO16:
            return 4;

        default:
            return 1;
    }
}

static int SFX_SampleFrameCount(const TSampleData *sample)
{
    if ( !sample )
        return 0;

    return sample->bufsz / SFX_SampleFrameSize(sample->Format);
}

static float SFX_TemporalFactor(size_t startTime, size_t now,
                                double duration, int fadeIn, int fadeOut)
{
    const double elapsed = now >= startTime
                         ? (double)(now - startTime)
                         : 0.0;
    return World::ComputeTemporalEnvelope(elapsed, duration,
                                          fadeIn,
                                          duration > 0.0 ? fadeOut : 0);
}

static float SFX_EffectTemporalFactor(TSoundSource &sound, size_t now,
                                      int effectDuration,
                                      int fadeIn, int fadeOut)
{
    double duration = effectDuration;
    if ( sound.IsLoop() )
        duration = std::isfinite(sound.FadeDuration) && sound.FadeDuration > 0.0
                 ? sound.FadeDuration : 0.0;

    return SFX_TemporalFactor(sound.StartTime, now, duration, fadeIn, fadeOut);
}

// 1 -> 0 over fadeOut ms after the release started; <= 0 means the source is over.
static float SFX_ReleaseFactor(const TSoundSource &sound, size_t now, int fadeOut)
{
    const double elapsed = now >= sound.ReleaseTime ? (double)(now - sound.ReleaseTime) : 0.0;
    return (float)(1.0 - elapsed / (double)fadeOut);
}

// game.smart_falloff_scale: 0.1 to 10. Missing, malformed or out of range = 1.
static float SFX_ReadFalloffScale(Common::Ini::Key &key)
{
    const std::string value = key.Get<std::string>();

    try
    {
        size_t pos = 0;
        const double scale = std::stod(value, &pos);
        if ( value.find_first_not_of(" \t\r\n", pos) == std::string::npos &&
             std::isfinite(scale) && scale >= 0.1 && scale <= 10.0 )
            return (float)scale;
    }
    catch (...)
    {
    }

    if ( key.WasSet )
        ypa_log_out("Warning: invalid %s '%s', using 1\n",
                    key.Name.c_str(), value.c_str());
    return 1.0f;
}

void wrapper_setSampleVRP(void *, walsmpl *hSample, int rate, int volume, int pan)
{
    hSample->playback_rate(rate);
    hSample->volume(volume);
    hSample->pan(pan);
}

void wrapper_playSound(waldev *driver, walsmpl *hSample, void (*funceos)(void *), void *start, int len, int rate, ALenum format, int vol, int mastersnd, int pan, int loop_cnt, int pos)
{
    hSample->reset();
    hSample->EOS_callback(funceos);
    hSample->address(start, len, rate, format);
    hSample->setMasterVolume(mastersnd);
    hSample->volume(vol);
    hSample->pan(pan);
    hSample->loop_count(loop_cnt);
    hSample->play();

    if (pos > 0)
        hSample->position(pos);
}


int SFXEngine::init()
{
    deinit();
    audio_volume = 0;
    audio_channels = 0;
    audio_num_palfx = 0;
    dword_546E14 = 0;

    audio_rev_stereo = false;
    dword_546F0C = 0;
    currentTime = 0;
    timeScale = 1.0f;
    forceAllTimeScaled = false;
    dword_546F14 = 0;
    smartEffectFalloff = false;
    smartFalloffScale = 1.0f;
    mixLimiterGain = 1.0f;
    mixVoiceDuckGain = 1.0f;
    lastFrameMs = 16;

    for (int i = 0; i < 64; i++)
        flt_546F18[i] = 0.0;

    musPlayer = nullptr;
    musWait = false;
    musOn = false;
    musWaitSTime = 0;
    musWaitDelay = 0;
    musMinDelay = 0;
    musMaxDelay = 0;
    musTrack = 0;

    System::IniConf::ReadFromNucleusIni();

    audio_channels  = System::IniConf::AudioChannels.Get<int>();
    audio_volume    = System::IniConf::AudioVolume.Get<int>();
    audio_num_palfx = System::IniConf::AudioNumPalfx.Get<int>();
    audio_rev_stereo = System::IniConf::AudioRevStereo.Get<bool>();
    smartEffectFalloff = System::IniConf::GameSmartEffectFalloff.Get<bool>();
    smartFalloffScale = SFX_ReadFalloffScale(System::IniConf::GameSmartFalloffScale);

    if ( audio_volume > 127 )
        audio_volume = 127;

    if ( audio_channels < 1 )
        audio_channels = 1;

    if ( audio_channels > AUDIO_CHANNELS)
        audio_channels = AUDIO_CHANNELS;

    if ( audio_num_palfx > 8 )
        audio_num_palfx = 8;

    dword_546E14 = 4;
    dword_546F14 = 0;

    for (int i = 0; i < 64; i++)
        flt_546F18[i] = (float)(16383 - (rand() & 0x7FFF) ) / 16383.0;

    digDriver = new waldev(); //miles_init(audio_channels);

    if ( digDriver && digDriver->inited() )
    {
        // Reserve music and movie stream sources before SFX channels so a driver
        // source ceiling can never starve music or video playback.
        musPlayer = digDriver->createMusicPlayer();

        AudioStream = digDriver->CreateStream();

        for (int i = 0; i < audio_channels; i++)
        {
            snd_channels[i].hSample = digDriver->newSample(); //miles_allocSample(digDriver);

            if ( !snd_channels[i].hSample )
            {
                audio_channels = i;
                break;
            }

            snd_channels[i].hSample->setMasterVolume(audio_volume);
        }
    }
    else
    {
        audio_channels = 0;
        ypa_log_out("Couldn't initialize audio!\n");
    }

    return 1;
}

void SFXEngine::deinit()
{

    delete digDriver;
    digDriver = nullptr;
    musPlayer = nullptr;
    AudioStream = nullptr;
    audio_channels = 0;
    snd_channels.fill({});
    soundSources.fill(nullptr);
    palFXs.fill(nullptr);
    ShakeFXs.fill(nullptr);
}

void SFXEngine::setMasterVolume(int vol)
{
    audio_volume = vol;

    for (int i = 0; i < audio_channels; i++)
        snd_channels[i].hSample->setMasterVolume(audio_volume);

}

void SFXEngine::SetTimeScale(float scale, bool forceAll)
{
    if ( !isfinite(scale) || scale < 0.0f )
        scale = 1.0f;

    if ( scale > 0.0f )
        scale = std::max(0.05f, std::min(scale, 2.0f));

    const bool frozen = scale == 0.0f;
    const bool changed = fabs(timeScale - scale) >= 0.0001f ||
                         forceAllTimeScaled != forceAll;

    timeScale = scale;
    forceAllTimeScaled = forceAll;

    if ( !changed )
        return;

    // A true global freeze pauses the OpenAL sources themselves. Merely
    // clamping pitch cannot represent zero time and allowed sound playback to
    // leak through F6. Existing stopped sources are unaffected.
    for (int i = 0; i < audio_channels; i++)
    {
        if ( snd_channels[i].hSample )
            snd_channels[i].hSample->pause(frozen);
    }

    if ( musPlayer )
    {
        musPlayer->pause(frozen);
        if ( !frozen )
            musPlayer->playback_scale(timeScale);
    }
}


void SFXEngine::setReverseStereo(bool rev)
{
    audio_rev_stereo = rev;
}

int SFXEngine::getMasterVolume()
{
    return audio_volume;
}



void TSoundSource::ConfigurePitchRange(int minPitch, int maxPitch)
{
    if ( maxPitch < minPitch )
        std::swap(minPitch, maxPitch);

    PitchMin = minPitch;
    PitchMax = maxPitch;
    PitchBase = minPitch;
    Pitch = minPitch;
    PitchConfigured = true;
}

void TSoundSource::CopyConfig(const TSoundSource &source)
{
    FadeIn = source.FadeIn;
    FadeOut = source.FadeOut;
    Pitch = source.Pitch;
    PitchBase = source.PitchBase;
    PitchMin = source.PitchMin;
    PitchMax = source.PitchMax;
    PitchConfigured = source.PitchConfigured;
}

static int SFX_RandomPitchInRange(int minPitch, int maxPitch)
{
    if ( maxPitch < minPitch )
        std::swap(minPitch, maxPitch);

    if ( minPitch == maxPitch )
        return minPitch;

    const double randomPart = (double)rand() / ((double)RAND_MAX + 1.0);
    const int64_t span = (int64_t)maxPitch - (int64_t)minPitch + 1LL;
    const int64_t offset = (int64_t)(randomPart * (double)span);
    return (int)((int64_t)minPitch + offset);
}

void SFXEngine::startSound(TSndCarrier *smpls, size_t id)
{
    if (id >= smpls->Sounds.size())
        return;

    TSoundSource *result = &smpls->Sounds.at(id);

    if ( result->PitchConfigured )
    {
        result->PitchBase = SFX_RandomPitchInRange(result->PitchMin, result->PitchMax);
        result->Pitch = result->PitchBase;
    }

    result->StartTime = currentTime;
    result->Releasing = false;

    if ( result->IsFragmented() || result->PSample )
    {
        result->CurrentFrag = 0;
        result->SetEnabled(true);
        result->SetPlay(false);
    }
    if ( result->IsPFx() )
    {
        result->SetPFxEnable(true);
        result->SetPFxPlay(false);
        result->PFxMag = result->PPFx->mag0;
    }
    if ( result->IsShk() )
    {
        result->SetShkEnable(true);
        result->SetShkPlay(false);
        result->ShkMag = result->PShkFx->mag0;
    }
}

void SFXEngine::sub_424000(TSndCarrier *smpls, size_t id)
{
    if (id >= smpls->Sounds.size())
        return;

    smpls->Sounds[id].SetShkEnable(false);
    smpls->Sounds[id].SetPFxEnable(false);
    smpls->Sounds[id].SetEnabled(false);
}




void SFXEngine::SetMusicIgnoreCommandsFlag(bool flag)
{
    if (!flag)
        musTrack = 0;

    musOn = flag;
}

void SFXEngine::SetMusicVolume(int vol)
{
    if (digDriver && musPlayer && musOn)
    {
        musPlayer->volume(vol);
    }
}

void SFXEngine::StopMusicTrack(bool reset)
{
    if (digDriver && musPlayer && musOn)
    {
        musPlayer->stop();
        if (reset)
            musTrack = 0;
    }
}

void SFXEngine::PlayMusicTrack()
{
    if (digDriver && musPlayer && musOn  && musTrack > 0)
    {
        musPlayer->play();
        if ( timeScale == 0.0f )
            musPlayer->pause(true);
    }
}

void SFXEngine::SetMusicTrack(int trackID, int minDelay, int maxDelay)
{
    if (digDriver && musPlayer && musOn && trackID > 0)
    {
        if ( musPlayer->open( uaDataFirstResolvedReadPath(fmt::sprintf("music/%d.ogg", trackID)) ) )
        {
            musTrack = trackID;
            musMinDelay = minDelay;
            musMaxDelay = maxDelay;
        }
        else
            musTrack = 0;
    }
}

// Shutoff samples set
void SFXEngine::StopCarrier(TSndCarrier *carr)
{
    for (int i = 0; i < audio_channels; i++)
    {
        if ( digDriver )
        {
            if (snd_channels[i].sndSouce && snd_channels[i].sndSouce->PCarrier == carr )
            {
                snd_channels[i].sndSouce->SetPlay(false);
                snd_channels[i].sndSouce->SetEnabled(false);

                snd_channels[i].hSample->stop();

                snd_channels[i].sndSouce = nullptr;
            }

            if (soundSources[i] && soundSources[i]->PCarrier == carr )
            {
                soundSources[i]->SetPlay(false);
                soundSources[i]->SetEnabled(false);
                soundSources[i] = nullptr;
            }
        }
    }

    for (int i = 0; i < audio_num_palfx; i++)
    {
        if ( palFXs[i] && palFXs[i]->PCarrier == carr )
        {
            palFXs[i]->SetPFxEnable(false);
            palFXs[i]->SetPFxPlay(false);
            palFXs[i] = nullptr;
        }
    }

    for (int i = 0; i < dword_546E14; i++)
    {
        if ( ShakeFXs[i] && ShakeFXs[i]->PCarrier == carr )
        {
            ShakeFXs[i]->SetShkEnable(false);
            ShakeFXs[i]->SetShkPlay(false);
            ShakeFXs[i] = nullptr;
        }
    }

    for (TSoundSource &snd : carr->Sounds)
    {
        snd.SetShkEnable(false);
        snd.SetPFxEnable(false);
        snd.SetEnabled(false);
    }
}

bool SFXEngine::ReleaseCarrier(TSndCarrier *carr)
{
    bool releasing = false;

    for (TSoundSource &snd : carr->Sounds)
    {
        const bool fadePfx = snd.IsPFxEnabled() && snd.PPFx && snd.PPFx->fade_out > 0;
        const bool fadeShk = snd.IsShkEnabled() && snd.PShkFx && snd.PShkFx->fade_out > 0;

        if ( snd.IsLoop() && !snd.IsEnabled() && (fadePfx || fadeShk) )
        {
            if ( !snd.Releasing )
            {
                snd.Releasing = true;
                snd.ReleaseTime = currentTime;
            }
            releasing = true;
        }
        else if ( snd.IsEnabled() || snd.IsPFxEnabled() || snd.IsShkEnabled() )
            StopSource(&snd);
    }

    return releasing;
}

void SFXEngine::StopSource(TSoundSource *snd)
{
    for (int i = 0; i < audio_channels; i++)
    {
        if ( digDriver )
        {
            if (snd_channels[i].sndSouce == snd )
            {
                snd_channels[i].sndSouce->SetPlay(false);
                snd_channels[i].sndSouce->SetEnabled(false);

                snd_channels[i].hSample->stop();

                snd_channels[i].sndSouce = nullptr;
            }

            if (soundSources[i] == snd )
            {
                soundSources[i]->SetPlay(false);
                soundSources[i]->SetEnabled(false);
                soundSources[i] = nullptr;
            }
        }
    }

    for (int i = 0; i < audio_num_palfx; i++)
    {
        if ( palFXs[i] == snd )
        {
            palFXs[i]->SetPFxEnable(false);
            palFXs[i]->SetPFxPlay(false);
            palFXs[i] = nullptr;
        }
    }

    for (int i = 0; i < dword_546E14; i++)
    {
        if ( ShakeFXs[i] == snd )
        {
            ShakeFXs[i]->SetShkEnable(false);
            ShakeFXs[i]->SetShkPlay(false);
            ShakeFXs[i] = nullptr;
        }
    }
}

float SFXEngine::audio_rnd()
{
    float tmp = flt_546F18[dword_546F14];

    dword_546F14++;

    if ( dword_546F14 >= 64 )
        dword_546F14 = 0;

    return tmp;
}

void SFXEngine::audio_InsertSoundSource(TSoundSource *smpl)
{
    int min_i = -1;
    int v3 = 1000000;

    if ( digDriver && digDriver->inited() )
    {
        for (int i = 0; i < audio_channels; i++)
        {
            if ( soundSources[i] )
            {
                if ( soundSources[i]->Priority < v3 )
                {
                    min_i = i;
                    v3 = soundSources[i]->Priority;
                }
            }
            else
            {
                min_i = i;
                v3 = 0;
                i = audio_channels;
            }
        }

        if ( min_i == -1 )
            ypa_log_out("-> audio_InsertSoundSource(): <min_i> not initialized.\n");

        if ( min_i != -1 && v3 < smpl->Priority )
            soundSources[min_i] = smpl;
    }
}

int SFXEngine::sub_423B3C(TSoundSource *smpl, int a2, int *a3)
{
    int i = 0;

    for (TSampleParams &pr : *(smpl->PFragments))
    {
        if ( !pr.Loop )
            break;

        int v9 = pr.SampleRate + pr.Sample->SampleRate + smpl->Pitch;

        if ( v9 <= 0 )
            v9 = 1;

        int frameCount = pr.rlSmplCnt / SFX_SampleFrameSize(pr.Sample->Format);
        int v10 = (pr.Loop * frameCount / 1024) / v9;

        if ( a2 < v10 )
            break;

        a2 -= v10;

        i++;
    }

    if ( a3 )
        *a3 = a2;

    return i;
}

void SFXEngine::SoundCarrierProcessSounds(TSndCarrier *smpls, float distance)
{
    for (TSoundSource &snd : smpls->Sounds)
    {
        if ( snd.PSample || snd.IsFragmented() )
        {
            float zoneFactor = 1.0f;
            if ( snd.ZoneRadius > 0.0f )
            {
                zoneFactor = World::ComputeSpatialFalloff(distance, snd.ZoneRadius);
                if ( zoneFactor <= 0.0f )
                    continue;
            }
            else if ( !smartEffectFalloff && distance >= 6000.0f )
                continue;

            size_t fragId = 0;

            if ( snd.IsEnabled() )
            {
                int v6 = currentTime - snd.StartTime;

                if ( snd.IsFragmented() )
                {
                    if ( snd.IsPlay() )
                        fragId = snd.CurrentFrag;
                    else
                        fragId = sub_423B3C(&snd, currentTime - snd.StartTime, nullptr);
                }

                bool ok = true;

                if ( !snd.IsLoop() && !snd.IsPlay() && v6 > 0 )
                {
                    if ( snd.IsFragmented() )
                    {
                        if ( fragId >= snd.PFragments->size() )
                        {
                            snd.SetEnabled(false);
                            ok = false;
                        }
                    }
                    else if ( (v6 * (snd.Pitch + snd.PSample->SampleRate) / 1024) > SFX_SampleFrameCount(snd.PSample) )
                    {
                        snd.SetEnabled(false);
                        ok = false;
                    }
                }

                if (ok)
                {
                    snd.ResultVol = snd.Volume;

                    if ( snd.IsFragmented() )
                        snd.ResultVol += snd.PFragments->at(fragId).Vol;

                    if ( snd.ZoneRadius > 0.0f )
                    {
                        snd.ResultVol = (int16_t)floorf((float)snd.ResultVol *
                                                       zoneFactor + 0.5f);
                    }
                    else if ( smartEffectFalloff )
                    {
                        if ( snd.IsLoop() )
                            snd.ResultVol = (int16_t)World::ClampSmartLoopSoundVolume(snd.ResultVol);

                        const float smartFactor = World::ComputeSmartSoundFalloff(
                            distance, (float)snd.ResultVol, smartFalloffScale);
                        if ( smartFactor <= 0.0f )
                            continue;
                        snd.ResultVol = (int16_t)floorf((float)snd.ResultVol *
                                                       smartFactor + 0.5f);
                    }
                    else
                    {
                        const float legacyDistance = distance / 200.0f;
                        if ( legacyDistance >= 1.0f )
                            snd.ResultVol /= legacyDistance;
                    }

                    // snd_<event>_fade_inout: volume envelope. A one-shot sample
                    // fades out over its real length; loops need FadeDuration.
                    if ( snd.FadeIn > 0 || snd.FadeOut > 0 )
                    {
                        int duration = 0;
                        const int playRate = snd.Pitch + (snd.PSample ? snd.PSample->SampleRate : 0);
                        if ( !snd.IsLoop() && !snd.IsFragmented() && snd.PSample && playRate > 0 )
                            duration = (int)((int64_t)SFX_SampleFrameCount(snd.PSample) * 1024 / playRate);

                        snd.ResultVol = (int16_t)floorf((float)snd.ResultVol *
                            SFX_EffectTemporalFactor(snd, currentTime, duration,
                                                     snd.FadeIn, snd.FadeOut) + 0.5f);
                    }

                    const int16_t minAudibleVol = smartEffectFalloff
                        ? (snd.IsLoop() ? 2 : 0) : 4;
                    if ( snd.ResultVol > minAudibleVol )
                    {
                        snd.Priority = snd.ResultVol + snd.PriorityBias;
                        if ( snd.Priority < 1 )
                            snd.Priority = 1;

                        audio_InsertSoundSource(&snd);
                    }
                }

            }
        }
    }
}


void SFXEngine::audio_InsertPalFX(TSoundSource *smpl)
{
    int min_i = -1;
    float a1 = 1000000.0f;

    for (int i = 0; i < audio_num_palfx; i++)
    {
        if ( palFXs[i] )
        {
            if ( palFXs[i]->PFxMag < a1 )
            {
                a1 = palFXs[i]->PFxMag;
                min_i = i;
            }
        }
        else
        {
            min_i = i;
            a1 = 0.0f;
            i = audio_num_palfx;
        }
    }

    if ( min_i == -1 )
        ypa_log_out("-> audio_InsertPalFX(): <min_i> not initialized.\n");

    if ( min_i != -1 && a1 < smpl->PFxMag )
        palFXs[min_i] = smpl;
}

void SFXEngine::SoundCarrierProcessPFx(TSndCarrier *smpls, float distance)
{
    for (TSoundSource &snd : smpls->Sounds)
    {
        if ( snd.IsPFx() )
        {
            if ( !smartEffectFalloff && distance >= 2400.0f )
                continue;

            if ( snd.IsPFxEnabled() )
            {
                if ( !snd.IsLoop() && (size_t)(snd.StartTime + snd.PPFx->time) < currentTime )
                    snd.SetPFxEnable(false);
            }

            if ( snd.IsPFxEnabled() )
            {
                if ( snd.IsLoop() )
                    snd.PFxMag = snd.PPFx->mag0;
                else
                    snd.PFxMag = (snd.PPFx->mag1 - snd.PPFx->mag0) * ((float)(currentTime - snd.StartTime) / (float)snd.PPFx->time) + snd.PPFx->mag0;

                if ( smartEffectFalloff )
                {
                    const float power = snd.IsLoop()
                        ? std::fabs(snd.PPFx->mag0)
                        : std::max(std::fabs(snd.PPFx->mag0), std::fabs(snd.PPFx->mag1));
                    const float smartFactor = World::ComputeSmartPalFalloff(distance, power, smartFalloffScale);
                    if ( smartFactor <= 0.0f )
                        continue;
                    snd.PFxMag *= smartFactor;
                }
                else
                {
                    const float legacyDistance = distance / 300.0f;
                    if ( legacyDistance >= 1.0f )
                        snd.PFxMag /= legacyDistance;
                }

                if ( snd.PPFx->fade_in > 0 || snd.PPFx->fade_out > 0 )
                    snd.PFxMag *= SFX_EffectTemporalFactor(
                        snd, currentTime, snd.PPFx->time,
                        snd.PPFx->fade_in, snd.PPFx->fade_out);

                if ( snd.Releasing )
                {
                    const float release = SFX_ReleaseFactor(snd, currentTime, snd.PPFx->fade_out);
                    if ( release <= 0.0f )
                    {
                        snd.Releasing = false;
                        snd.SetPFxEnable(false);
                        continue;
                    }
                    snd.PFxMag *= release;
                }

                audio_InsertPalFX(&snd);
            }
        }
    }
}

void SFXEngine::InsertShakeFX(TSoundSource *smpl)
{
    int min_i = -1;
    float var_1C = 1000.0f;

    for (int i = 0; i < dword_546E14; i++)
    {
        TSoundSource *v5 = ShakeFXs[i];

        if ( v5 )
        {
            if ( var_1C > v5->ShkMag )
            {
                var_1C = v5->ShkMag;
                min_i = i;
            }
        }
        else
        {
            min_i = i;
            var_1C = 0.0f;
            i = dword_546E14;
        }
    }

    if ( min_i == -1 )
        ypa_log_out("-> audio_InsertShakeFX(): <min_i> not initialized.\n");

    if ( min_i != -1 && var_1C < smpl->ShkMag )
        ShakeFXs[min_i] = smpl;
}

void SFXEngine::SoundCarrierProcessShake(TSndCarrier *smpls, float distance)
{
    for (TSoundSource &snd : smpls->Sounds)
    {
        if ( snd.IsShk() )
        {
            if ( !smartEffectFalloff && distance >= 2400.0f )
                continue;

            if ( snd.IsShkEnabled() )
            {
                if ( !snd.IsLoop() && (size_t)(snd.StartTime + snd.PShkFx->time) < currentTime )
                    snd.SetShkEnable(false);
            }

            if ( snd.IsShkEnabled() )
            {
                if ( snd.IsLoop() )
                    snd.ShkMag = snd.PShkFx->mag0;
                else
                    snd.ShkMag = (snd.PShkFx->mag1 - snd.PShkFx->mag0) * ((float)(currentTime - snd.StartTime) / (float)snd.PShkFx->time) + snd.PShkFx->mag0;

                if ( smartEffectFalloff )
                {
                    const float power = snd.IsLoop()
                        ? std::fabs(snd.PShkFx->mag0)
                        : std::max(std::fabs(snd.PShkFx->mag0), std::fabs(snd.PShkFx->mag1));
                    const float smartFactor = World::ComputeSmartShakeFalloff(
                        distance, power,
                        smartFalloffScale * World::ComputeSmartShakeMuteScale(snd.PShkFx->mute));
                    if ( smartFactor <= 0.0f )
                        continue;
                    snd.ShkMag *= smartFactor;
                }
                else
                {
                    float legacyDistance = distance * snd.PShkFx->mute;
                    if ( legacyDistance >= 1.0f )
                        snd.ShkMag /= legacyDistance;
                }

                if ( snd.PShkFx->fade_in > 0 || snd.PShkFx->fade_out > 0 )
                    snd.ShkMag *= SFX_EffectTemporalFactor(
                        snd, currentTime, snd.PShkFx->time,
                        snd.PShkFx->fade_in, snd.PShkFx->fade_out);

                if ( snd.Releasing )
                {
                    const float release = SFX_ReleaseFactor(snd, currentTime, snd.PShkFx->fade_out);
                    if ( release <= 0.0f )
                    {
                        snd.Releasing = false;
                        snd.SetShkEnable(false);
                        continue;
                    }
                    snd.ShkMag *= release;
                }

                InsertShakeFX(&snd);
            }
        }
    }
}

// Insert new sound
void SFXEngine::UpdateSoundCarrier(TSndCarrier *smpls)
{
    float distance = (smpls->Position - stru_547018).length();

    if ( digDriver && digDriver->inited() )
        SoundCarrierProcessSounds(smpls, distance);

    if ( audio_num_palfx )
        SoundCarrierProcessPFx(smpls, distance);

    SoundCarrierProcessShake(smpls, distance);
}

void SFXEngine::sb_0x424c74__sub0()
{
    //Free ended channels
    for (int i = 0; i < audio_channels; i++)
    {
        TSoundSource *v2 = snd_channels[i].sndSouce;

        if ( v2 )
        {
            int v3 = 1;

            for (int j = 0; j < audio_channels; j++)
            {
                if ( v2 == soundSources[j] )
                {
                    v3 = 0;
                    break;
                }
            }

            if ( v3 )
            {
                v2->SetPlay(false);

                snd_channels[i].sndSouce = nullptr;

                snd_channels[i].hSample->stop();
            }
        }
    }
}

void SFXEngine::sb_0x424c74__sub1()
{
    //Find free snd_channel
    int v1 = 0;

    for (int i = 0; i < audio_channels; i++)
    {
        TSoundSource *v3 = soundSources[i];

        if ( v3 && !v3->IsPlay() )
        {
            while ( v1 < audio_channels )
            {
                if ( !snd_channels[v1].sndSouce )
                {
                    snd_channels[v1].sndSouce = v3;
                    break;
                }
                else
                {
                    v1++;
                }
            }

            if ( v1 == audio_channels )
                break;
        }
    }
}

void SFXEngine::sb_0x424c74__sub2__sub1(TSoundSource *smpl)
{
    TSndCarrier *v2 = smpl->PCarrier;

    vec3d v3 = stru_547018 - v2->Position;
    float v27 = v3.length();

    vec3d v8 = v2->Vector - stru_547024;
    float v20 = v8.length();

    float v21 = v27  *  v20;
    float v19 = 0.0;

    if ( v21 > 0.0 )
        v19 = v3.dot( v8 ) / v21;

    int v14;

    int baseRate;

    if ( smpl->IsFragmented() )
    {
        baseRate = smpl->PFragments->at(smpl->CurrentFrag).Sample->SampleRate;
        v14 = smpl->PFragments->at(smpl->CurrentFrag).SampleRate + baseRate + smpl->Pitch;
    }
    else
    {
        baseRate = smpl->PSample->SampleRate;
        v14 = smpl->Pitch + baseRate;
    }

    // Global gameplay time dilation changes normal playback rates. Selected
    // one-shot UI/voice sources may opt out without changing the rest of the
    // audio mix or the global gameplay time domain.
    const bool debugRealtime=smpl->PCarrier&&smpl->PCarrier->DebugRealtime&&timeScale>0.0f&&timeScale<1.0f;
    const float sourceTimeScale = debugRealtime||(smpl->IgnoreTimeScale && !forceAllTimeScaled) ? 1.0f : timeScale;
    v14 = (int)floor((double)v14 * (double)sourceTimeScale + 0.5);

    if ( v14 < 2000 )
        v14 = 2000;
    else
    {
        const int maxRate = (baseRate > 44100 || smpl->AllowExtendedRate ||
                             (forceAllTimeScaled && timeScale > 1.0f)) ? 192000 : 44100;

        if ( v14 > maxRate )
            v14 = maxRate;
    }

    float v31 = stru_547030.AxisX().dot( v3 );

    smpl->ResultRate = v14 + v14 * (int)(v19 * v20) / 400;

    float v32;

    if ( v27 <= 0.0 )
    {
        v32 = 0.0;
    }
    else if ( audio_rev_stereo )
    {
        v32 = v31 / v27;
    }
    else
    {
        v32 = v31 / -v27;
    }

    smpl->ResultPan = (v32 * 64.0 + 64.0);

    if ( smpl->ResultVol < 0 )
        smpl->ResultVol = 0;
    else if ( smpl->ResultVol > 127 )
        smpl->ResultVol = 127;

    if ( smpl->ResultPan < 0 )
        smpl->ResultPan = 0;
    else if ( smpl->ResultPan > 127 )
        smpl->ResultPan = 127;

    if ( v14 / 2 <= smpl->ResultRate )
    {
        if ( smpl->ResultRate > v14 * 2)
            smpl->ResultRate = v14 * 2;
    }
    else
    {
        smpl->ResultRate = v14 / 2;
    }
}

void SFXEngine::sound_eos_clbk(void *_smpl)
{
    walsmpl *smpl = static_cast<walsmpl *>(_smpl);

    int v2 = 0;
    TSoundSource *v3 = nullptr;

    for (int i = 0; i < SFXe.audio_channels; i++)
    {
        if ( smpl == SFXe.snd_channels[i].hSample )
        {
            v2 = i;
            v3 = SFXe.snd_channels[i].sndSouce;
            break;
        }
    }

    if ( v3 )
    {
        if ( v3->IsEnabled() )
        {
            if ( v3->IsFragmented() )
            {
                v3->CurrentFrag++;

                if ( v3->CurrentFrag >= v3->PFragments->size() )
                {
                    if ( v3->IsLoop() )
                        v3->CurrentFrag = 0;
                    else
                        v3->SetEnabled(false);
                }

                if ( v3->IsEnabled() )
                {
                    for (int i = 0; i < SFXe.audio_channels; i++)
                    {
                        if ( !SFXe.snd_channels[i].sndSouce )
                        {
                            smpl = SFXe.snd_channels[i].hSample;
                            SFXe.snd_channels[v2].sndSouce = nullptr;
                            SFXe.snd_channels[i].sndSouce = v3;
                        }
                    }

                    TSampleParams *v10 = &v3->PFragments->at( v3->CurrentFrag );

                    wrapper_playSound(
                        SFXe.digDriver,
                        smpl,
                        sound_eos_clbk,
                        static_cast<char *>(v10->Sample->Data) + v10->rlOffset,
                        v10->rlSmplCnt,
                        v3->ResultRate,
                        v10->Sample->Format,
                        v3->ResultVol,
                        SFXe.audio_volume,
                        v3->ResultPan,
                        v10->Loop,
                        0);
                    if ( SFXe.timeScale == 0.0f )
                        smpl->pause(true);
                }
            }
            else
            {
                v3->SetEnabled(false);
            }
        }
    }
}


void SFXEngine::sb_0x424c74__sub2__sub0(int id, TSoundSource *smpl)
{
    walsmpl *v3 = snd_channels[id].hSample;

    smpl->SetPlay(true);

    if ( smpl->IsFragmented() )
    {
        int v4 = currentTime - smpl->StartTime;
        int v8;

        if ( v4 <= 0 )
        {
            smpl->CurrentFrag = 0;
            v8 = 0;
        }
        else
        {
            int a3;
            size_t v7 = sub_423B3C(smpl, v4, &a3);

            if ( v7 == smpl->PFragments->size() )
                v7 = smpl->PFragments->size() - 1;

            TSampleParams *frag = &smpl->PFragments->at(v7);
            v8 = (((smpl->ResultRate * a3) / 1024) * SFX_SampleFrameSize(frag->Sample->Format)) % frag->rlSmplCnt;
            smpl->CurrentFrag = v7;
        }

        TSampleParams *v9 = &smpl->PFragments->at(smpl->CurrentFrag);

        wrapper_playSound(
            digDriver,
            v3,
            sound_eos_clbk,
            static_cast<char *>(v9->Sample->Data) + v9->rlOffset,
            v9->rlSmplCnt,
            smpl->ResultRate,
            v9->Sample->Format,
            smpl->ResultVol,
            audio_volume,
            smpl->ResultPan,
            v9->Loop,
            v8);
    }
    else
    {
        wrapper_playSound(
            digDriver,
            v3,
            sound_eos_clbk,
            smpl->PSample->Data,
            smpl->PSample->bufsz,
            smpl->ResultRate,
            smpl->PSample->Format,
            smpl->ResultVol,
            audio_volume,
            smpl->ResultPan,
            (smpl->IsLoop() ? 0 : 1),
            (((smpl->PSample->SampleRate + smpl->Pitch) * (int)(currentTime - smpl->StartTime) >> 10) * SFX_SampleFrameSize(smpl->PSample->Format)) % smpl->PSample->bufsz);
    }

    if ( timeScale == 0.0f )
        v3->pause(true);
}

void SFXEngine::sb_0x424c74__sub2()
{
    const auto isPriorityVoice = [](const TSoundSource *src) -> bool
    {
        return src && src->PriorityBias >= 512 && src->PriorityBias < 4096;
    };

    float linearSum = 0.0f;
    float squareSum = 0.0f;
    bool voiceActive = false;

    for (int i = 0; i < audio_channels; i++)
    {
        TSoundSource *v2 = snd_channels[i].sndSouce;

        if ( v2 )
        {
            if ( v2->PSample || v2->IsFragmented() )
            {
                sb_0x424c74__sub2__sub1(snd_channels[i].sndSouce);

                if ( isPriorityVoice(v2) )
                {
                    if ( v2->ResultVol > 0 )
                        voiceActive = true;
                }
                else if ( v2->ResultVol > 0 )
                {
                    const float g = (float)v2->ResultVol / 127.0f;
                    linearSum += g;
                    squareSum += g * g;
                }
            }
            else
            {
                ypa_log_out("AUDIO ENGINE ERROR #1!\n");
            }
        }
    }

    const float dtSec = lastFrameMs > 0 ? (float)lastFrameMs / 1000.0f : 0.016f;
    const float targetLimiter = World::ComputeSmartMixLimiterGain(linearSum, squareSum);
    const float targetDuck = voiceActive ? 0.8f : 1.0f;
    mixLimiterGain = World::SmoothMixGain(mixLimiterGain, targetLimiter, dtSec, 0.025f, 0.300f);
    mixVoiceDuckGain = World::SmoothMixGain(mixVoiceDuckGain, targetDuck, dtSec, 0.035f, 0.350f);

    for (int i = 0; i < audio_channels; i++)
    {
        TSoundSource *v2 = snd_channels[i].sndSouce;
        walsmpl *v3 = snd_channels[i].hSample;

        if ( v2 && (v2->PSample || v2->IsFragmented()) )
        {
            if ( !isPriorityVoice(v2) && v2->ResultVol > 0 )
            {
                // Looping engines/ambient yield slightly more headroom so impacts punch through.
                const float loopScale = v2->IsLoop() ? std::pow(mixLimiterGain, 1.15f) : mixLimiterGain;
                const float finalGain = mixVoiceDuckGain * loopScale;
                const int16_t scaled = (int16_t)floorf((float)v2->ResultVol * finalGain + 0.5f);
                v2->ResultVol = scaled < 1 ? 1 : scaled;
            }

            if ( v2->IsPlay() )
                wrapper_setSampleVRP(digDriver, v3, v2->ResultRate, v2->ResultVol, v2->ResultPan);
            else
                sb_0x424c74__sub2__sub0(i, v2);
        }
    }
}

void SFXEngine::sb_0x424c74__sub3()
{
    float pwr = 1.0;
    std::vector<GFX::ColorFx> fxes;

    int i = 0;
    for (i = 0; i < audio_num_palfx; i++)
    {
        TSoundSource *v3 = palFXs[i];

        if ( !v3 )
            break;

        float magpwr = v3->PFxMag * GFX::Engine.GetColorEffectPower(v3->PPFx->slot);

        pwr -= magpwr;

        fxes.emplace_back(v3->PPFx->slot, magpwr);
    }

    if ( i )
    {
        dword_546F0C = 0;
    }
    else
    {
        if ( dword_546F0C )
            return;

        dword_546F0C = 1;
    }

    if ( pwr > 0.0 )
        fxes.emplace_back(0, pwr);

    GFX::Engine.SetColorEffectsPowers(fxes);
}

void SFXEngine::sb_0x424c74__sub4()
{
    vec3d tmp(0.0, 0.0, 0.0);

    int i = 0;

    for (i = 0; i < dword_546E14 && ShakeFXs[i]; i++)
    {
        TSoundSource *v2 = ShakeFXs[i];

        tmp.x += audio_rnd() * v2->ShkMag * v2->PShkFx->pos.x;
        tmp.y += audio_rnd() * v2->ShkMag * v2->PShkFx->pos.y;
        tmp.z += audio_rnd() * v2->ShkMag * v2->PShkFx->pos.z;
    }

    if ( i > 0 )
        shakeMatrix = mat3x3::Euler_ZXY(tmp);
    else
        shakeMatrix = mat3x3::Ident();
}

void SFXEngine::UpdateMusic()
{
    if (musPlayer && musOn)
    {
        if (musWait)
        {
            if (musWaitSTime + musWaitDelay <= currentTime)
            {
                musWait = false;
                musPlayer->stop();
                musPlayer->play();
                if ( timeScale == 0.0f )
                    musPlayer->pause(true);
            }
        }
        else
        {
            if( musPlayer->isStopped() )
            {
                if( musTrack ) // if audio track was setted - replay it, but do some delay
                {
                    musWait = true;
                    musWaitSTime = currentTime;
                    musWaitDelay = musMinDelay + (musMaxDelay - musMinDelay) * (currentTime % 30) / 30;
                }
            }
        }
    }
}


const mat3x3 &SFXEngine::sb_0x424c74()
{
    if ( digDriver && digDriver->inited() )
    {
        sb_0x424c74__sub0();
        sb_0x424c74__sub1();
        sb_0x424c74__sub2();
    }

    if ( audio_num_palfx )
        sb_0x424c74__sub3();

    sb_0x424c74__sub4();

    UpdateMusic();

    return shakeMatrix;
}

void SFXEngine::sub_423EFC(int a1, const vec3d &a2, const vec3d &a3, const mat3x3 &a4)
{
    // a1 is already the canonical master-game-clock delta. Do not apply a
    // second scale here: sound lifetimes, shake and palette FX must advance in
    // exactly the same time domain as physics/rendering.
    currentTime += (size_t)std::max(a1, 0);
    lastFrameMs = std::max(a1, 0);

    stru_547018 = a2;
    stru_547024 = a3;
    stru_547030 = a4;

    soundSources.fill(nullptr);
    palFXs.fill(nullptr);
    ShakeFXs.fill(nullptr);
}

void SFXEngine::StopPlayingSounds()
{
    mixLimiterGain = 1.0f;
    mixVoiceDuckGain = 1.0f;

    if ( digDriver )
    {
        for (int i = 0; i < audio_channels; i++)
        {

            if (snd_channels[i].sndSouce )
            {
                snd_channels[i].sndSouce->SetPlay(false);
                snd_channels[i].sndSouce->SetEnabled(false);

                snd_channels[i].hSample->stop();

                snd_channels[i].sndSouce = nullptr;
            }
        }
    }

    for (int i = 0; i < audio_channels; i++)
    {
        if (soundSources[i] )
        {
            soundSources[i]->SetPlay(false);
            soundSources[i]->SetEnabled(false);
            soundSources[i] = nullptr;
        }
    }

    for (int i = 0; i < audio_num_palfx; i++)
    {
        if ( palFXs[i] )
        {
            palFXs[i]->SetPFxEnable(false);
            palFXs[i]->SetPFxPlay(false);
            palFXs[i] = nullptr;
        }
    }

    for (int i = 0; i < dword_546E14; i++)
    {
        if ( ShakeFXs[i] )
        {
            ShakeFXs[i]->SetShkEnable(false);
            ShakeFXs[i]->SetShkPlay(false);
            ShakeFXs[i] = nullptr;
        }
    }
}

TSoundSource *SFXEngine::SndGetTopShake()
{
    return ShakeFXs[0];
}
