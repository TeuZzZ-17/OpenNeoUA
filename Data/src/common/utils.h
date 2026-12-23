// General helpers: string handling, byte swapping, file helpers used all over the engine.
#ifndef UTILS_H_INCLUDED
#define UTILS_H_INCLUDED

#include <math.h>
#include <stdint.h>
#include <string.h>
#include <regex>
#include <string>
#include <vector>

inline constexpr double C_2PI = 6.28318530717958647693;
inline constexpr double C_PI = 3.14159265358979323846;
inline constexpr double C_PI_2 = 1.57079632679489661923;
inline constexpr double C_PI_180 = 0.01745329251994329577;

#include "system/fsmgr.h"

constexpr uint32_t SWAP32(uint32_t v)
{
    return (v >> 24) | (v << 24) | ((v >> 8) & 0xFF00) | ((v << 8) & 0xFF0000);
}

// Big endian chunk id of the IFF files. Not called MKTAG: FFmpeg has a macro with
// that name and the opposite byte order, and its AVERROR_EOF depends on it.
constexpr uint32_t ChunkTag(char a, char b, char c, char d)
{
    return (uint32_t)(uint8_t)a << 24 | (uint32_t)(uint8_t)b << 16 | (uint32_t)(uint8_t)c << 8 | (uint32_t)(uint8_t)d;
}

inline constexpr uint32_t TAG_FORM   = ChunkTag('F','O','R','M');
inline constexpr uint32_t TAG_NONE   = ChunkTag(' ',' ',' ',' ');
inline constexpr uint32_t TAG_NAME   = ChunkTag('N','A','M','E');
inline constexpr uint32_t TAG_ROOT   = ChunkTag('R','O','O','T');
inline constexpr uint32_t TAG_CIBO   = ChunkTag('C','I','B','O');
inline constexpr uint32_t TAG_NAM2   = ChunkTag('N','A','M','2');
inline constexpr uint32_t TAG_OTL2   = ChunkTag('O','T','L','2');
inline constexpr uint32_t TAG_ILBM   = ChunkTag('I','L','B','M');
inline constexpr uint32_t TAG_VBMP   = ChunkTag('V','B','M','P');
inline constexpr uint32_t TAG_BMHD   = ChunkTag('B','M','H','D');
inline constexpr uint32_t TAG_HEAD   = ChunkTag('H','E','A','D');
inline constexpr uint32_t TAG_CMAP   = ChunkTag('C','M','A','P');
inline constexpr uint32_t TAG_BODY   = ChunkTag('B','O','D','Y');
inline constexpr uint32_t TAG_STRC   = ChunkTag('S','T','R','C');
inline constexpr uint32_t TAG_ADE    = ChunkTag('A','D','E',' ');
inline constexpr uint32_t TAG_ADES   = ChunkTag('A','D','E','S');
inline constexpr uint32_t TAG_KIDS   = ChunkTag('K','I','D','S');
inline constexpr uint32_t TAG_SKLC   = ChunkTag('S','K','L','C');
inline constexpr uint32_t TAG_TYPE   = ChunkTag('T','Y','P','E');
inline constexpr uint32_t TAG_POOL   = ChunkTag('P','O','O','L');
inline constexpr uint32_t TAG_POO2   = ChunkTag('P','O','O','2');
inline constexpr uint32_t TAG_POLY   = ChunkTag('P','O','L','Y');
inline constexpr uint32_t TAG_POL2   = ChunkTag('P','O','L','2');
inline constexpr uint32_t TAG_SENS   = ChunkTag('S','E','N','S');
inline constexpr uint32_t TAG_SEN2   = ChunkTag('S','E','N','2');
inline constexpr uint32_t TAG_SKLT   = ChunkTag('S','K','L','T');
inline constexpr uint32_t TAG_EMRS   = ChunkTag('E','M','R','S');
inline constexpr uint32_t TAG_EMBD   = ChunkTag('E','M','B','D');
inline constexpr uint32_t TAG_OBJT   = ChunkTag('O','B','J','T');
inline constexpr uint32_t TAG_CLID   = ChunkTag('C','L','I','D');
inline constexpr uint32_t TAG_AREA   = ChunkTag('A','R','E','A');
inline constexpr uint32_t TAG_ATTS   = ChunkTag('A','T','T','S');
inline constexpr uint32_t TAG_OLPL   = ChunkTag('O','L','P','L');
inline constexpr uint32_t TAG_AMSH   = ChunkTag('A','M','S','H');
inline constexpr uint32_t TAG_BASE   = ChunkTag('B','A','S','E');
inline constexpr uint32_t TAG_WAVE   = ChunkTag('W','A','V','E');
inline constexpr uint32_t TAG_RIFF   = ChunkTag('R','I','F','F');
inline constexpr uint32_t TAG_data   = ChunkTag('d','a','t','a');
inline constexpr uint32_t TAG_fmt    = ChunkTag('f','m','t',' ');
inline constexpr uint32_t TAG_MC2    = ChunkTag('M','C','2',' ');
inline constexpr uint32_t TAG_BANI   = ChunkTag('B','A','N','I');
inline constexpr uint32_t TAG_VANM   = ChunkTag('V','A','N','M');
inline constexpr uint32_t TAG_DATA   = ChunkTag('D','A','T','A');
inline constexpr uint32_t TAG_PTCL   = ChunkTag('P','T','C','L');
inline constexpr uint32_t TAG_FRAM   = ChunkTag('F','R','A','M');
inline constexpr uint32_t TAG_FINF   = ChunkTag('F','I','N','F');
inline constexpr uint32_t TAG_OINF   = ChunkTag('O','I','N','F');
inline constexpr uint32_t TAG_AINF   = ChunkTag('A','I','N','F');
inline constexpr uint32_t TAG_MODE   = ChunkTag('M','O','D','E');
inline constexpr uint32_t TAG_SEQN   = ChunkTag('S','E','Q','N');
inline constexpr uint32_t TAG_SINF   = ChunkTag('S','I','N','F');
inline constexpr uint32_t TAG_FLSH   = ChunkTag('F','L','S','H');

template <typename T>
constexpr auto POW2(T x)
{
    return x * x;
}

int read_yes_no_status(const std::string &file, int result);

#ifndef strnicmp
int strnicmp (const char *s1, const char *s2, size_t n);
#endif

uint32_t fileCrc32(const std::string &filename, uint32_t _crc = 0);

void dprintf(const char *fmt, ...);

int dround(float val);
int dround(double val);

uint32_t profiler_begin();
uint32_t profiler_end(uint32_t prev);

FSMgr::FileHandlePtr uaOpenFileAlloc(const std::string &src_path, const std::string &mode);
FSMgr::FileHandle uaOpenFile(const std::string &src_path, const std::string &mode);
FSMgr::DirIter uaOpenDir(const std::string &dir);

bool uaDeleteFile(const std::string &path);
bool uaDeleteDir(const std::string &path);
bool uaCreateDir(const std::string &path);
bool uaFileExist(const std::string &path);
std::string uaDataFirstNucleusIniPath();
std::string uaDataFirstOpenNeoUAIniPath();
// Organized SET reads prefer Data/Sets/SetN and fall back to legacy Data/SetN per resource.
std::string uaSetDirectoryOrganizedPath(const std::string &path);
std::string uaSetDirectoryResolvedReadPath(const std::string &path, bool directory = false);
std::string uaDataFirstResolvedReadPath(const std::string &path);
std::string uaDataFirstResolvedWritePath(const std::string &path);
// Canonical OpenNeoUA external paths begin with Data/. Legacy Data-relative
// paths can still be normalized for backward compatibility.
bool uaNormalizeDataAssetPath(const std::string &path, std::string *normalized,
                              bool allowLegacyRelative = true);
std::vector<std::string> uaDataFirstRootDirCandidates(const std::string &dirname);

inline double clp_asin(double x)
{
    if (!isfinite(x))
        return 0.0;
    if (x > 1.0)
        x = 1.0;
    else if (x < -1.0)
        x = -1.0;
    return asin(x);
}

inline double clp_acos(double x)
{
    if (!isfinite(x))
        return 0.0;
    if (x > 1.0)
        x = 1.0;
    else if (x < -1.0)
        x = -1.0;
    return acos(x);
}

inline double fSign(double x)
{
    if (x < 0.0)
        return -1.0;
    return 1.0;
}

// Deterministic 32-bit integer mixer (lowbias32): same output on every machine,
// so visual noise seeded from ids or game time never drifts between players.
inline uint32_t MixHash32(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

std::string correctSeparatorAndExt(std::string str);

int StriCmp(const std::string &a, const std::string &b);
// Shared boolean reader for every script, ini and save value: yes/true/on, no/false/off or a whole number
// (non-zero = true). Returns false when the text is none of these; StrGetBool then reads it as off.
bool StrParseBool(const std::string &str, bool *out);
bool StrGetBool(const std::string &str);
// Whole-string int32 reader (decimal, 0x hex or leading-0 octal, as std::stoll base 0).
// False on empty text, trailing characters or values outside int32.
bool StrParseInt32(const std::string &str, int32_t *out);
// Decimal number at the start of the text (trailing text is ignored); the fallback when there is none or it does not fit.
int32_t StrToInt32Or(const std::string &str, int32_t fallback);
// Copy of `str` without leading and trailing whitespace.
std::string StrTrim(const std::string &str);




class Stok
{
public:
    Stok(const std::string &in, const std::string &chars)
    {
        _buf = in;
        _chars = chars;
        _pos = 0;
    }

    Stok(const std::string &chars)
    {
        _buf.clear();
        _chars = chars;
        _pos = 0;
    }

    bool GetNext(std::string *word)
    {
        if (_buf.empty() || _pos >= _buf.size() || _pos == std::string::npos)
            return false;

        _pos = _buf.find_first_not_of(_chars, _pos);
        if (_pos == std::string::npos)
            return false;

        size_t next = _buf.find_first_of(_chars, _pos);

        if (next != std::string::npos)
            *word = _buf.substr(_pos, next - _pos);
        else
            *word = _buf.substr(_pos);

        _pos = _buf.find_first_not_of(_chars, next);
        return true;
    }

    bool GetNext(std::string *word, const std::string &chars)
    {
        _chars = chars;
        return GetNext(word);
    }

    Stok& operator=(const std::string &b)
    {
        _buf = b;
        _pos = 0;
        return *this;
    }

    /*** Only for one result ***/
    static std::string Fast(const std::string &str, const std::string &chars)
    {
        size_t pos = str.find_first_not_of(chars);
        if (pos == std::string::npos)
            return std::string();

        size_t next = str.find_first_of(chars, pos);

        if (next != std::string::npos)
            return str.substr(pos, next - pos);
        else
            return str.substr(pos);
    }

    static std::vector<std::string> Split(const std::string &str, const std::string &chars)
    {
        std::vector<std::string> result;

        Stok parse(str, chars);

        std::string val;
        while( parse.GetNext( &val ) )
            result.push_back(val);

        return result;
    }
private:
    std::string _buf;
    std::string _chars;
    size_t      _pos;
};

namespace Utils
{

inline void StringSetEnd(std::string *str, const std::string &chars)
{
    size_t line_end = str->find_first_of(chars);
    if (line_end != std::string::npos)
        str->erase(line_end);
}


inline uint16_t UL16Byte(const void *dat)
{
    const uint8_t *bytes = static_cast<const uint8_t *>(dat);
    return bytes[0] | (bytes[1] << 8);
}

inline uint32_t UL32Byte(const void *dat)
{
    const uint8_t *bytes = static_cast<const uint8_t *>(dat);
    return bytes[0] | (bytes[1] << 8) | (bytes[2] << 16) | (static_cast<uint32_t>(bytes[3]) << 24);
}

inline void ByteUL16(void *dat, uint16_t v)
{
    uint8_t *bytes = static_cast<uint8_t *>(dat);
    bytes[0] = v & 0xFF;
    bytes[1] = (v >> 8) & 0xFF;
}

inline void ByteUL32(void *dat, uint32_t v)
{
    (static_cast<uint8_t *>(dat))[0] = v & 0xFF;
    (static_cast<uint8_t *>(dat))[1] = (v >> 8) & 0xFF;
    (static_cast<uint8_t *>(dat))[2] = (v >> 16) & 0xFF;
    (static_cast<uint8_t *>(dat))[3] = (v >> 24) & 0xFF;
}

template <typename T>
const std::vector<T> IterateListCopy(std::list<T> &lst)
{
    std::vector<T> tmp;
    tmp.reserve(lst.size());
    tmp.assign(lst.begin(), lst.end());
    return tmp;
}

}

#endif // UTILS_H_INCLUDED
