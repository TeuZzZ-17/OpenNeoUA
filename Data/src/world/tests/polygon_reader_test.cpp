#include "common/includes.h"
#include "nucleus/sklt.h"
#include "nucleus/IFFile.h"
#include <cstdio>

int skeleton_read_poly(NC_STACK_sklt *, IFFile *, UAskeleton::Data *);
int skeleton_read_pol2(NC_STACK_sklt *, IFFile *, UAskeleton::Data *);

class PolygonInput final : public IFFile
{
    std::vector<uint16_t> words;
    size_t index = 0;
public:
    explicit PolygonInput(std::vector<uint16_t> values) : words(std::move(values))
    {
        ctxStack.emplace_front(0, 0, words.size() * 2, 0);
    }
    uint16_t readU16B() override
    {
        if (index >= words.size())
        {
            _ReadERR = true;
            return 0;
        }
        ctxStack.front().position += 2;
        return words[index++];
    }
    int16_t readS16B() override { return static_cast<int16_t>(readU16B()); }
    int32_t readS32B() override
    {
        const uint32_t high = readU16B();
        return static_cast<int32_t>((high << 16) | readU16B());
    }
};

int main()
{
    UAskeleton::Data data;
    data.POO.resize(3);
    PolygonInput valid({0,1,2,65535}), valid2({0,1,3,0,1,2});
    PolygonInput bad({0,1,3,65535}), bad2({0,1,3,0,1,3}), short2({0,1,3,0,1});
    if (!skeleton_read_poly(nullptr,&valid,&data) || !skeleton_read_pol2(nullptr,&valid2,&data))
        return 1;
    const int a = skeleton_read_poly(nullptr,&bad,&data);
    const int b = skeleton_read_pol2(nullptr,&bad2,&data);
    const int c = skeleton_read_pol2(nullptr,&short2,&data);
    std::printf("invalid POLY=%d invalid POL2=%d truncated=%d\n",a,b,c);
    std::vector<uint16_t> tooMany(GFX_MAX_VERTEX + 1, 0);
    tooMany.push_back(65535);
    PolygonInput overflow(tooMany), overflow2({0,1,GFX_MAX_VERTEX + 1});
    return a || b || c || skeleton_read_poly(nullptr,&overflow,&data) ||
           skeleton_read_pol2(nullptr,&overflow2,&data);
}
