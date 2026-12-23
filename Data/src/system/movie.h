// Movie playback (FFmpeg).
#ifndef ENGINE_MOVIE_H_INCLUDED
#define ENGINE_MOVIE_H_INCLUDED

#include <memory>
#include <string>
#include <SDL3/SDL.h>

namespace System
{

class TMovie
{
private:
struct Context;

public:
    ~TMovie();

    void Init();
    void PlayMovie(const std::string &fname, int volume = 127);

private:
    TMovie();

    bool OpenFile(const std::string &fname);
    void Close();

    void ReadFrames();

    void ProcessFrame(uint32_t tm);
    void ProcessAudio();

    static bool EventsWatcher(void *, SDL_Event *event);

public:
    static TMovie Instance;
private:
    std::unique_ptr<Context> _ctx; // Only while a movie is open
};

static constexpr TMovie &Movie = TMovie::Instance;

}

#endif