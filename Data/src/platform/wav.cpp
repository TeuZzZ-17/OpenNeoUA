// NC_STACK_wav: WAV sample loader.
#include <array>
#include <cinttypes>
#include <cstring>
#include <vector>

#include "platform/ffmpeg_ptr.h"

extern "C" {
#include <libavutil/error.h>
#include <libavutil/samplefmt.h>
}

#include "common/includes.h"
#include "nucleus/nucleas.h"
#include "platform/wav.h"
#include "common/utils.h"

static constexpr uint16_t WAVE_FORMAT_PCM = 1;
static constexpr uint16_t WAVE_FORMAT_IEEE_FLOAT = 3;
static constexpr uint16_t WAVE_FORMAT_EXTENSIBLE = 0xFFFE;

struct __attribute__((packed)) RIFF_HDR
{
    uint32_t ChunkID;
    uint32_t ChunkSize;
    uint32_t Format;
};

struct __attribute__((packed)) RIFF_SUBCHUNK
{
    uint32_t SubchunkID;
    uint32_t SubchunkSize;
};

struct __attribute__((packed)) PCM_fmt
{
    uint16_t AudioFormat;
    uint16_t NumChannels;
    uint32_t SampleRate;
    uint32_t ByteRate;
    uint16_t BlockAlign;
    uint16_t BitsPerSample;
};

static void wav_skip_chunk(FSMgr::FileHandle *fil, uint32_t size)
{
    fil->seek(size + (size & 1), SEEK_CUR);
}

static rsrc * wav_alloc_sample(NC_STACK_wav *obj, IDVList &stak, const std::vector<uint8_t> &pcm, int sampleRate, ALenum format)
{
    if ( pcm.empty() || sampleRate <= 0 )
        return nullptr;

    stak.Add(NC_STACK_sample::SMPL_ATT_LEN, (int32_t)pcm.size());
    stak.Add(NC_STACK_sample::SMPL_ATT_TYPE, (int32_t)1);

    rsrc *res = obj->NC_STACK_sample::rsrc_func64(stak);

    if ( !res )
        return nullptr;

    TSampleData *smpl = static_cast<TSampleData *>(res->data);

    if ( !smpl )
    {
        obj->rsrc_func65(res);
        return nullptr;
    }

    memcpy(smpl->Data, pcm.data(), pcm.size());
    smpl->SampleRate = sampleRate;
    smpl->Format = format;

    return res;
}

static const char * wav_al_format_name(ALenum format)
{
    switch (format)
    {
        case AL_FORMAT_MONO8:
            return "AL_FORMAT_MONO8";

        case AL_FORMAT_STEREO8:
            return "AL_FORMAT_STEREO8";

        case AL_FORMAT_MONO16:
            return "AL_FORMAT_MONO16";

        case AL_FORMAT_STEREO16:
            return "AL_FORMAT_STEREO16";

        default:
            return "unknown";
    }
}

static ALenum wav_pcm_openal_format(uint16_t channels, uint16_t bits)
{
    if ( channels == 1 && bits == 8 )
        return AL_FORMAT_MONO8;

    if ( channels == 2 && bits == 8 )
        return AL_FORMAT_STEREO8;

    if ( channels == 1 && bits == 16 )
        return AL_FORMAT_MONO16;

    if ( channels == 2 && bits == 16 )
        return AL_FORMAT_STEREO16;

    return 0;
}

static uint32_t wav_read_u32le(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) | ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

static bool wav_pcm_convert_to_openal(const PCM_fmt &fmt, const std::vector<uint8_t> &src, std::vector<uint8_t> *dst, ALenum *alFormat, std::string *reason)
{
    if ( fmt.NumChannels < 1 || fmt.NumChannels > 2 )
    {
        if ( reason )
            *reason = fmt::sprintf("unsupported channel count %d", fmt.NumChannels);

        return false;
    }

    ALenum directFormat = 0;

    if ( fmt.AudioFormat == WAVE_FORMAT_PCM )
        directFormat = wav_pcm_openal_format(fmt.NumChannels, fmt.BitsPerSample);

    if ( directFormat )
    {
        *dst = src;
        *alFormat = directFormat;
        return true;
    }

    if ( fmt.AudioFormat == WAVE_FORMAT_PCM && (fmt.BitsPerSample == 24 || fmt.BitsPerSample == 32) )
    {
        int bytesPerSample = fmt.BitsPerSample / 8;
        int frameSize = bytesPerSample * fmt.NumChannels;

        if ( frameSize <= 0 || src.size() < (size_t)frameSize )
        {
            if ( reason )
                *reason = "PCM data is too small";

            return false;
        }

        size_t frameCount = src.size() / frameSize;
        dst->resize(frameCount * fmt.NumChannels * 2);

        const uint8_t *in = src.data();
        uint8_t *out = dst->data();

        for (size_t sampleId = 0; sampleId < frameCount * fmt.NumChannels; sampleId++)
        {
            int32_t sample = 0;

            if ( fmt.BitsPerSample == 24 )
            {
                uint32_t raw = (uint32_t)in[0] | ((uint32_t)in[1] << 8) | ((uint32_t)in[2] << 16);
                sample = (int32_t)raw;
                if ( sample & 0x800000 )
                    sample |= ~0xFFFFFF;

                sample >>= 8;
                in += 3;
            }
            else
            {
                uint32_t raw = wav_read_u32le(in);
                sample = (int32_t)raw;
                sample >>= 16;
                in += 4;
            }

            int16_t outSample = (int16_t)sample;
            out[0] = (uint8_t)(outSample & 0xFF);
            out[1] = (uint8_t)((outSample >> 8) & 0xFF);
            out += 2;
        }

        *alFormat = fmt.NumChannels > 1 ? AL_FORMAT_STEREO16 : AL_FORMAT_MONO16;
        return true;
    }

    if ( fmt.AudioFormat == WAVE_FORMAT_IEEE_FLOAT && fmt.BitsPerSample == 32 )
    {
        int frameSize = 4 * fmt.NumChannels;

        if ( frameSize <= 0 || src.size() < (size_t)frameSize )
        {
            if ( reason )
                *reason = "float PCM data is too small";

            return false;
        }

        size_t frameCount = src.size() / frameSize;
        dst->resize(frameCount * fmt.NumChannels * 2);

        const uint8_t *in = src.data();
        uint8_t *out = dst->data();

        for (size_t sampleId = 0; sampleId < frameCount * fmt.NumChannels; sampleId++)
        {
            float value;
            memcpy(&value, in, sizeof(float));
            in += 4;

            if ( value > 1.0f )
                value = 1.0f;
            else if ( value < -1.0f )
                value = -1.0f;

            int16_t outSample = (int16_t)(value * 32767.0f);
            out[0] = (uint8_t)(outSample & 0xFF);
            out[1] = (uint8_t)((outSample >> 8) & 0xFF);
            out += 2;
        }

        *alFormat = fmt.NumChannels > 1 ? AL_FORMAT_STEREO16 : AL_FORMAT_MONO16;
        return true;
    }

    if ( reason )
        *reason = fmt::sprintf("unsupported PCM WAV shape: encoding=%d channels=%d rate=%d bits=%d",
                               fmt.AudioFormat,
                               fmt.NumChannels,
                               fmt.SampleRate,
                               fmt.BitsPerSample);

    return false;
}

static bool wav_is_legacy_pcm8_mono(const PCM_fmt &fmt)
{
    return fmt.AudioFormat == WAVE_FORMAT_PCM && fmt.NumChannels == 1 && fmt.BitsPerSample == 8;
}

static size_t wav_file_size(FSMgr::FileHandle &file)
{
    if (file.seek(0, SEEK_END) != 0)
        return 0;
    const auto size = file.tell();
    return file.seek(0, SEEK_SET) == 0 && size != SIZE_MAX ? size : 0;
}

static bool wav_read_chunk(FSMgr::FileHandle &file, size_t size, RIFF_SUBCHUNK &chunk)
{
    if (file.read(&chunk, sizeof(chunk)) != sizeof(chunk))
        return false;
    const auto offset = file.tell();
    chunk.SubchunkID = SWAP32(chunk.SubchunkID);
    return offset <= size && chunk.SubchunkSize <= size - offset && chunk.SubchunkSize <= INT32_MAX;
}

static FSMgr::FileHandle wav_open(IDVList &args, const std::string &filename)
{
    if (args.Get<bool>(NC_STACK_wav::WAV_ATT_EXTERNAL_PATH, false))
        return FSMgr::FileHandle(filename, "rb");
    return uaOpenFile("rsrc:" + filename, "rb");
}

static rsrc * wav_load_pcm_wav(NC_STACK_wav *obj, IDVList &stak, const std::string &filname, std::string *reason)
{
    auto file = wav_open(stak, filname);

    if (!file.OK())
    {
        if ( reason )
            *reason = "file not found";

        return nullptr;
    }

    const auto fileSize = wav_file_size(file);
    RIFF_HDR rff{};
    bool haveFmt = false;
    PCM_fmt fmt{};

    if ( file.read(&rff, sizeof(RIFF_HDR)) != sizeof(RIFF_HDR) )
    {
        if ( reason )
            *reason = "file too small for RIFF header";

        return nullptr;
    }

    rff.ChunkID = SWAP32(rff.ChunkID);
    rff.Format = SWAP32(rff.Format);

    if ( rff.ChunkID != TAG_RIFF || rff.Format != TAG_WAVE )
    {
        if ( reason )
            *reason = "not RIFF/WAVE";

        return nullptr;
    }

    while ( true )
    {
        RIFF_SUBCHUNK sbchunk{};
        if (!wav_read_chunk(file, fileSize, sbchunk))
            break;

        if ( sbchunk.SubchunkID == TAG_fmt )
        {
            if ( sbchunk.SubchunkSize >= sizeof(PCM_fmt) )
            {
                if (file.read(&fmt, sizeof(fmt)) != sizeof(fmt))
                    return nullptr;
                haveFmt = true;

                if ( sbchunk.SubchunkSize > sizeof(PCM_fmt) )
                {
                    const auto extraSize = sbchunk.SubchunkSize - sizeof(PCM_fmt);
                    std::array<uint8_t, 24> extra{};
                    const auto prefix = std::min<size_t>(extraSize, extra.size());
                    if (file.read(extra.data(), prefix) != prefix)
                        return nullptr;

                    if (fmt.AudioFormat == WAVE_FORMAT_EXTENSIBLE && prefix == extra.size())
                    {
                        uint32_t subFormat = wav_read_u32le(extra.data() + 8);

                        if ( subFormat == WAVE_FORMAT_PCM || subFormat == WAVE_FORMAT_IEEE_FLOAT )
                            fmt.AudioFormat = (uint16_t)subFormat;
                    }

                    if (file.seek(extraSize - prefix + (extraSize & 1), SEEK_CUR) != 0)
                        return nullptr;
                }
            }
            else
            {
                wav_skip_chunk(&file, sbchunk.SubchunkSize);
            }
        }
        else if ( sbchunk.SubchunkID == TAG_data )
        {
            ALenum alFormat = 0;

            if ( haveFmt && (fmt.AudioFormat == WAVE_FORMAT_PCM || fmt.AudioFormat == WAVE_FORMAT_IEEE_FLOAT) )
            {
                std::vector<uint8_t> rawPcm(sbchunk.SubchunkSize);

                if ( !rawPcm.empty() && file.read(rawPcm.data(), rawPcm.size()) == rawPcm.size() )
                {
                    std::vector<uint8_t> pcm;
                    std::string convertReason;

                    if ( !wav_pcm_convert_to_openal(fmt, rawPcm, &pcm, &alFormat, &convertReason) )
                    {
                        if ( reason )
                            *reason = convertReason;

                        return nullptr;
                    }

                    rsrc *res = wav_alloc_sample(obj, stak, pcm, fmt.SampleRate, alFormat);

                    if ( res )
                    {
                        // Successful audio loads are intentionally not logged by default.
                        // The old [AUDIO_LOAD] success spam drowned out useful crash/debug
                        // information in Ypa_Log.TXT. Failure diagnostics below are kept.
                    }

                    return res;
                }

                if ( reason )
                    *reason = fmt::sprintf("short data read: channels=%d rate=%d bits=%d format=%s",
                                           fmt.NumChannels,
                                           fmt.SampleRate,
                                           fmt.BitsPerSample,
                                           wav_al_format_name(alFormat));

                return nullptr;
            }

            if ( reason )
            {
                if ( !haveFmt )
                    *reason = "data chunk found before fmt chunk";
                else if ( fmt.AudioFormat != WAVE_FORMAT_PCM && fmt.AudioFormat != WAVE_FORMAT_IEEE_FLOAT )
                    *reason = fmt::sprintf("unsupported WAV encoding %d: channels=%d rate=%d bits=%d",
                                           fmt.AudioFormat,
                                           fmt.NumChannels,
                                           fmt.SampleRate,
                                           fmt.BitsPerSample);
                else
                    *reason = fmt::sprintf("unsupported PCM WAV shape: encoding=%d channels=%d rate=%d bits=%d",
                                           fmt.AudioFormat,
                                           fmt.NumChannels,
                                           fmt.SampleRate,
                                           fmt.BitsPerSample);
            }

            wav_skip_chunk(&file, sbchunk.SubchunkSize);
        }
        else
        {
            wav_skip_chunk(&file, sbchunk.SubchunkSize);
        }
    }

    if ( reason )
        *reason = "missing supported PCM data chunk";

    return nullptr;
}

static rsrc * wav_load_legacy_raw_wav(NC_STACK_wav *obj, IDVList &stak, const std::string &filname, std::string *reason)
{
    rsrc *res = nullptr;
    auto file = wav_open(stak, filname);

    if (!file.OK())
    {
        if ( reason )
            *reason = "file not found";

        return nullptr;
    }

    const auto fileSize = wav_file_size(file);
    RIFF_HDR rff{};

    if (file.read(&rff, sizeof(rff)) != sizeof(rff))
        return nullptr;

    rff.ChunkID = SWAP32(rff.ChunkID);
    rff.Format = SWAP32(rff.Format);

    if ( rff.ChunkID == TAG_RIFF && rff.Format == TAG_WAVE )
    {
        PCM_fmt fmt{};

        while ( true )
        {
            RIFF_SUBCHUNK sbchunk{};
            if (!wav_read_chunk(file, fileSize, sbchunk))
                break;

            if (sbchunk.SubchunkID == TAG_data)
            {
                if ( !wav_is_legacy_pcm8_mono(fmt) )
                {
                    if ( reason )
                        *reason = fmt::sprintf("not legacy WAV PCM mono 8-bit: encoding=%d channels=%d rate=%d bits=%d",
                                               fmt.AudioFormat,
                                               fmt.NumChannels,
                                               fmt.SampleRate,
                                               fmt.BitsPerSample);

                    file.seek(sbchunk.SubchunkSize, SEEK_CUR);
                    continue;
                }

                stak.Add(NC_STACK_sample::SMPL_ATT_LEN, (int32_t)sbchunk.SubchunkSize);
                stak.Add(NC_STACK_sample::SMPL_ATT_TYPE, (int32_t)1);

                res = obj->NC_STACK_sample::rsrc_func64(stak);

                if ( res )
                {
                    TSampleData *smpl = static_cast<TSampleData *>(res->data);

                    if ( !smpl )
                    {
                        obj->rsrc_func65(res);

                        if ( reason )
                            *reason = "legacy raw WAV sample allocation failed";

                        return nullptr;
                    }

                    if (!smpl->Data || file.read(smpl->Data, sbchunk.SubchunkSize) != sbchunk.SubchunkSize)
                    {
                        obj->rsrc_func65(res);
                        return nullptr;
                    }
                    smpl->SampleRate = fmt.SampleRate;
                    smpl->Format = AL_FORMAT_MONO8;

                    // Successful legacy WAV load logging disabled; keep failure logs only.

                    return res;
                }
            }
            else if (sbchunk.SubchunkID == TAG_fmt)
            {
                if (sbchunk.SubchunkSize >= sizeof(PCM_fmt))
                {
                    if (file.read(&fmt, sizeof(fmt)) != sizeof(fmt))
                        return nullptr;

                    if ( sbchunk.SubchunkSize > sizeof(PCM_fmt) )
                        file.seek(sbchunk.SubchunkSize - sizeof(PCM_fmt), SEEK_CUR);
                }
                else
                {
                    file.seek(sbchunk.SubchunkSize, SEEK_CUR);
                }
            }
            else
            {
                file.seek(sbchunk.SubchunkSize, SEEK_CUR);
            }
        }
    }
    else if ( reason )
    {
        *reason = "not RIFF/WAVE";
    }


    if ( reason && reason->empty() )
        *reason = "legacy raw WAV data chunk not loaded";

    return nullptr;
}

static int wav_ffmpeg_read(void *opaque, uint8_t *buf, int buf_size)
{
    FSMgr::FileHandle *fil = static_cast<FSMgr::FileHandle *>(opaque);
    size_t readed = fil->read(buf, buf_size);

    if ( readed == 0 )
        return AVERROR_EOF;

    return (int)readed;
}

static int64_t wav_ffmpeg_seek(void *opaque, int64_t offset, int whence)
{
    FSMgr::FileHandle *fil = static_cast<FSMgr::FileHandle *>(opaque);

    if ( whence == AVSEEK_SIZE )
    {
        size_t cur = fil->tell();
        fil->seek(0, SEEK_END);
        size_t size = fil->tell();
        fil->seek((long int)cur, SEEK_SET);
        return (int64_t)size;
    }

    whence &= ~AVSEEK_FORCE;

    int origin = SEEK_SET;

    if ( whence == SEEK_CUR )
        origin = SEEK_CUR;
    else if ( whence == SEEK_END )
        origin = SEEK_END;

    if ( fil->seek((long int)offset, origin) != 0 )
        return -1;

    return (int64_t)fil->tell();
}

static bool wav_decode_frame(SwrContext *swrCtx, const AVCodecContext &codecCtx, const AVFrame &frame, int outChannels, std::vector<uint8_t> &pcm)
{
    // Same input and output rate: only what the resampler still holds plus this frame.
    int64_t dstSamples = swr_get_delay(swrCtx, codecCtx.sample_rate) + frame.nb_samples;

    if ( dstSamples <= 0 )
        return true;

    const size_t sampleSize = outChannels * av_get_bytes_per_sample(AV_SAMPLE_FMT_S16);
    const size_t oldSize = pcm.size();
    pcm.resize(oldSize + dstSamples * sampleSize);

    uint8_t *outData = pcm.data() + oldSize;
    int converted = swr_convert(swrCtx, &outData, (int)dstSamples, const_cast<const uint8_t **>(frame.extended_data), frame.nb_samples);

    pcm.resize(oldSize + std::max(converted, 0) * sampleSize);
    return converted >= 0;
}

static bool wav_receive_decoded_frames(SwrContext *swrCtx, AVCodecContext *codecCtx, AVFrame *frame, int outChannels, std::vector<uint8_t> &pcm)
{
    while ( true )
    {
        int ret = avcodec_receive_frame(codecCtx, frame);

        if ( ret == AVERROR(EAGAIN) || ret == AVERROR_EOF )
            return true;

        if ( ret < 0 )
            return false;

        bool ok = wav_decode_frame(swrCtx, *codecCtx, *frame, outChannels, pcm);
        av_frame_unref(frame);

        if ( !ok )
            return false;
    }
}

// Decodes any audio FFmpeg knows into 16 bit PCM. Returns nullptr and the reason on failure.
static rsrc * wav_load_modern_audio(NC_STACK_wav *obj, IDVList &stak, const std::string &filname, std::string *reason)
{
    auto fail = [reason](const char *text) -> rsrc *
    {
        if ( reason )
            *reason = text;
        return nullptr;
    };

    auto file = wav_open(stak, filname);

    if ( !file.OK() )
        return fail("file not found");

    constexpr int avioBufferSize = 32768;
    uint8_t *avioBuffer = static_cast<uint8_t *>(av_malloc(avioBufferSize));

    if ( !avioBuffer )
        return fail("could not allocate FFmpeg AVIO buffer");

    // Declared before the format context, which uses it until it is closed.
    FFmpeg::IOPtr avio( avio_alloc_context(avioBuffer, avioBufferSize, 0, &file, wav_ffmpeg_read, nullptr, wav_ffmpeg_seek) );

    if ( !avio )
    {
        av_free(avioBuffer);
        return fail("could not allocate FFmpeg AVIO context");
    }

    avio->seekable = AVIO_SEEKABLE_NORMAL;

    AVFormatContext *rawFormat = avformat_alloc_context();

    if ( !rawFormat )
        return fail("could not allocate FFmpeg format context");

    rawFormat->pb = avio.get();
    rawFormat->flags |= AVFMT_FLAG_CUSTOM_IO;

    if ( avformat_open_input(&rawFormat, nullptr, nullptr, nullptr) < 0 ) // Frees the context on failure
        return fail("FFmpeg could not open/probe input");

    FFmpeg::FormatPtr format(rawFormat);

    if ( avformat_find_stream_info(format.get(), nullptr) < 0 )
        return fail("FFmpeg could not find stream info");

    const int streamId = av_find_best_stream(format.get(), AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);

    if ( streamId < 0 )
        return fail("FFmpeg found no audio stream");

    const AVCodecParameters *codecPar = format->streams[streamId]->codecpar;
    auto *codec = avcodec_find_decoder(codecPar->codec_id);

    if ( !codec )
        return fail("FFmpeg found no decoder for audio stream");

    FFmpeg::CodecPtr codecCtx( avcodec_alloc_context3(codec) );

    if ( !codecCtx )
        return fail("could not allocate FFmpeg codec context");

    if ( avcodec_parameters_to_context(codecCtx.get(), codecPar) < 0 )
        return fail("FFmpeg could not copy codec parameters");

    if ( avcodec_open2(codecCtx.get(), codec, nullptr) < 0 )
        return fail("FFmpeg could not open decoder");

    const int sampleRate = codecCtx->sample_rate;

    if ( sampleRate <= 0 )
        return fail("decoded audio has invalid sample rate");

    const int outChannels = FFmpeg::Channels(*codecCtx) > 1 ? 2 : 1;
    FFmpeg::ResamplerPtr swr = FFmpeg::MakeResampler(*codecCtx, outChannels, AV_SAMPLE_FMT_S16);

    if ( !swr )
        return fail("could not allocate FFmpeg resampler");

    if ( swr_init(swr.get()) < 0 )
        return fail("could not initialize FFmpeg resampler");

    FFmpeg::PacketPtr packet( av_packet_alloc() );
    FFmpeg::FramePtr frame( av_frame_alloc() );

    if ( !packet || !frame )
        return fail("could not allocate FFmpeg packet/frame");

    std::vector<uint8_t> pcm;

    while ( av_read_frame(format.get(), packet.get()) >= 0 )
    {
        if ( packet->stream_index == streamId )
        {
            if ( avcodec_send_packet(codecCtx.get(), packet.get()) < 0 )
                return fail("FFmpeg decoder rejected packet");

            if ( !wav_receive_decoded_frames(swr.get(), codecCtx.get(), frame.get(), outChannels, pcm) )
                return fail("FFmpeg failed while receiving decoded frames");
        }

        av_packet_unref(packet.get());
    }

    if ( avcodec_send_packet(codecCtx.get(), nullptr) >= 0 )
    {
        if ( !wav_receive_decoded_frames(swr.get(), codecCtx.get(), frame.get(), outChannels, pcm) )
            return fail("FFmpeg failed while flushing decoder");
    }

    if ( pcm.empty() )
        return fail("FFmpeg decoded an empty PCM buffer");

    rsrc *res = wav_alloc_sample(obj, stak, pcm, sampleRate, outChannels > 1 ? AL_FORMAT_STEREO16 : AL_FORMAT_MONO16);

    if ( !res )
        return fail("could not allocate sample for FFmpeg decoded PCM");

    return res;
}

rsrc * NC_STACK_wav::rsrc_func64(IDVList &stak)
{
    std::string filename = stak.Get<std::string>(RSRC_ATT_NAME, "");

    if ( filename.empty() )
        return nullptr;

    std::string pcmReason;
    std::string modernReason;
    std::string legacyReason;

    rsrc *res = wav_load_legacy_raw_wav(this, stak, filename, &legacyReason);

    if ( res )
        return res;

    res = wav_load_pcm_wav(this, stak, filename, &pcmReason);

    if ( res )
        return res;

    res = wav_load_modern_audio(this, stak, filename, &modernReason);

    if ( res )
        return res;

    ypa_log_out("[AUDIO_LOAD] filename=%s decoder_path=legacy_wav->modern_pcm_wav->modern_ffmpeg result=failure legacy_reason=\"%s\" pcm_reason=\"%s\" ffmpeg_reason=\"%s\"\n",
                filename.c_str(),
                legacyReason.c_str(),
                pcmReason.c_str(),
                modernReason.c_str());

    return nullptr;
}
