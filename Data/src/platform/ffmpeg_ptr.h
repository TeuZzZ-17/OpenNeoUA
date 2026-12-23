// Owning pointers for the FFmpeg objects used by movies and sounds.
#ifndef PLATFORM_FFMPEG_PTR_H_INCLUDED
#define PLATFORM_FFMPEG_PTR_H_INCLUDED

#include <memory>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/mem.h>
#include <libswresample/swresample.h>
}

// FFmpeg < 5.1 describes the channels with a bit mask instead of AVChannelLayout.
#if (LIBAVUTIL_VERSION_INT < AV_VERSION_INT(57, 24, 100))
#define FFMPEG_OLD_CHANNELS 1
#else
#define FFMPEG_OLD_CHANNELS 0
#endif

namespace FFmpeg
{

struct Deleter
{
    void operator()(AVFormatContext *p) const { avformat_close_input(&p); }
    void operator()(AVCodecContext *p) const { avcodec_free_context(&p); }
    void operator()(AVPacket *p) const { av_packet_free(&p); }
    void operator()(AVFrame *p) const { av_frame_free(&p); }
    void operator()(SwrContext *p) const { swr_free(&p); }

    // FFmpeg may have replaced the buffer given to avio_alloc_context().
    void operator()(AVIOContext *p) const
    {
        av_freep(&p->buffer);
        avio_context_free(&p);
    }
};

template <typename T> using Ptr = std::unique_ptr<T, Deleter>;

using FormatPtr = Ptr<AVFormatContext>;
using CodecPtr = Ptr<AVCodecContext>;
using PacketPtr = Ptr<AVPacket>;
using FramePtr = Ptr<AVFrame>;
using ResamplerPtr = Ptr<SwrContext>;
using IOPtr = Ptr<AVIOContext>;

inline int Channels(const AVCodecContext &ctx)
{
#if FFMPEG_OLD_CHANNELS
    return ctx.channels;
#else
    return ctx.ch_layout.nb_channels;
#endif
}

inline int Channels(const AVFrame &frame)
{
#if FFMPEG_OLD_CHANNELS
    return frame.channels;
#else
    return frame.ch_layout.nb_channels;
#endif
}

// Converts the decoder output to packed samples with outChannels (1 or 2), same rate.
// The result is not initialised: call swr_init().
inline ResamplerPtr MakeResampler(const AVCodecContext &ctx, int outChannels, AVSampleFormat outFormat)
{
    SwrContext *swr = nullptr;

#if FFMPEG_OLD_CHANNELS
    const int64_t inLayout = ctx.channel_layout ? (int64_t)ctx.channel_layout : av_get_default_channel_layout(ctx.channels);
    swr = swr_alloc_set_opts(nullptr,
                             outChannels > 1 ? AV_CH_LAYOUT_STEREO : AV_CH_LAYOUT_MONO, outFormat, ctx.sample_rate,
                             inLayout, ctx.sample_fmt, ctx.sample_rate, 0, nullptr);
#else
    AVChannelLayout outLayout {};
    AVChannelLayout inLayout {};
    av_channel_layout_default(&outLayout, outChannels);

    if (ctx.ch_layout.nb_channels > 0)
        av_channel_layout_copy(&inLayout, &ctx.ch_layout);
    else
        av_channel_layout_default(&inLayout, outChannels);

    if (swr_alloc_set_opts2(&swr, &outLayout, outFormat, ctx.sample_rate,
                            &inLayout, ctx.sample_fmt, ctx.sample_rate, 0, nullptr) < 0)
        swr = nullptr;

    av_channel_layout_uninit(&outLayout);
    av_channel_layout_uninit(&inLayout);
#endif

    return ResamplerPtr(swr);
}

}

#endif
