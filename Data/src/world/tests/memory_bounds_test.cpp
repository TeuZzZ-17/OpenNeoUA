#include "common/memstream.h"
#include "gui/font.h"
#include <cstdio>
// Exercise the colour-keyed 32-bit path from the December crash report.
static bool clippedTile()
{
    std::array<uint32_t, 4> pixels{1, 0, 3, 4};
    std::array<uint32_t, 24> output;
    output.fill(99);
    auto src = SDL_CreateSurfaceFrom(2, 2, SDL_PIXELFORMAT_RGBA32, pixels.data(), 8);
    auto dst = SDL_CreateSurfaceFrom(4, 4, SDL_PIXELFORMAT_RGBA32, output.data() + 4, 16);
    if (!src || !dst || !SDL_SetSurfaceColorKey(src, true, 0))
        return false;
    GFX::GFXEngine::DrawFill(src, Common::Rect(0,0,2,2), dst, Common::Rect(-1,-1,7,6));
    SDL_DestroySurface(src);
    SDL_DestroySurface(dst);
    for (size_t i = 0; i < output.size(); ++i)
    {
        const auto color = pixels[((i / 4) % 2) * 2 + (i + 1) % 2];
        const auto expected = i < 4 || i >= 20 || color == 0 ? 99 : color;
        if (output[i] != expected)
            return false;
    }
    return true;
}

int main()
{
    if (!clippedTile())
        return 2;
    Common::BlocksStream stream(4);
    stream.Write(Common::ByteArray{1,2,3,4,5});
    auto reader = stream.GetReader();
    const auto bytes = reader.Read(12);
    CmdStream cmd;
    FontUA::add_txt(&cmd, 100, 1, std::string(65540, 'a'));
    int32_t pos = 6;
    auto length = FontUA::get_u16(cmd, &pos);
    std::printf("history=%zu expected=5, encoded=%u actual=%zu\n",bytes.size(),length,cmd.size()-9);
    return bytes != Common::ByteArray{1,2,3,4,5} || !reader.Eof() || length != UINT16_MAX || cmd.size() != 9u + length;
}
