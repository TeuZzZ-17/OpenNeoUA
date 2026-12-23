// Movie playback (FFmpeg).
#include <list>

#include "platform/ffmpeg_ptr.h"

extern "C" {
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

#include "movie.h"
#include "fsmgr.h"

#include "system.h"
#include "gpu.h"
#include "sound.h"

namespace System
{

TMovie TMovie::Instance;

// Everything one movie needs. The members are released in reverse order, so the
// format context goes last.
struct TMovie::Context
{
    struct SwsDeleter { void operator()(SwsContext *p) const { sws_freeContext(p); } };

    FFmpeg::FormatPtr format;
    FFmpeg::CodecPtr vidCodec;
    FFmpeg::CodecPtr audCodec;

    int videoStream = -1;
    int audioStream = -1; // Set only when the audio can also be played

    std::list<FFmpeg::FramePtr> vidFrames;
    std::list<FFmpeg::FramePtr> audFrames;

    FFmpeg::PacketPtr packet;
    FFmpeg::FramePtr frame; // Reused by both decoders

    bool playing = false;
    bool fileEOF = false;

    std::unique_ptr<SwsContext, SwsDeleter> sws;
    std::vector<uint8_t> picture; // RGBA, no padding
    GPU::TextureId screenTex = 0;

    bool audioReady = false;
    bool audio8bit = false;
    FFmpeg::ResamplerPtr swr; // Only if the decoder output can't be played as it is
    std::vector<uint8_t> samples;

    ~Context() { GPU::DestroyTexture(screenTex); }
};

TMovie::TMovie() = default;
TMovie::~TMovie() = default;

void TMovie::Init()
{
#if (LIBAVFORMAT_VERSION_INT < AV_VERSION_INT(58, 9, 100))
    av_register_all();
#endif
}

bool TMovie::EventsWatcher(void *, SDL_Event *event)
{
    switch(event->type)
    {
        case SDL_EVENT_KEY_DOWN:
            if (Instance._ctx)
                Instance._ctx->playing = false;
            return false;

        case SDL_EVENT_KEY_UP:
        case SDL_EVENT_TEXT_INPUT:
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
        case SDL_EVENT_MOUSE_MOTION:
            return false;
    }

    return true; // This event can be passed to another event watcher
}

static FFmpeg::CodecPtr OpenDecoder(const AVStream &stream)
{
    auto *codec = avcodec_find_decoder(stream.codecpar->codec_id);
    if (!codec)
        return nullptr;

    FFmpeg::CodecPtr ctx( avcodec_alloc_context3(codec) );
    if (!ctx
        || avcodec_parameters_to_context(ctx.get(), stream.codecpar) < 0
        || avcodec_open2(ctx.get(), codec, nullptr) < 0)
        return nullptr;

    return ctx;
}

static uint32_t FrameTime(const AVFrame &frame, const AVStream &stream)
{
    return 1000 * frame.best_effort_timestamp * stream.time_base.num / stream.time_base.den;
}

bool TMovie::OpenFile(const std::string &fname)
{
    FSMgr::iNode *file = FSMgr::iDir::findNode(fname);
    if (!file)
        return false;

    auto ctx = std::make_unique<Context>();

    AVFormatContext *format = nullptr;
    if (avformat_open_input(&format, file->getPath().c_str(), nullptr, nullptr) != 0)
        return false;
    ctx->format.reset(format);

    if (avformat_find_stream_info(format, nullptr) < 0)
        return false;

    ctx->videoStream = av_find_best_stream(format, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (ctx->videoStream < 0)
        return false;

    ctx->vidCodec = OpenDecoder(*format->streams[ctx->videoStream]);
    ctx->packet.reset( av_packet_alloc() );
    ctx->frame.reset( av_frame_alloc() );
    if (!ctx->vidCodec || !ctx->packet || !ctx->frame)
        return false;

    if (SFXEngine::SFXe.AudioStream)
    {
        const int stream = av_find_best_stream(format, AVMEDIA_TYPE_AUDIO, -1, ctx->videoStream, nullptr, 0);
        if (stream >= 0)
            ctx->audCodec = OpenDecoder(*format->streams[stream]);
        if (ctx->audCodec)
            ctx->audioStream = stream;
    }

    _ctx = std::move(ctx);
    return true;
}

void TMovie::Close()
{
    _ctx.reset();
}

void TMovie::ReadFrames()
{
    // Without audio its queue is always empty: don't load the whole movie in memory.
    if (!_ctx->vidFrames.empty() && (_ctx->audioStream < 0 || !_ctx->audFrames.empty()))
        return;

    AVPacket *packet = _ctx->packet.get();

    const int ret = av_read_frame(_ctx->format.get(), packet);
    if (ret == AVERROR_EOF)
    {
        _ctx->fileEOF = true;
        return;
    }
    if (ret < 0)
    {
        _ctx->playing = false;
        return;
    }

    auto decode = [this, packet](AVCodecContext *codec, std::list<FFmpeg::FramePtr> &frames)
    {
        if (avcodec_send_packet(codec, packet) < 0)
        {
            _ctx->playing = false;
            return;
        }

        while (avcodec_receive_frame(codec, _ctx->frame.get()) >= 0)
        {
            if (FFmpeg::FramePtr copy{ av_frame_clone(_ctx->frame.get()) })
                frames.push_back(std::move(copy));
            av_frame_unref(_ctx->frame.get());
        }
    };

    if (packet->stream_index == _ctx->videoStream)
        decode(_ctx->vidCodec.get(), _ctx->vidFrames);
    else if (_ctx->audioStream >= 0 && packet->stream_index == _ctx->audioStream)
        decode(_ctx->audCodec.get(), _ctx->audFrames);

    av_packet_unref(packet);
}

void TMovie::ProcessFrame(uint32_t tm)
{
    if (_ctx->vidFrames.empty())
        return;

    if (FrameTime(*_ctx->vidFrames.front(), *_ctx->format->streams[_ctx->videoStream]) > tm)
        return;

    const FFmpeg::FramePtr frm = std::move(_ctx->vidFrames.front());
    _ctx->vidFrames.pop_front();

    // Follows a size or format change in the middle of the movie.
    _ctx->sws.reset( sws_getCachedContext(_ctx->sws.release(),
                                          frm->width, frm->height, static_cast<AVPixelFormat>(frm->format),
                                          frm->width, frm->height, AV_PIX_FMT_RGBA,
                                          SWS_BILINEAR, nullptr, nullptr, nullptr) );
    if (!_ctx->sws)
        return;

    const int pitch = frm->width * 4;
    // sws_scale writes with SIMD: leave it some room after the last row.
    _ctx->picture.resize((size_t)pitch * frm->height + 64);

    uint8_t *dstData[4] = { _ctx->picture.data() };
    const int dstPitch[4] = { pitch };
    sws_scale(_ctx->sws.get(), frm->data, frm->linesize, 0, frm->height, dstData, dstPitch);

    Common::Point scrSz = System::GetResolution();
    GPU::SetTarget(GPU::BACKBUFFER, GPU::BACKBUFFER_DEPTH);
    GPU::SetViewport(0, 0, scrSz.x, scrSz.y);

    GFX::Engine.SetProjectionMatrix( mat4x4f() );
    GFX::Engine.SetModelViewMatrix( mat4x4f() );

    GFX::GfxStates &pStates = GFX::Engine.States();
    GFX::GfxStates saved = pStates;

    pStates.Zwrite = false;
    pStates.DepthTest = false;
    pStates.AlphaBlend = false;
    pStates.Prog = GFX::Engine.GetStdShaderProg();

    GFX::Engine.SetRenderStates(0);

    GPU::Clear(true, false, 0.0f, 0.0f, 0.0f, 1.0f);

    // One RGBA texture of the video size, filled with every new frame.
    int texW = 0, texH = 0;
    if (!GPU::TextureSize(_ctx->screenTex, &texW, &texH) || texW != frm->width || texH != frm->height)
    {
        GPU::DestroyTexture(_ctx->screenTex);
        _ctx->screenTex = GPU::CreateTexture(frm->width, frm->height, GPU::Format::RGBA8, GPU::USAGE_SAMPLED);
    }
    GPU::UploadTexture(_ctx->screenTex, _ctx->picture.data(), pitch);

    pStates.Tex = _ctx->screenTex;
    pStates.LinearFilter = true;
    GFX::Engine.SetRenderStates(0);

    double scrAspect = (double)scrSz.x / (double)scrSz.y;
    double frmAspect = (double)frm->width / (double)frm->height;
    double qW = 1.0;
    double qH = 1.0;
    if (scrAspect > frmAspect)
        qW = frmAspect / scrAspect;
    else if (scrAspect < frmAspect)
        qH = scrAspect / frmAspect;

    const std::array<GFX::TVertex, 4> vtx = {
        GFX::TVertex( vec3f(-1.0 * qW,  1.0 * qH, 0.0), tUtV(0.0, 0.0) ),
        GFX::TVertex( vec3f(-1.0 * qW, -1.0 * qH, 0.0), tUtV(0.0, 1.0) ),
        GFX::TVertex( vec3f( 1.0 * qW, -1.0 * qH, 0.0), tUtV(1.0, 1.0) ),
        GFX::TVertex( vec3f( 1.0 * qW,  1.0 * qH, 0.0), tUtV(1.0, 0.0) ),
    };

    GFX::Engine.DrawVtxQuad(vtx);

    GPU::Present();

    pStates = saved;
}

void TMovie::ProcessAudio()
{
    WALStream &out = *SFXEngine::SFXe.AudioStream;
    const size_t minLeft = out.BuffersCapacity() * 2;

    while (!_ctx->audFrames.empty() && out.DataLeft() < minLeft)
    {
        const FFmpeg::FramePtr frm = std::move(_ctx->audFrames.front());
        _ctx->audFrames.pop_front();

        const uint32_t ts = FrameTime(*frm, *_ctx->format->streams[_ctx->audioStream]);
        const int channels = Common::MIN(2, FFmpeg::Channels(*_ctx->audCodec));

        if (!_ctx->audioReady)
        {
            // OpenAL plays packed 8 or 16 bit samples, mono or stereo: convert the rest.
            const AVSampleFormat inFormat = _ctx->audCodec->sample_fmt;
            _ctx->audio8bit = inFormat == AV_SAMPLE_FMT_U8 || inFormat == AV_SAMPLE_FMT_U8P;
            const AVSampleFormat outFormat = _ctx->audio8bit ? AV_SAMPLE_FMT_U8 : AV_SAMPLE_FMT_S16;

            if (inFormat != outFormat || FFmpeg::Channels(*_ctx->audCodec) > 2)
            {
                _ctx->swr = FFmpeg::MakeResampler(*_ctx->audCodec, channels, outFormat);
                if (!_ctx->swr || swr_init(_ctx->swr.get()) < 0)
                {
                    _ctx->audioStream = -1; // Go on without sound
                    _ctx->audFrames.clear();
                    return;
                }
            }

            if (_ctx->audio8bit)
                out.SetFormat(channels > 1 ? AL_FORMAT_STEREO8 : AL_FORMAT_MONO8, _ctx->audCodec->sample_rate);
            else
                out.SetFormat(channels > 1 ? AL_FORMAT_STEREO16 : AL_FORMAT_MONO16, _ctx->audCodec->sample_rate);

            _ctx->audioReady = true;
        }

        const size_t sampleSize = channels * (_ctx->audio8bit ? 1 : 2);

        if (!_ctx->swr)
        {
            out.Feed(frm->data[0], frm->nb_samples * sampleSize, ts);
            continue;
        }

        _ctx->samples.resize(frm->nb_samples * sampleSize);
        uint8_t *dst = _ctx->samples.data();
        const int converted = swr_convert(_ctx->swr.get(), &dst, frm->nb_samples,
                                          const_cast<const uint8_t **>(frm->extended_data), frm->nb_samples);
        if (converted > 0)
            out.Feed(dst, converted * sampleSize, ts);
    }
}

void TMovie::PlayMovie(const std::string &fname, int volume)
{
    if (!OpenFile(fname))
        return;

    if (auto *audio = SFXEngine::SFXe.AudioStream)
    {
        audio->stop();
        audio->setMasterVolume(volume);
    }
    _ctx->playing = true;

    System::EventsAddHandler(TMovie::EventsWatcher);

    for(size_t i = 0; i < 10; i++)
        ReadFrames();

    int32_t stime = SDL_GetTicks();
    int32_t nextSync = 0;

    while( _ctx->playing )
    {
        int32_t curPts = SDL_GetTicks() - stime;
        if (curPts < 0)
            curPts = 0;

        if (!_ctx->fileEOF)
            ReadFrames();

        if (_ctx->audioStream >= 0)
        {
            if (!_ctx->audFrames.empty())
                ProcessAudio();

            if (curPts / 1000 >= nextSync)
            {
                nextSync = (curPts / 1000) + 1;

                int32_t ts = (int32_t)SFXEngine::SFXe.AudioStream->GetTS();

                if (ts > 0)
                    stime = (((int32_t)SDL_GetTicks() - ts) + stime) / 2;
            }
        }

        if (!_ctx->vidFrames.empty())
            ProcessFrame(curPts);

        if (_ctx->fileEOF)
        {
            if (_ctx->vidFrames.empty() && _ctx->audFrames.empty())
            {
                _ctx->playing = false;
                if (_ctx->audioStream >= 0)
                    SDL_Delay(SFXEngine::SFXe.AudioStream->BuffersTime()); //Give time for audio to be played
                else
                    SDL_Delay(50);
            }
        }

        if ( System::ProcessEvents() )
        {
            _ctx->playing = false;
            PostQuitMessage();
        }

        SDL_Delay(1);
    }

    System::EventsDeleteHandler(TMovie::EventsWatcher);
    if (auto *audio = SFXEngine::SFXe.AudioStream)
        audio->stop();

    Close();
}


}