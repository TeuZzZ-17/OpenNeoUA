// Keys of the font glyphs: one legacy byte, one UTF-8 character or U+XXXX.
#ifndef OPENNEOUA_GLYPH_KEY_H
#define OPENNEOUA_GLYPH_KEY_H

#include <cstdint>
#include <string>
#include <vector>

namespace GlyphKey
{
inline bool Valid(uint32_t value)
{
    return value <= 0x10ffff && !(value >= 0xd800 && value <= 0xdfff) && value != 0xfffd;
}

// Legacy single-byte keys keep their exact value. New keys use one UTF-8
// character or U+XXXX, which also represents script separators unambiguously.
inline bool Parse(const std::string &text, uint32_t &value, bool fontNumeric = false)
{
    if (text.empty()) return false;
    if ((text.size() > 2 && text[0] == 'U' && text[1] == '+') ||
        (fontNumeric && text.size() > 1 && text[0] == '#'))
    {
        const bool unicode = text[0] == 'U';
        const std::string digits = text.substr(unicode ? 2 : 1);
        if (digits.empty() || digits[0] == '-' || digits[0] == '+') return false;
        try
        {
            size_t used = 0;
            const unsigned long parsed = std::stoul(digits, &used, unicode ? 16 : 0);
            if (used != digits.size() || parsed > 0x10ffff || !Valid((uint32_t)parsed)) return false;
            value = (uint32_t)parsed;
            return true;
        }
        catch (...) { return false; }
    }
    const uint8_t first = (uint8_t)text[0];
    if (text.size() == 1 || first < 0x80)
    {
        value = first;
        return true;
    }
    const size_t count = first >= 0xc2 && first <= 0xdf ? 2 :
                         first >= 0xe0 && first <= 0xef ? 3 :
                         first >= 0xf0 && first <= 0xf4 ? 4 : 0;
    if (!count || text.size() != count) return false;
    uint32_t parsed = first & (0x7f >> count);
    for (size_t i = 1; i < count; ++i)
    {
        const uint8_t next = (uint8_t)text[i];
        if ((next & 0xc0) != 0x80) return false;
        parsed = (parsed << 6) | (next & 0x3f);
    }
    if (parsed < (count == 2 ? 0x80u : count == 3 ? 0x800u : 0x10000u) || !Valid(parsed)) return false;
    value = parsed;
    return true;
}

// Allow a UTF-8 script to use symbols from an unchanged Windows-1252 font.
inline uint32_t LegacyAlias(uint32_t value)
{
    static const uint32_t cp1252[32] = {
        0x20ac,0x81,0x201a,0x192,0x201e,0x2026,0x2020,0x2021,
        0x2c6,0x2030,0x160,0x2039,0x152,0x8d,0x17d,0x8f,
        0x90,0x2018,0x2019,0x201c,0x201d,0x2022,0x2013,0x2014,
        0x2dc,0x2122,0x161,0x203a,0x153,0x9d,0x17e,0x178
    };
    for (uint32_t i = 0; i < 32; ++i)
        if (cp1252[i] == value) return 0x80 + i;
    return value;
}

// type_icon may also name an image file below Data (.svg, .png, .ilbm, .iff). Each
// path gets its own key in Unicode plane 16, so every place that draws a type_icon
// glyph draws that file instead (TileMap resolves the key on first use).
constexpr uint32_t PathKeyFirst = 0x100000;
constexpr uint32_t PathKeyLast = 0x10fffd;

inline bool IsPathKey(uint32_t value)
{
    return value >= PathKeyFirst && value <= PathKeyLast;
}

inline bool SameText(const std::string &a, const std::string &b)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
    {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return false;
    }
    return true;
}

// "Data/Graphics\\x.svg" -> "Graphics/x.svg": forward slashes, no Data/ prefix.
inline std::string NormalizeIconPath(const std::string &text)
{
    size_t first = text.find_first_not_of(" \t\r\n");
    size_t last = text.find_last_not_of(" \t\r\n");
    std::string path = first == std::string::npos ? std::string() : text.substr(first, last - first + 1);
    for (char &ch : path)
        if (ch == '\\') ch = '/';
    if (path.size() > 5 && SameText(path.substr(0, 5), "data/"))
        path.erase(0, 5);
    return path;
}

// A file name with an image extension; single characters always stay glyph keys.
inline bool LooksLikeIconPath(const std::string &text)
{
    const std::string path = NormalizeIconPath(text);
    const size_t dot = path.find_last_of('.');
    if (path.size() < 2 || dot == std::string::npos || dot == 0 || dot + 1 >= path.size())
        return false;
    const std::string ext = path.substr(dot + 1);
    return SameText(ext, "svg") || SameText(ext, "png") || SameText(ext, "ilbm") || SameText(ext, "iff");
}

inline std::vector<std::string> &IconPaths()
{
    static std::vector<std::string> paths;
    return paths;
}

// Same path (any case or slash style) -> same key, for the whole session.
inline uint32_t RegisterIconPath(const std::string &text)
{
    const std::string path = NormalizeIconPath(text);
    std::vector<std::string> &paths = IconPaths();
    for (size_t i = 0; i < paths.size(); ++i)
        if (SameText(paths[i], path)) return PathKeyFirst + (uint32_t)i;
    if (paths.size() > PathKeyLast - PathKeyFirst) return 0;
    paths.push_back(path);
    return PathKeyFirst + (uint32_t)(paths.size() - 1);
}

// The file of a path key, empty for glyph keys.
inline const std::string &IconPath(uint32_t value)
{
    static const std::string none;
    if (!IsPathKey(value)) return none;
    const std::vector<std::string> &paths = IconPaths();
    const size_t index = value - PathKeyFirst;
    return index < paths.size() ? paths[index] : none;
}

// type_icon value: an image path or a glyph key (one character, U+XXXX).
inline bool ParseTypeIcon(const std::string &text, uint32_t &value)
{
    if (LooksLikeIconPath(text))
    {
        const uint32_t key = RegisterIconPath(text);
        if (!key) return false;
        value = key;
        return true;
    }
    return Parse(text, value);
}
}
#endif
