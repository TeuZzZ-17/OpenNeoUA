// OpenAL wrapper (waldev): audio device, buffers and sources.
#ifndef WRAP_AL_H_INCLUDED
#define WRAP_AL_H_INCLUDED

#include <atomic>
#include <list>
#include <memory>
#include <mutex>
#include <vector>
#include <queue>
#if defined(__APPLE__) && defined(__MACH__)
#include <OpenAL/al.h>
#include <OpenAL/alc.h>
#else
#include <AL/al.h>
#include <AL/alc.h>
#endif

#include <SDL3/SDL_thread.h>

#define OV_EXCLUDE_STATIC_CALLBACKS
#include <vorbis/vorbisfile.h>

#include "system/fsmgr.h"

class waldev;

class CTsmpl
{
    friend class waldev;

protected:
    struct AlBuffer
    {
        ALuint ID = 0;
        std::vector<uint8_t> Samples;
        bool Used = false;
        size_t Size = 0;
        int32_t TS = -1; //Timestamp on end of buffer
    };

public:
    virtual ~CTsmpl();
    CTsmpl(const CTsmpl &) = delete;
    CTsmpl &operator=(const CTsmpl &) = delete;

    virtual void update();

    void loop_count(int loops);
    void volume(int vol);
    void setMasterVolume(int vol);
    void play();
    void stop();
    void reset();
    void playback_rate(int newfreq);
    void playback_scale(float scale);
    void pause(bool paused);
    void pan(int pan);

    void EOS_callback( void (*func)(void *) );

    bool isStopped();


    enum SMPL_STATUS
    {
        SMPL_STATUS_STOPPED = 0,
        SMPL_STATUS_PLAYING = 1,
        SMPL_STATUS_PAUSED  = 2
    };

    size_t BuffersCapacity() const;

    uint32_t BuffersTime() const;
    int32_t GetTS() const;
    bool IsValid() const { return _source != 0; }

protected:
    CTsmpl(waldev *dev, size_t bufsz);
    virtual size_t _read(void *buf, size_t bufsz, int32_t *endTs) = 0;
    virtual void _rewind() = 0;
    virtual void _stop(); //Non-blocable stop
    virtual void _reset();

    void _clearQueue();
    bool _fill_n_queue( AlBuffer *buf );

    uint32_t BytesToMsec(uint32_t bytes) const;

    const waldev *_device;

    ALuint _source = 0;
    std::vector<AlBuffer> _buffers;

    ALenum _format = AL_FORMAT_STEREO16;
    int _freq = 44100;

    std::recursive_mutex _mutex;
    std::atomic_int _status{SMPL_STATUS_STOPPED}; // Also read without the lock
    size_t _loops = 1;

    bool _endStreamed = false;

    ALfloat _cVolume = 1.0f;
    ALfloat _mVolume = 1.0f;

    uint64_t _queuedBytes = 0;
    uint64_t _playedBytes = 0;

    std::atomic_int32_t _TS{0}; // Also read without the lock

    const size_t _BufSZ;

    void (*_eosfunc)(void *) = nullptr;
};

class walsmpl: public CTsmpl
{
    friend waldev;

public:
    // The data is not copied: it must outlive the playback.
    void address(const void *start, size_t size, int freq, ALenum format);
    void position(size_t pos);

protected:
    walsmpl(waldev *dev);

    size_t _read(void *buf, size_t bufsz, int32_t *endTs) override;
    void _rewind() override;
    void _reset() override;

    const uint8_t *_start = nullptr;
    size_t _len = 0;
    size_t _pos = 0;
};



class walmus: public CTsmpl
{
    friend waldev;

public:
    ~walmus() override;

    bool open(const std::string &fname);

protected:
    walmus(waldev *dev);

    size_t _read(void *buf, size_t bufsz, int32_t *endTs) override;
    void _rewind() override;

    OggVorbis_File m_vorbis = {};
    FSMgr::FileHandlePtr hndl; // Set only while m_vorbis is open

    size_t len = 0;
};


class WALStream: public CTsmpl
{
    friend waldev;

private:
    struct TSSamples
    {
        int32_t TS = -1;
        std::vector<uint8_t> Samples;
    };

public:
    void SetFormat(ALenum fmt, uint32_t freq);
    void Feed(const void *data, size_t sz, int32_t ts = -1);

    size_t DataLeft();

protected:
    WALStream(waldev *dev);

    size_t _read(void *buf, size_t bufsz, int32_t *endTs) override;
    void _rewind() override {};
    void _stop() override;

    std::queue< TSSamples >_queue;
    size_t _bufPos = 0;
    std::atomic_size_t _dataLeft{0}; // Also read without the lock
};


class waldev
{
public:
    waldev();
    ~waldev();

    bool inited();

    walsmpl *newSample();
    walmus *createMusicPlayer();

    WALStream *CreateStream();

private:
    ALCdevice *dev = nullptr;
    ALCcontext *cont = nullptr;
    bool _inited = false;
    std::atomic_bool ende{false};

    std::list<std::unique_ptr<CTsmpl>> sample_list;

    template <typename T> T *AddSample(std::unique_ptr<T> smpl);

    bool update();

    static int _updateThread(void *data);

    std::recursive_mutex mutex;
    SDL_Thread *updateThread = nullptr;
};

#endif
