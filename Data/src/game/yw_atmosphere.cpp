#include "common/includes.h"
#include "game/yw.h"
#include "game/yw_internal.h"
#include "common/env.h"

bool NC_STACK_ypaworld::FindFXProfile(int32_t id, World::TAtmosphericFXProfile &outProfile, bool field) const
{
    outProfile = World::TAtmosphericFXProfile();

    const auto &profiles = field ? _fieldProfiles : _atmosphericProfiles;
    const auto it = profiles.find(id);
    if ( it == profiles.end() )
    {
        ypa_log_out("WARNING: FX profile %d is not defined in the scripts.\n", id);
        return false;
    }

    outProfile = it->second;
    return true;
}

bool NC_STACK_ypaworld::LoadAtmosphericFXProfile(const TLevelDescription &mapp)
{
    ClearAtmosphericFXRuntime();
    StopAtmosphericFXLoopSound();
    _atmosphericFXProfile = World::TAtmosphericFXProfile();

    if ( mapp.AtmosphericEffectId < 0 )
        return false;

    World::TAtmosphericFXProfile parsedProfile;
    if ( !FindFXProfile(mapp.AtmosphericEffectId, parsedProfile) )
    {
        ypa_log_out("WARNING: atmospheric effect disabled for this level.\n");
        return false;
    }

    _atmosphericFXProfile = std::move(parsedProfile);
    StartAtmosphericFXLoopSound();
    ypa_log_out("OpenNeoUA: loaded atmospheric effect %d for this level.\n", mapp.AtmosphericEffectId);
    return true;
}

void NC_STACK_ypaworld::ClearAtmosphericFXRuntime()
{
    _weather = {};
    for (auto it = _transientVPs.begin(); it != _transientVPs.end(); )
    {
        if ( it->atmosphericFX )
            it = _transientVPs.erase(it);
        else
            ++it;
    }
}

void NC_STACK_ypaworld::StopAtmosphericFXLoopSoundInstance(NC_STACK_sample *&sample,
                                                            TSndCarrier &carrier)
{
    SFXEngine::SFXe.StopCarrier(&carrier);
    carrier.Clear();

    if ( sample )
    {
        sample->Delete();
        sample = nullptr;
    }
}

bool NC_STACK_ypaworld::StartAtmosphericFXLoopSoundInstance(const World::TAtmosphericFXProfile &profile,
                                                            NC_STACK_sample *&sample,
                                                            TSndCarrier &carrier)
{
    StopAtmosphericFXLoopSoundInstance(sample, carrier);

    if ( !profile.valid || profile.loop_sound.empty() || profile.loop_sound_volume <= 0 )
        return false;

    const std::string previousRsrc = Common::Env.SetPrefix("rsrc", "data:");
    NC_STACK_wav *wav = Nucleus::CInit<NC_STACK_wav>({{NC_STACK_rsrc::RSRC_ATT_NAME,
                                                       profile.loop_sound}});
    Common::Env.SetPrefix("rsrc", previousRsrc);

    if ( !wav || !wav->GetSampleData() )
    {
        if ( wav )
            wav->Delete();
        ypa_log_out("WARNING: could not load Atmospheric FX loop sound '%s'.\n",
                    profile.loop_sound.c_str());
        return false;
    }

    sample = wav;
    carrier.Resize(1);
    carrier.Position = _viewerPosition;
    carrier.Vector = vec3d(0.0, 0.0, 0.0);

    TSoundSource &sound = carrier.Sounds[0];
    sound.PSample = wav->GetSampleData();
    sound.Volume = (int16_t)std::max(0, std::min(profile.loop_sound_volume, 127));
    sound.Pitch = 0;
    // FX profile loop sounds are viewer-local by default. Context-specific
    // bindings (for example Mobile Power) may override this with their own
    // existing gameplay radius instead of duplicating a profile radius.
    sound.ZoneRadius = 0.0f;
    sound.FadeDuration = 0.0;
    sound.PPFx = nullptr;
    sound.PShkFx = nullptr;
    sound.SetPFx(false);
    sound.SetShk(false);
    sound.SetLoop(true);
    sound.SetFragmented(false);

    SFXEngine::SFXe.startSound(&carrier, 0);
    return true;
}

void NC_STACK_ypaworld::StopAtmosphericFXLoopSound()
{
    StopAtmosphericFXLoopSoundInstance(_atmosphericFXLoopSoundSample,
                                       _atmosphericFXLoopSoundCarrier);
}

void NC_STACK_ypaworld::StartAtmosphericFXLoopSound()
{
    StartAtmosphericFXLoopSoundInstance(_atmosphericFXProfile,
                                        _atmosphericFXLoopSoundSample,
                                        _atmosphericFXLoopSoundCarrier);
}

void NC_STACK_ypaworld::UpdateAtmosphericFXLoopSound()
{
    if ( _atmosphericFXLoopSoundSample && !_atmosphericFXLoopSoundCarrier.Sounds.empty() )
    {
        const auto &profile = _atmosphericFXProfile;
        if (profile.gust > 0)
        {
            const double wind = World::WeatherSystem::Wind(GetGameplayRenderTimeStamp() * 0.001, profile.gust);
            _atmosphericFXLoopSoundCarrier.Sounds[0].Volume =
                (int16_t)std::clamp(std::lround(profile.loop_sound_volume * (0.72 + 0.28 * wind)), 0L, 127L);
        }
        _atmosphericFXLoopSoundCarrier.Position = _viewerPosition;
        _atmosphericFXLoopSoundCarrier.Vector = vec3d(0.0, 0.0, 0.0);
        SFXEngine::SFXe.UpdateSoundCarrier(&_atmosphericFXLoopSoundCarrier);
    }
}
