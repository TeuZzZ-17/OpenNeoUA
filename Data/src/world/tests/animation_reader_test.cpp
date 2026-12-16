#include "common/includes.h"
#include "nucleus/bmpAnm.h"
#include <cstring>
#include <span>

class AnimationInput final : public FSMgr::FileHandle
{
    std::span<const unsigned char> bytes;
public:
    explicit AnimationInput(std::span<const unsigned char> data) : bytes(data) {}
    bool OK() const override { return true; }
    size_t read(void *out, size_t count) override
    {
        count = std::min(count, bytes.size());
        std::memcpy(out, bytes.data(), count);
        bytes = bytes.subspan(count);
        return count;
    }
};

int main()
{
    ResBmpAnm anim;
    using Reader = NC_STACK_bmpanim;
    const unsigned char negative[]{255, 255};
    const unsigned char empty[]{0, 0};
    const unsigned char name[]{0, 3, 'a', 'b', 0};
    const unsigned char frame[]{0, 1, 0, 0, 0, 10, 0, 0, 0, 0};
    AnimationInput badName(negative), badList(negative), badCount(negative), zero(empty);
    if (Reader::ReadClassName(&badName, &anim) || Reader::ReadBitmapNames(&badList, &anim) ||
        Reader::ReadFrameData(&badCount, &anim) || Reader::ReadFrameData(&zero, &anim))
        return 1;
    AnimationInput goodName(name), shortName(std::span{name}.first(4));
    if (!Reader::ReadClassName(&goodName, &anim) || anim.ClassName != "ab" ||
        Reader::ReadClassName(&shortName, &anim))
        return 2;
    const unsigned char invalidCoords[]{0, 1, 255, 255};
    AnimationInput badCoords(invalidCoords);
    if (Reader::ReadTexCoords(&badCoords, &anim) || !anim.TexCoords.front().empty())
        return 6;
    AnimationInput missing(frame);
    if (Reader::ReadFrameData(&missing, &anim))
        return 3;
    anim.TexCoords.resize(1);
    anim.Bitmaps.resize(1); // Partial loads must also be safe to destroy.
    for (size_t n = 0; n < sizeof(frame); ++n)
    {
        AnimationInput truncated(std::span{frame}.first(n));
        if (Reader::ReadFrameData(&truncated, &anim))
            return 4;
    }
    NC_STACK_bitmap bitmap;
    anim.Bitmaps.front() = &bitmap;
    AnimationInput valid(frame);
    const bool loaded = Reader::ReadFrameData(&valid, &anim);
    anim.Bitmaps.front() = nullptr;
    if (!loaded || anim.FrameData.front().pBitmap != &bitmap || anim.FrameData.front().FrameTime != 10 ||
        anim.FrameData.front().pTexCoords != &anim.TexCoords.front())
        return 5;
    return 0;
}
