// OpenAL wrapper (waldev): audio device, buffers and sources.
#include <SDL3/SDL_timer.h>

#include <math.h>
#include <stdio.h>
#include <queue>

#include "common/utils.h"
#include "platform/wrapal.h"
#include "common/common.h"
#include "system/sound.h"


static constexpr size_t WRAP_AL_BUFFS = 3;
static constexpr size_t WRAP_AL_BUFFSZ = 4096; // Keep modern 44/48 kHz stereo WAV SFX safely ahead of the audio thread.
static constexpr size_t WRAP_AL_MUSSBUFF = 4096 * 2 * 2; // 2 channel 16 bit 4096 samples ~0.09sec on 44100
#ifdef WRAP_DEBUG

// If in debug mode, perform a test on every call
// The do-while loop is needed so that alCheck can be used as a single statement in if/else branches
#define alCheck(expr) do { expr; alCheckError(__FILE__, __LINE__); } while (false)

#else

// Else, we don't add any overhead
#define alCheck(expr) (expr)

#endif


[[maybe_unused]] static void alCheckError(const char* file, unsigned int line)
{
    ALenum errorCode = alGetError();

    if (errorCode != AL_NO_ERROR)
    {
        const char *error = "Unknown error";

        switch (errorCode)
        {
        case AL_INVALID_NAME:
        {
            error = "AL_INVALID_NAME";
            break;
        }

        case AL_INVALID_ENUM:
        {
            error = "AL_INVALID_ENUM";
            break;
        }

        case AL_INVALID_VALUE:
        {
            error = "AL_INVALID_VALUE";
            break;
        }

        case AL_INVALID_OPERATION:
        {
            error = "AL_INVALID_OPERATION";
            break;
        }

        case AL_OUT_OF_MEMORY:
        {
            error = "AL_OUT_OF_MEMORY";
            break;
        }
        }

        // Log the error
        printf("An internal OpenAL call failed in %s : %d (%s)\n", file, line, error);
    }
}


waldev::waldev()
{
    _inited = false;

    ALfloat ListenerOri[] = { 0.0, 0.0, 1.0,  0.0, 1.0, 0.0 };

    dev = alcOpenDevice(nullptr);

    if (dev)
    {
        cont = alcCreateContext(dev, nullptr); // In some configurations fpu was not in nearest mode

        if (cont)
        {
            if (!alcMakeContextCurrent(cont))
                return;

            alCheck(alListener3f(AL_POSITION, 0.0, 0.0, 0.0));
            alCheck(alListener3f(AL_VELOCITY, 0.0, 0.0, 0.0));
            alCheck(alListenerfv(AL_ORIENTATION, ListenerOri));

            updateThread = SDL_CreateThread(_updateThread, "OpenNeoUA audio", this);
            _inited = updateThread != nullptr;
        }
        else
        {
            printf("OpenAL: context not created!\n");
            alcCloseDevice(dev);
            dev = nullptr;
        }
    }
    else
        printf("OpenAL: no dev!\n");
}

waldev::~waldev()
{
    ende = true;

    if (updateThread)
        SDL_WaitThread(updateThread, nullptr);

    sample_list.clear(); // Before the context: the samples release their OpenAL sources.

    if (cont)
    {
        if (alcGetCurrentContext() == cont)
            alcMakeContextCurrent(nullptr);
        alcDestroyContext(cont);
    }
    if (dev)
        alcCloseDevice(dev);
}

bool waldev::inited()
{
    return _inited;
}

template <typename T>
T *waldev::AddSample(std::unique_ptr<T> smpl)
{
    T *raw = smpl.get();

    std::scoped_lock lock(mutex);
    sample_list.push_back(std::move(smpl));
    return raw;
}

walsmpl *waldev::newSample()
{
    std::unique_ptr<walsmpl> smpl(new walsmpl(this)); // Protected constructor
    if ( !smpl->IsValid() )
        return nullptr;

    return AddSample(std::move(smpl));
}

walmus *waldev::createMusicPlayer()
{
    return AddSample(std::unique_ptr<walmus>(new walmus(this)));
}

WALStream *waldev::CreateStream()
{
    return AddSample(std::unique_ptr<WALStream>(new WALStream(this)));
}

bool waldev::update()
{
    std::scoped_lock lock(mutex);

    for (const std::unique_ptr<CTsmpl> &smpl : sample_list)
        smpl->update();

    return ende;
}


int waldev::_updateThread(void *data)
{
    waldev *dev = static_cast<waldev *>(data);

    while ( !dev->update() )
        SDL_Delay(10);

    return 0;
}


walsmpl::walsmpl(waldev *_dev):
    CTsmpl(_dev, WRAP_AL_BUFFSZ)
{
}

size_t walsmpl::_read(void *buf, size_t bufsz, int32_t *endTs)
{
    if (_pos >= _len)
        return 0;

    if (bufsz > _len - _pos)
        bufsz = _len - _pos;

    if (bufsz)
        memcpy(buf, _start + _pos, bufsz);

    _pos += bufsz;

    return bufsz;
}

void walsmpl::_rewind()
{
    _pos = 0;
}

void walsmpl::_reset()
{
    CTsmpl::_reset();

    _pos = 0;
    _len = 0;
    _start = nullptr;
}


void walsmpl::address(const void *start, size_t size, int freq, ALenum format)
{
    std::scoped_lock lock(_mutex);
    alCheck(alSourceStop(_source));

    _clearQueue();

    _start = static_cast<const uint8_t *>(start);
    _len = size;
    _pos = 0;

    _freq = freq;
    _format = format;

    _endStreamed = false;

    _status = SMPL_STATUS_STOPPED;
}

void walsmpl::position(size_t newpos)
{
    std::scoped_lock lock(_mutex);
    if (newpos < _len)
    {
        if ( _status == SMPL_STATUS_PLAYING )
            alCheck(alSourceStop(_source));

        _clearQueue();

        _pos = newpos;
        _endStreamed = false;
        _playedBytes = 0;
        _queuedBytes = 0;

        for ( AlBuffer &bf : _buffers )
        {
            if ( !_fill_n_queue(&bf) )
                break;
        }

        if ( _status == SMPL_STATUS_PLAYING )
            alCheck(alSourcePlay(_source));
    }
}


static size_t read(void* ptr, size_t size, size_t nmemb, void* data)
{
    FSMgr::FileHandle *stream = static_cast<FSMgr::FileHandle *>(data);
    return stream->read(ptr, size * nmemb);
}

static int seek(void* data, ogg_int64_t offset, int whence)
{
    FSMgr::FileHandle *stream = static_cast<FSMgr::FileHandle *>(data);
    return stream->seek(offset, whence);
}

static long tell(void* data)
{
    FSMgr::FileHandle *stream = static_cast<FSMgr::FileHandle *>(data);
    return stream->tell();
}

static ov_callbacks callbacks = {&read, &seek, nullptr, &tell};


walmus::walmus(waldev *_dev):
    CTsmpl(_dev, WRAP_AL_MUSSBUFF)
{
}

walmus::~walmus()
{
    if (hndl)
        ov_clear(&m_vorbis);
}

bool walmus::open(const std::string &fname)
{
    std::scoped_lock lock(_mutex);
    _clearQueue();
    _status = SMPL_STATUS_STOPPED;
    _endStreamed = false;

    if (hndl)
    {
        ov_clear(&m_vorbis);
        hndl.reset();
    }

    hndl = FSMgr::iDir::openFileAlloc(fname, "rb");

    if (!hndl)
        return false;

    int status = ov_open_callbacks(hndl.get(), &m_vorbis, nullptr, 0, callbacks);
    if (status < 0)
    {
        hndl.reset();
        return false;
    }

    vorbis_info* vorbisInfo = ov_info(&m_vorbis, -1);

    if (vorbisInfo->channels == 1)
        _format = AL_FORMAT_MONO16;
    else if (vorbisInfo->channels == 2)
        _format = AL_FORMAT_STEREO16;

    _freq = vorbisInfo->rate;

    len = ov_pcm_total(&m_vorbis, -1) * 1000 / _freq;

    return true;
    return false;
}

size_t walmus::_read(void *buf, size_t bufsz, int32_t *endTs)
{
    if ( !hndl )
        return 0;

    return ov_read(&m_vorbis, static_cast<char *>(buf), bufsz, 0, 2, 1, nullptr);
}

void walmus::_rewind()
{
    if (hndl)
        ov_pcm_seek(&m_vorbis, 0);
}


CTsmpl::CTsmpl(waldev *dev, size_t bufsz)
:   _device(dev)
,   _BufSZ(bufsz)
{
    // Clear stale AL error state before checking whether the driver granted a source.
    alGetError();
    alGenSources(1, &_source);
    if ( alGetError() != AL_NO_ERROR || _source == 0 )
    {
        _source = 0;
        return;
    }

    _buffers.resize(WRAP_AL_BUFFS);

    for (AlBuffer &buf : _buffers)
    {
        alCheck(alGenBuffers(1, &buf.ID));
        buf.Samples.resize(bufsz + bufsz % 2);
    }

    alCheck(alSource3f(_source, AL_POSITION, 0.0, 0.0, 0.0));
    alCheck(alSourcef(_source, AL_GAIN, 1.0));
    alCheck(alSourcef(_source, AL_PITCH, 1.0));
}

CTsmpl::~CTsmpl()
{
    if ( _source != 0 )
    {
        alCheck(alSourceStop(_source));

        _clearQueue();

        for( AlBuffer &bf : _buffers )
            alCheck(alDeleteBuffers(1, &bf.ID));

        alCheck(alDeleteSources(1, &_source));
    }
}

void CTsmpl::update()
{
    if ( std::unique_lock lock(_mutex, std::try_to_lock); lock ) // we can't wait!
    {
        if ( _status == SMPL_STATUS_PLAYING )
        {
            ALint state = AL_INITIAL;
            alCheck(alGetSourcei(_source, AL_SOURCE_STATE, &state));

            if (state == AL_STOPPED || state == AL_INITIAL) // If stream stopped or never started(but must)
            {
                for ( AlBuffer &bf : _buffers )
                {
                    if ( bf.Used )
                    {
                        _playedBytes += bf.Size;
                        if (bf.TS > _TS)
                            _TS = bf.TS;
                    }
                }

                if (_endStreamed) // If data was streamed at all
                {
                    if (_eosfunc)
                        _eosfunc(this);

                    _clearQueue();

                    _status = SMPL_STATUS_STOPPED;
                }
                else // If some data avaliable but for some reason buffers are already played -> continue
                {
                    _clearQueue();

                    for ( AlBuffer &bf : _buffers )
                    {
                        if ( !_fill_n_queue(&bf) )
                            break;
                    }

                    alCheck(alSourcePlay(_source));
                }
            }
            else if ( state == AL_PLAYING )
            {
                ALint processed = 0;
                alCheck(alGetSourcei(_source, AL_BUFFERS_PROCESSED, &processed));

                while (processed--)
                {
                    ALuint bufid = 0;
                    alCheck(alSourceUnqueueBuffers(_source, 1, &bufid));

                    for ( AlBuffer &bf : _buffers )
                    {
                        if ( bf.ID == bufid )
                        {
                            _playedBytes += bf.Size;

                            if (bf.TS > _TS)
                                _TS = bf.TS;

                            _fill_n_queue(&bf);
                        }
                    }
                }
            }
        }
    }
}


void CTsmpl::_clearQueue()
{
    ALint queued = 0; // Stays 0 without a valid source
    alCheck(alGetSourcei(_source, AL_BUFFERS_QUEUED, &queued));

    for (ALint i = 0; i < queued; ++i)
    {
        ALuint buffer = 0;
        alCheck(alSourceUnqueueBuffers(_source, 1, &buffer));

        for ( AlBuffer &bf : _buffers )
        {
            if ( bf.ID == buffer)
            {
                bf.Used = false;
                bf.TS = -1;
                break;
            }
        }
    }
}

void CTsmpl::EOS_callback( void (*func)(void *) )
{
    std::scoped_lock lock(_mutex);
    _eosfunc = func;
}

void CTsmpl::volume(int vol)
{
    std::scoped_lock lock(_mutex);
    _cVolume = vol / 127.0f;
    alCheck(alSourcef(_source, AL_GAIN, _cVolume * _mVolume));
}

void CTsmpl::setMasterVolume(int vol)
{
    std::scoped_lock lock(_mutex);
    _mVolume = vol / 127.0f;
    alCheck(alSourcef(_source, AL_GAIN, _cVolume * _mVolume));
}

void CTsmpl::loop_count(int loops)
{
    std::scoped_lock lock(_mutex);
    _loops = loops;
}

size_t CTsmpl::BuffersCapacity() const
{
    return _BufSZ * _buffers.size();
}

uint32_t CTsmpl::BytesToMsec(uint32_t bytes) const
{
    switch(_format)
    {
        case AL_FORMAT_MONO8:
            return (bytes) * 1000 / _freq;
        case AL_FORMAT_STEREO8:
        case AL_FORMAT_MONO16:
            return (bytes / 2) * 1000 / _freq;
        case AL_FORMAT_STEREO16:
            return (bytes / 4) * 1000 / _freq;
        default:
            break;
    }
    return 0;
}

uint32_t CTsmpl::BuffersTime() const
{
    return BytesToMsec( BuffersCapacity() );
}

int32_t CTsmpl::GetTS() const
{
    return _TS;
}


bool CTsmpl::_fill_n_queue(AlBuffer *buf)
{
    if (_endStreamed)
    {
        buf->Used = false;
        buf->TS = -1;

        return false;
    }

    size_t totalRead = 0;
    bool zeroread = false;

    int32_t ts = -1;

    while ( totalRead < _BufSZ )
    {
        size_t maxRead = _BufSZ - totalRead;
        size_t readed = _read( buf->Samples.data() + totalRead, maxRead, &ts );

        if (readed == 0)
        {
            if (zeroread) //twice in row readed 0 bytes
            {
                _loops = 1;
                _endStreamed = true;
                break;
            }

            if ( _loops == 1) //Last loop readed
            {
                _endStreamed = true;
                break;
            }
            else
            {
                if (_loops != 0)
                    _loops--;

                _rewind();
            }

            zeroread = true;
        }
        else
            zeroread = false;

        totalRead += readed;
    }

    if (totalRead > 0)
    {
        alCheck(alBufferData(buf->ID, _format, buf->Samples.data(), totalRead, _freq));
        buf->Used = true;

        _queuedBytes += totalRead;
        buf->Size = totalRead;

        buf->TS = ts;

        alCheck(alSourceQueueBuffers(_source, 1, &buf->ID));
    }
    else
    {
        buf->Used = false;
        buf->TS = -1;
    }

    return totalRead > 0; // Has data
}

void CTsmpl::_stop()
{
    alCheck(alSourceStop(_source));

    _status = SMPL_STATUS_STOPPED;

    _clearQueue();

    _endStreamed = false;

    _queuedBytes = 0;
    _playedBytes = 0;
    _TS = 0;

    _rewind();
}

void CTsmpl::_reset()
{
    alCheck(alSourceStop(_source));

    _clearQueue();

    alCheck(alSource3f(_source, AL_POSITION, 0.0, 0.0, 0.0));
    alCheck(alSourcef(_source, AL_GAIN, 1.0));
    alCheck(alSourcef(_source, AL_PITCH, 1.0));

    _status = SMPL_STATUS_STOPPED;
    _loops = 1;

    _eosfunc = nullptr;
    _endStreamed = false;

    _freq = 44100;
    _format = AL_FORMAT_STEREO16;

    _cVolume = 1.0;
    _mVolume = 1.0;

    _queuedBytes = 0;
    _playedBytes = 0;
}

void CTsmpl::reset()
{
    std::scoped_lock lock(_mutex);
    _reset();
}

void CTsmpl::stop()
{
    std::scoped_lock lock(_mutex);
    _stop();
}

void CTsmpl::pan(int _pan)
{
    std::scoped_lock lock(_mutex);
    float perc = ((float)_pan - 64.0) / 64.0;

    float angl = C_PI_2 + perc * C_PI_2;

    alCheck(alSource3f(_source, AL_POSITION, (float)cos(angl), 0.0, (float)sin(angl)));
}

void CTsmpl::playback_rate(int newfreq)
{
    std::scoped_lock lock(_mutex);
    alCheck(alSourcef(_source, AL_PITCH, (float)newfreq / (float)_freq));
}

void CTsmpl::playback_scale(float scale)
{
    if ( scale != scale || scale <= 0.0f )
        scale = 1.0f;

    std::scoped_lock lock(_mutex);
    alCheck(alSourcef(_source, AL_PITCH, scale));
}

void CTsmpl::pause(bool paused)
{
    std::scoped_lock lock(_mutex);
    if ( paused )
    {
        if ( _status == SMPL_STATUS_PLAYING )
        {
            alCheck(alSourcePause(_source));
            _status = SMPL_STATUS_PAUSED;
        }
    }
    else if ( _status == SMPL_STATUS_PAUSED )
    {
        alCheck(alSourcePlay(_source));
        _status = SMPL_STATUS_PLAYING;
    }
}

void CTsmpl::play()
{
    std::scoped_lock lock(_mutex);
    if ( _status == SMPL_STATUS_PLAYING )
        _stop(); //Rewind, clear flags

    _playedBytes = 0;
    _queuedBytes = 0;

    for ( AlBuffer &bf : _buffers )
    {
        if ( !bf.Used )
        {
            if ( !_fill_n_queue(&bf) ) //No data - don't try
                break;
        }
    }

    alCheck(alSourcePlay(_source));

    _status = SMPL_STATUS_PLAYING;
}

bool CTsmpl::isStopped()
{
    return _status == SMPL_STATUS_STOPPED;
}


WALStream::WALStream(waldev *dev):
    CTsmpl(dev, WRAP_AL_MUSSBUFF)
{
}

void WALStream::SetFormat(ALenum fmt, uint32_t freq)
{
    std::scoped_lock lock(_mutex);
    _freq = freq;
    _format = fmt;
}

void WALStream::Feed(const void *data, size_t sz, int32_t ts)
{
    std::scoped_lock lock(_mutex);
    _status = SMPL_STATUS_PLAYING;
    _endStreamed = false;

    _queue.emplace();
    _queue.back().TS = ts;
    const uint8_t *bytes = static_cast<const uint8_t *>(data);
    _queue.back().Samples.assign(bytes, bytes + sz);

    _dataLeft += sz;

}

size_t WALStream::_read(void *buf, size_t bufsz, int32_t *endTs)
{
    // Skip the consumed chunks: the queue may become empty here.
    while (!_queue.empty() && _bufPos >= _queue.front().Samples.size())
    {
        _bufPos = 0;
        _queue.pop();
    }

    if (_queue.empty())
    {
        _bufPos = 0;
        _dataLeft = 0;
        return 0;
    }

    int32_t ts = _queue.front().TS;
    if (ts >= 0)
        ts += BytesToMsec(_bufPos);

    size_t readed = 0;
    while( readed < bufsz && !_queue.empty() )
    {
        TSSamples &bf = _queue.front();

        size_t toRead = Common::MIN(bufsz - readed, bf.Samples.size() - _bufPos);
        memcpy(static_cast<uint8_t *>(buf) + readed, bf.Samples.data() + _bufPos, toRead);

        readed += toRead;
        _bufPos += toRead;
        _dataLeft -= toRead;

        ts = bf.TS;
        if (ts >= 0)
            ts += BytesToMsec(_bufPos);

        if (_bufPos >= bf.Samples.size())
        {
            _bufPos = 0;
            _queue.pop();
        }
    }

    if (_queue.empty())
        _dataLeft = 0;

    if (endTs)
        *endTs = ts;

    return readed;
}

void WALStream::_stop()
{
    CTsmpl::_stop();

    _queue = {};
    _bufPos = 0;
    _dataLeft = 0;
}

size_t WALStream::DataLeft()
{
    return _dataLeft;
}
