// GFXEngine: rendering back end (SDL_GPU, see gpu.h), render nodes, textures, 2D drawing.
// Split from this file:
//   gfx_text.cpp - GFXEngine text entries, location titles and font loading
//   gfx_device.cpp - GFXEngine device selection, palettes and tile maps
//   gfx_init.cpp - GFXEngine cursors, Init/Deinit, resolution and color effect settings
//   shared declarations: gfx_parts.h
#include "../fmtlib/printf.h"
#include "common/glyph_key.h"
#include <queue>
#include "gfx.h"
#include "common/utils.h"
#include "common/env.h"
#include "common/common.h"
#include "common/ini.h"
#include "../gui/root.h"
#include "nucleus/bitmap.h"
#include "nucleus/ilbm.h"
#include "nucleus/loaders.h"
#include "common/log.h"
#include "gui/font.h"
#include "inivals.h"
#include "gametime.h"
#include "framepacer.h"
#include "world/locations.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>
#include "system/gfx_parts.h"

namespace GFX {
GFXEngine GFXEngine::Instance;

int GFXEngine::can_srcblend;
int GFXEngine::can_destblend;
int GFXEngine::can_stippling;

const SDL_PixelFormatDetails *GFXEngine::_pixfmt = nullptr;
GPU::Format GFXEngine::_texFormat = GPU::Format::RGBA8;
bool GFXEngine::_staticInited = false;

// Vanilla palette effects only. OpenNeoUA custom slots 8..16 are loaded from
// nucleus.ini and intentionally have no hardcoded fallback color.
const std::array<vec3d, 8> GFXEngine::_clrEff
{   vec3d(1.0,  1.0,  1.0)
,   vec3d(1.21, 0.0,  0.29)
,   vec3d(0.13, 0.43, 2.17)
,   vec3d(0.0,  1.60, 1.60)
,   vec3d(1.0,  1.0,  1.0)
,   vec3d(0.57, 0.59, 0.59)
,   vec3d(1.4,  1.08,  1.12)
,   vec3d(0.3,  0.60, 0.7)};

std::vector<TGFXDeviceInfo> GFXEngine::_devices
{
    TGFXDeviceInfo("Opengl", "<primary>")
};

static bool ParseColorEffectRgb(std::string s, vec3d *out)
{
    s = StrTrim(s);
    if (s.empty() || !out)
        return false;

    std::vector<std::string> parts = Stok::Split(s, "|, \t");
    if (parts.size() != 3)
        return false;

    int component[3] = {0, 0, 0};
    for (int i = 0; i < 3; ++i)
    {
        try
        {
            size_t pos = 0;
            int value = std::stoi(parts[i], &pos, 10);
            if (pos != parts[i].size() || value < 0 || value > 255)
                return false;
            component[i] = value;
        }
        catch (...)
        {
            return false;
        }
    }

    *out = vec3d((double)component[0] / 255.0,
                 (double)component[1] / 255.0,
                 (double)component[2] / 255.0);
    return true;
}

bool TRenderNode::CompareSolid(TRenderNode *a, TRenderNode *b)
{
    if ( !a->Mesh )
        return true;

    if ( !b->Mesh )
        return false;

    return a->Tex < b->Tex;
}

bool TRenderNode::CompareTransparent(TRenderNode* a, TRenderNode* b)
{
    return a->Distance > b->Distance;
}

bool TRenderNode::IsTintTranslucent() const
{
    return Type == TYPE_MESH && Mesh
        && !(Flags & (RFLAGS_SKY | RFLAGS_ALPHABLEND | RFLAGS_LUMTRACY))
        && ColorMul.a < 1.0;
}

void TRenderNode::ExtractTintTranslucent(std::vector<TRenderNode *> &list, std::vector<TRenderNode *> &out)
{
    const size_t before = out.size();

    list.erase(std::remove_if(list.begin(), list.end(),
                              [&out](TRenderNode *node)
                              {
                                  if (!node || (node->Flags & RFLAGS_SHADOW_ONLY) || !node->IsTintTranslucent())
                                      return false;
                                  out.push_back(node);
                                  return true;
                              }),
               list.end());

    if (out.size() != before)
        std::stable_sort(out.begin(), out.end(), CompareTransparent);
}

bool TRenderParams::operator==(const TRenderParams &b)
{
    if (Flags != b.Flags)
        return false;

    if (Flags & RFLAGS_DYNAMIC_TEXTURE)
        return TexSource->IsSameRes( b.TexSource );

    return Tex == b.Tex;
}

void GFXEngine::StaticInit()
{
    if (_staticInited)
        return;

    _staticInited = true;

    // Surfaces keep the desktop's byte order; textures use the matching GPU format.
    const SDL_DisplayMode *curr = SDL_GetCurrentDisplayMode(SDL_GetPrimaryDisplay());
    switch(curr ? curr->format : SDL_PIXELFORMAT_UNKNOWN)
    {
        case SDL_PIXELFORMAT_XRGB8888:
        case SDL_PIXELFORMAT_ARGB8888:
            _pixfmt = SDL_GetPixelFormatDetails( SDL_PIXELFORMAT_ARGB8888 );
            _texFormat = GPU::Format::BGRA8;
            break;

        case SDL_PIXELFORMAT_XBGR8888:
        case SDL_PIXELFORMAT_ABGR8888:
        default:
            _pixfmt = SDL_GetPixelFormatDetails( SDL_PIXELFORMAT_ABGR8888 );
            _texFormat = GPU::Format::RGBA8;
            break;
    }
}

GFXEngine::GFXEngine()
{
    for(TileMap *&t : _tiles)
        t = nullptr;

    for(SDL_Color &c : _palette)
        c = {0, 0, 0, 0};

    _forcesoftcursor = 0;
    _field_38 = 0;
    _txt16bit = 0;
    _use_simple_d3d = 0;
    _disable_lowres = 0;
    _export_window_mode = 0;
    _flags = 0;

    _dither = 0;
    _filter = 0;
    _antialias = 0;
    _alpha = 255;
    _zbuf_when_tracy = 0;
    _colorkey = 0;

    _sceneBeginned = 0;

    _corrIW = _corrW = 1.0;
    _corrIH = _corrH = 1.0;

    _solidFont = true;

    _setFrustumClip(1.0f, WORLD_FAR_CLIP);

    _normClr = vec3d(1.0, 1.0, 1.0);
    _invClr = vec3d(0.0, 0.0, 0.0);
}

size_t GFXEngine::raster_func201(const Common::Line &l)
{
    sub_420EDC( Common::Line( _field_54c + l.x1
                            , _field_550 + l.y1
                            , _field_54c + l.x2
                            , _field_550 + l.y2),
                        _field_4.r,
                        _field_4.g,
                        _field_4.b,
                        _field_4.a );

    return 1;
}

size_t GFXEngine::raster_func202(rstr_arg204 *arg)
{
    Common::Rect r1;
    r1.left   = (arg->float4.left   + 1.0) * (arg->pbitm->width / 2);
    r1.top    = (arg->float4.top    + 1.0) * (arg->pbitm->height / 2);
    r1.right  = (arg->float4.right  + 1.0) * (arg->pbitm->width / 2);
    r1.bottom = (arg->float4.bottom + 1.0) * (arg->pbitm->height / 2);

    Common::Rect r2;
    r2.left   = _field_554 * (arg->float14.left   + 1.0);
    r2.top    = _field_558 * (arg->float14.top    + 1.0);
    r2.right  = _field_554 * (arg->float14.right  + 1.0);
    r2.bottom = _field_558 * (arg->float14.bottom + 1.0);

    SDL_Rect src = r1;
    SDL_Rect dst = r2;

    SDL_BlitSurfaceScaled(arg->pbitm->swTex, &src, Screen(), &dst, SDL_SCALEMODE_NEAREST);

    return 1;
}

size_t GFXEngine::BlitPixelRect(ResBitmap *pbitm, Common::Rect r1, Common::Rect r2, uint8_t opacity)
{
    if ( !pbitm || !pbitm->swTex || r1.IsEmpty() || r2.IsEmpty() )
        return 0;

    if ( _clip.IsIntersects(r2) )
    {
        if ( r2.left < _clip.left )
        {
            r1.left += (_clip.left - r2.left) * r1.Width() / r2.Width();
            r2.left = _clip.left;
        }

        if ( r2.right > _clip.right )
        {
            r1.right += (_clip.right - r2.right) * r1.Width() / r2.Width();
            r2.right = _clip.right;
        }

        if ( r2.top < _clip.top )
        {
            r1.top += (_clip.top - r2.top) * r1.Height() / r2.Height();
            r2.top = _clip.top;
        }

        if ( r2.bottom > _clip.bottom )
        {
            r1.bottom += (_clip.bottom - r2.bottom) * r1.Height() / r2.Height();
            r2.bottom = _clip.bottom;
        }

        SDL_Rect src = r1;
        SDL_Rect dst = r2;
        if (opacity == 255)
        {
            SDL_BlitSurfaceScaled(pbitm->swTex, &src, Screen(), &dst, SDL_SCALEMODE_NEAREST);
            return 1;
        }

        uint8_t oldOpacity = 255;
        SDL_BlendMode oldBlendMode = SDL_BLENDMODE_NONE;
        SDL_GetSurfaceAlphaMod(pbitm->swTex, &oldOpacity);
        SDL_GetSurfaceBlendMode(pbitm->swTex, &oldBlendMode);
        SDL_SetSurfaceAlphaMod(pbitm->swTex, opacity);
        SDL_SetSurfaceBlendMode(pbitm->swTex, SDL_BLENDMODE_BLEND);
        SDL_BlitSurfaceScaled(pbitm->swTex, &src, Screen(), &dst, SDL_SCALEMODE_NEAREST);
        SDL_SetSurfaceAlphaMod(pbitm->swTex, oldOpacity);
        SDL_SetSurfaceBlendMode(pbitm->swTex, oldBlendMode);
    }

    return 1;
}

size_t GFXEngine::raster_func204(rstr_arg204 *arg)
{
    Common::Rect r1;
    r1.left   = (arg->float4.left   + 1.0) * (arg->pbitm->width / 2);
    r1.top    = (arg->float4.top    + 1.0) * (arg->pbitm->height / 2);
    r1.right  = (arg->float4.right  + 1.0) * (arg->pbitm->width / 2);
    r1.bottom = (arg->float4.bottom + 1.0) * (arg->pbitm->height / 2);

    Common::Rect r2;
    r2.left   = _field_554 * (arg->float14.left   + 1.0);
    r2.top    = _field_558 * (arg->float14.top    + 1.0);
    r2.right  = _field_554 * (arg->float14.right  + 1.0);
    r2.bottom = _field_558 * (arg->float14.bottom + 1.0);

    return BlitPixelRect(arg->pbitm, r1, r2, arg->opacity);
}

// Copies the render states the standard shader reads into its uniforms. Pipeline
// states (blend, depth, colour writes) are taken by each draw from _states.
void GFXEngine::SetRenderStates(int setAll)
{
    const GfxStates &s = (setAll < 2) ? _states : _lastStates;

    _stdParams.Textured = s.Tex ? 1 : 0;
    _stdParams.Flat = s.Shaded ? 0 : 1;
    _stdParams.ATest = s.AlphaTest ? 1 : 0;

    if (s.Fog)
    {
        _stdParams.Fog = 1.0;
        _stdParams.FogStart = s.FogStart;
        _stdParams.FogLength = s.FogLength;
        _stdParams.FogStrength = s.FogStrength;
        _stdParams.FogColor[0] = s.FogColor.r;
        _stdParams.FogColor[1] = s.FogColor.g;
        _stdParams.FogColor[2] = s.FogColor.b;
        _stdParams.FogColor[3] = 1.0;
    }
    else
        _stdParams.Fog = 0.0;

    if (s.AFog)
    {
        _stdParams.AFog = (float)s.AFog;
        _stdParams.AFogStart = s.AFogStart;
        _stdParams.AFogLength = s.AFogLength;
        _stdParams.AFogStrength = s.AFogStrength;
        _stdParams.AtmosphereColor[0] = s.AFogColor.r;
        _stdParams.AtmosphereColor[1] = s.AFogColor.g;
        _stdParams.AtmosphereColor[2] = s.AFogColor.b;
        _stdParams.AtmosphereColor[3] = 1.0;
    }
    else
        _stdParams.AFog = 0.0;

    if (setAll < 2)
        _lastStates = _states;
}

GPU::DrawState GFXEngine::StdDrawState(GPU::Layout layout) const
{
    GPU::DrawState state;
    state.program = _states.Prog;
    state.layout = layout;
    state.blend = _states.AlphaBlend;
    state.src = _states.SrcBlend;
    state.dst = _states.DstBlend;
    state.depthTest = _states.DepthTest;
    state.depthWrite = _states.Zwrite;
    state.colorWrite = _colorWrite;
    return state;
}

static bool IsFactionAccentTextSource(uint8_t r, uint8_t g, uint8_t b)
{
    // The original gameplay/menu accent text is cyan/azure. Remap only that
    // chromatic family; authored white, grey and other semantic colours remain
    // untouched.
    return g >= 80 && b >= 80 &&
           g >= r + 18 && b >= r + 18 &&
           std::abs((int)g - (int)b) <= 96;
}

void GFXEngine::ProcessDrawSeq(const CmdStream &drawSeq, const CmdIncludes *includes,
                               const SDL_Color *uiAccent)
{
    struct CmdStkEntr
    {
        const CmdStream &seq;
        const int32_t pos;
    };

    int v11;

    if (!Screen())
        return;
    const int bytesPerColor = SDL_BYTESPERPIXEL(Screen()->format);
    if (bytesPerColor <= 0)
        return;

    int32_t curPos = 0;
    const CmdStream *curStream = &drawSeq;

    int w_pixels = Screen()->pitch / bytesPerColor;
    TileMap *tile = nullptr;
    uint8_t tileId = 0;
    uint8_t opacity = 255;

    int x_out = 0;
    int y_out = 0;

    int x_out_txt = 0;
    int y_out_txt = 0;
    int txt_flag = 0;

    int y_pos_line = 0;
    int x_pos_line = 0;

    const Common::Point drawResolution = _virtualUiPass ? _virtualUiResolution : _resolution;
    int halfWidth = drawResolution.x / 2;
    int halfHeight = drawResolution.y / 2;

    int line_width = 0;
    int line_height = 0;

    //if v11 = 0 - clone first column of tile  (count = line_width)
    //if v11 = 1 - normal copy of tile
    v11 = 1;

    int x_off = 0;
    int y_off = 0;

    std::stack<CmdStkEntr> Stack;

    while ( true )
    {
        if (static_cast<size_t>(curPos) >= curStream->size())
            return;
        uint32_t v13 = FontUA::get_u8(*curStream, &curPos);
        // Opcode 25 carries a wide glyph without changing legacy byte commands.
        if (!v13 && curPos < (int32_t)curStream->size() && (*curStream)[curPos] == 25)
        {
            if (curStream->size() - curPos < 5)
                return;
            ++curPos;
            v13 = (uint32_t)FontUA::get_u16(*curStream, &curPos) << 16;
            v13 |= FontUA::get_u16(*curStream, &curPos);
        }

        if ( v13 )
        {
            if (!tile || !tile->img)
                return;
            const Common::PointRect &chrr = tile->Glyph(v13);

            int cpy_width;

            if ( line_width )
                cpy_width = line_width - x_off;
            else
                cpy_width = chrr.w - x_off;

            int cpy_height = line_height - y_off;

            Common::Rect dstR(x_out, y_out, x_out + cpy_width, y_out + cpy_height);

            Common::Rect srcR;
            srcR.left = chrr.x + x_off;
            srcR.top = chrr.y + y_off;
            srcR.bottom = chrr.y + y_off + cpy_height;

            if (v11)
                srcR.right = chrr.x + x_off + cpy_width;
            else
                srcR.right = chrr.x + x_off + 1;

            SDL_Surface *source = tile->Page(v13);
            // TYPE_NS also contains unit icons and health bars. Only its frame
            // glyphs belong to the UI theme; the other symbols keep their colours.
            const bool squadFrameGlyph = tileId == 28 &&
                (v13 == '?' || v13 == '$' || v13 == '%' || v13 == '&' ||
                 v13 == '/' || v13 == '=' || v13 == '{' || v13 == '}');
            // Accent surfaces are built from the main page only.
            if (uiAccent && source == tile->img->GetSwTex() && (IsUiAccentTileset(tileId) || squadFrameGlyph))
                source = GetUiAccentSurface(source, *uiAccent, tileId);
            if (opacity == 255)
                DrawFill(source, srcR, Screen(), dstR);
            else
                DrawFillAlpha(source, srcR, Screen(), dstR, opacity);

            line_width = 0;
            x_off = 0;
            x_out += cpy_width;
            v11 = 1;
        }
        else // 0
        {
            if (static_cast<size_t>(curPos) >= curStream->size())
                return;
            const auto opcode = FontUA::get_u8(*curStream, &curPos);
            // Fixed payload bytes per opcode. Text has a separate length below.
            static constexpr uint8_t payload[] = {
                0, 2, 2, 2, 2, 2, 2, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 6, 0, 2, 2, 6, 0, 2
            };
            if (opcode >= std::size(payload) || curStream->size() - curPos < payload[opcode])
                return;
            if (!tile && ((opcode >= 1 && opcode <= 4) || opcode == 7 || opcode == 18))
                return;

            switch ( opcode )
            {
            case 0: // End

                if (Stack.empty())
                {
                    DrawScreenText();
                    return;
                }

                curPos = Stack.top().pos;
                curStream = &Stack.top().seq;

                Stack.pop();
                break;

            case 1: // x pos from center
                x_out = halfWidth + FontUA::get_s16(*curStream, &curPos);
                x_pos_line = x_out;

                y_pos_line = y_out;
                y_off = 0;

                line_height = tile->h;
                break;

            case 2: // y pos from center
                y_out = halfHeight + FontUA::get_s16(*curStream, &curPos);
                x_pos_line = x_out;

                y_pos_line = y_out;
                y_off = 0;

                line_height = tile->h;
                break;

            case 3: //xpos
                x_out = FontUA::get_s16(*curStream, &curPos);
                if ( x_out < 0 )
                    x_out += w_pixels;

                x_pos_line = x_out;
                y_pos_line = y_out;

                line_height = tile->h;
                y_off = 0;
                break;

            case 4: //ypos
                y_out = FontUA::get_s16(*curStream, &curPos);
                if ( y_out < 0 )
                    y_out += drawResolution.y;

                x_pos_line = x_out;
                y_pos_line = y_out;

                line_height = tile->h;
                y_off = 0;
                break;

            case 5: //add to x pos
                x_out += FontUA::get_s16(*curStream, &curPos);
                break;

            case 6: //add to y pos
                y_out += FontUA::get_s16(*curStream, &curPos);
                break;

            case 7: //next line
                y_out = (line_height - y_off) + y_pos_line;
                y_pos_line = y_out;
                x_out = x_pos_line;

                y_off = 0;
                line_height = tile->h;
                break;

            case 8: // Select tileset
                tileId = FontUA::get_u8(*curStream, &curPos);
                tile = _tiles[tileId];
                break;

            case 9: // Include another cmdlist source
            {
                const auto index = FontUA::get_u8(*curStream, &curPos);
                if (!includes || index >= includes->size() || !(*includes)[index] ||
                    Stack.size() >= includes->size())
                    return;
                Stack.push( {*curStream, curPos} );
                curPos = 0;
                curStream = (*includes)[index];
            }
            break;

            case 10:
                line_width = FontUA::get_u8(*curStream, &curPos);

                v11 = 0;
                x_off = 0;

                break;

            case 11:

                line_width = FontUA::get_u8(*curStream, &curPos);

                v11 = 0;
                x_off = 0;

                line_width -= (x_out - x_pos_line);
                break;

            case 12: // Set x offset
                x_off = FontUA::get_u8(*curStream, &curPos);
                break;

            case 13: // Set x width
                line_width = FontUA::get_u8(*curStream, &curPos);
                break;

            case 14: // Set y offset
                y_off = FontUA::get_u8(*curStream, &curPos);
                break;

            case 15: // Set y height
                line_height = FontUA::get_u8(*curStream, &curPos);
                break;

            case 16: // Full reset tileset
                tileId = FontUA::get_u8(*curStream, &curPos);
                tile = _tiles[tileId];
                if (!tile)
                    return;
                line_height = tile->h;
                y_off = 0;
                break;

            case 17:
                line_width = FontUA::get_s16(*curStream, &curPos);
                v11 = 0;
                x_off = 0;
                line_width -= (x_out - x_pos_line);
                break;

            case 18: // Add text
            {
                int block_width = FontUA::get_s16(*curStream, &curPos);
                int flag = txt_flag | FontUA::get_u16(*curStream, &curPos);

                const auto sz = FontUA::get_u16(*curStream, &curPos);
                if (curStream->size() - curPos <= sz || (*curStream)[curPos + sz] != 0)
                    return;

                std::string txt;
                txt.assign(reinterpret_cast<const char *>(curStream->data()) + curPos, sz);

                curPos += sz + 1;
                AddScreenText(txt, x_out_txt, y_out_txt, block_width, tile->h, flag);
            }
            break;

            case 19: // Copy current x/y pos for text output
                x_out_txt = x_out;
                y_out_txt = y_out;
                break;

            case 20: // Add txtout flag
                txt_flag |= FontUA::get_u16(*curStream, &curPos);
                break;

            case 21: // Delete txtout flag
                txt_flag &= ~(FontUA::get_u16(*curStream, &curPos));
                break;

            case 22: // set colour for font, with selective faction accent
            {
                int r = FontUA::get_u16(*curStream, &curPos);
                int g = FontUA::get_u16(*curStream, &curPos);
                int b = FontUA::get_u16(*curStream, &curPos);

                if ( uiAccent && IsFactionAccentTextSource((uint8_t)r,
                                                           (uint8_t)g,
                                                           (uint8_t)b) )
                {
                    r = uiAccent->r;
                    g = uiAccent->g;
                    b = uiAccent->b;
                }

                AddScreenText("", r, g, b, 0, 0x20);
            }
            break;

            case 24: // set tile opacity
                opacity = FontUA::get_u16(*curStream, &curPos);
                break;
            }
        }
    }
}

void GFXEngine::raster_func210(const Common::FRect &arg)
{
    _clip = Common::Rect(   (arg.left + 1.0) * (_field_554 + -1.0),
                            (arg.top + 1.0) * (_field_558 + -1.0),
                            (arg.right + 1.0) * (_field_554 + -1.0),
                            (arg.bottom + 1.0) * (_field_558 + -1.0) );
    }

void GFXEngine::raster_func211(const Common::Rect &arg)
{
    _clip = Common::Rect(   _field_54c + arg.left,
                            _field_550 + arg.top,
                            _field_54c + arg.right,
                            _field_550 + arg.bottom );
}

void GFXEngine::BeginScene()
{
    SetRenderStates(2);

    SetProjectionMatrix( _frustum );
    SetModelViewMatrix( mat4x4f() );

    _sceneBeginned = 1;
}

// Draw transparent
void GFXEngine::EndScene()
{
    _sceneBeginned = 0;

    _renderSkyBoxList.clear();
    _renderSolidList.clear();
    _renderZeroTracyList.clear();
    _renderLumaTracyList.clear();
    _renderTintBlendList.clear();
    _renderDecalList.clear();
    _frameLightCount = 0;
    _frameEffects = TFrameEffects();

    _renderNodesCache.Rewind();
}

size_t GFXEngine::raster_func217(SDL_Color color)
{
    _field_4 = color;

    return 0;
}

void GFXEngine::raster_func218(rstr_218_arg *arg)
{
    Common::Rect sRect( (arg->rect1.left + 1.0) * (arg->bitm_intern->width / 2),
                        (arg->rect1.top + 1.0) * (arg->bitm_intern->height / 2),
                        (arg->rect1.right + 1.0) * (arg->bitm_intern->width / 2),
                        (arg->rect1.bottom + 1.0) * (arg->bitm_intern->height / 2) );

    Common::Rect dRect( (arg->rect2.left + 1.0) * _field_554,
                        (arg->rect2.top + 1.0) * _field_558,
                        (arg->rect2.right + 1.0) * _field_554,
                        (arg->rect2.bottom + 1.0) * _field_558 );

    BlitScaleMasked(arg->bitm_intern->swTex, sRect, arg->bitm_intern2->swTex, arg->flg, Screen(), dRect);
}

void GFXEngine::raster_func221(const Common::Rect &arg)
{
    _inverseClip.left = _field_54c + arg.left;
    _inverseClip.top = _field_550 + arg.top;
    _inverseClip.right = _field_54c + arg.right;
    _inverseClip.bottom = _field_550 + arg.bottom;
}

// Which graphics chip really got the window. On a machine with two of them SDL_GPU
// picks the dedicated Vulkan device (and main.cpp exports the driver hints), but a
// system setting can still override that, so say plainly what is in use: a slow
// chip explains far more frame drops than any game setting. Written on the first
// frame because the log files are emptied while the graphics are starting.
void GFXEngine::ReportGraphicsChip()
{
    if ( _graphicsChipReported )
        return;
    _graphicsChipReported = true;

    ReadGraphicsChip();
    ypa_log_out("Graphics chip in use: %s (%s)\n", _gpuRenderer.c_str(), _gpuApi.c_str());

    const bool integrated = _gpuIntegrated;

    if ( integrated )
    {
#ifdef _WIN32
        ypa_log_out("WARNING: this looks like a built-in graphics chip, which is much slower "
                    "than a graphics card.\n"
                    "         If this computer has one, choose it for OpenNeoUA.exe in "
                    "Settings, System, Display, Graphics, and pick High performance.\n");
#else
        // Both commands also choose the Vulkan device on Linux.
        ypa_log_out("WARNING: this looks like a built-in graphics chip, which is much slower "
                    "than a graphics card.\n"
                    "         If this computer has one, start the game with DRI_PRIME=1 "
                    "(AMD or Intel card) or with prime-run (NVIDIA card).\n");
#endif
    }
}

// Reads the device names once and decides whether the chip is built into the processor.
void GFXEngine::ReadGraphicsChip()
{
    if ( _graphicsChipRead )
        return;
    _graphicsChipRead = true;

    _gpuRenderer = GPU::DeviceName();
    _gpuApi = GPU::DriverName();

    std::string name = _gpuRenderer;
    for (char &letter : name)
        letter = (char)std::tolower((unsigned char)letter);

    // Intel Arc is a real graphics card: do not confuse it with an Intel chip
    // built into the processor.
    _gpuIntegrated =
        (name.find("arc") == std::string::npos) &&
        (name.find("intel") != std::string::npos ||
         name.find("uhd graphics") != std::string::npos ||
         name.find("hd graphics") != std::string::npos ||
         name.find("iris") != std::string::npos ||
         name.find("radeon(tm) graphics") != std::string::npos ||
         name.find("vega") != std::string::npos ||
         name.find("llvmpipe") != std::string::npos ||
         name.find("softpipe") != std::string::npos ||
         name.find("microsoft basic") != std::string::npos);
}

void GFXEngine::BeginFrame()
{
    ReportGraphicsChip();

    _physicalHairlines.clear();
    _physicalHairlinePending = false;
    setViewZoom(1.0f);
    SDL_FillSurfaceRect(Screen(), nullptr, SDL_MapSurfaceRGBA(Screen(), 0, 0, 0, 0) );

    Common::Point scrSz = System::GetResolution();

    if (_colorEffects)
    {
        // The window is cleared, then the 3D scene goes to its own target.
        GPU::SetTarget(GPU::BACKBUFFER, GPU::BACKBUFFER_DEPTH);
        GPU::Clear(true, true);
        CreateSceneTargets(scrSz);
        GPU::SetTarget(_sceneTex, _sceneDepth);
    }
    else
        GPU::SetTarget(GPU::BACKBUFFER, GPU::BACKBUFFER_DEPTH);

    GPU::SetViewport(0, 0, scrSz.x, scrSz.y);
    GPU::Clear(true, true);

    _states.Prog = _stdShaderProg;
    SetRenderStates(0);
}

void GFXEngine::EndFrame()
{
    // The optional atmospheric pass must process the 3D scene only. When it is
    // active, resolve the scene FBO before composing the software/HW UI even
    // with the legacy gfx.color_effects = 1 ordering. With the feature absent
    // or disabled, the original ordering remains byte-for-byte equivalent.
    const bool drawWorldBeforeUi = (_colorEffects > 1) || _atmosphereActive;

    if (_vhsFilterActive)
    {
        if (drawWorldBeforeUi)
        {
            GPU::SetTarget(GPU::BACKBUFFER, GPU::BACKBUFFER_DEPTH);
            DrawFBO();
        }

        Gui::Root::Instance.Draw(Screen());
        DrawScreenSurface();
        DrawVirtualUISurface();
        DrawPhysicalHairlines();
        Gui::Root::Instance.HwCompose();

        if (_colorEffects == 1 && !_atmosphereActive)
        {
            GPU::SetTarget(GPU::BACKBUFFER, GPU::BACKBUFFER_DEPTH);
            DrawFBO();
        }

        Common::Point scrSz = System::GetResolution();
        if (EnsureVhsFilterTexture(scrSz))
        {
            // The finished frame is copied, processed at the VHS size, then blended back.
            GPU::CopyTexture(GPU::BACKBUFFER, _vhsCopyTex);

            GPU::SetTarget(_vhsOutTex, 0);
            GPU::SetViewport(0, 0, _vhsOutTexSize.x, _vhsOutTexSize.y);
            GPU::Clear(true, false);
            DrawVhsEffect();

            GPU::SetTarget(GPU::BACKBUFFER, GPU::BACKBUFFER_DEPTH);
            GPU::SetViewport(0, 0, scrSz.x, scrSz.y);
            GPU::Clear(true, false);
            DrawVhsFilter();
        }

        GPU::Present();
        return;
    }
    else if (drawWorldBeforeUi)
    {
        GPU::SetTarget(GPU::BACKBUFFER, GPU::BACKBUFFER_DEPTH);
        DrawFBO();
    }

    Gui::Root::Instance.Draw(Screen());
    DrawScreenSurface();
    DrawVirtualUISurface();
    DrawPhysicalHairlines();
    Gui::Root::Instance.HwCompose();

    if (_colorEffects == 1 && !_vhsFilterActive && !_atmosphereActive)
    {
        GPU::SetTarget(GPU::BACKBUFFER, GPU::BACKBUFFER_DEPTH);
        DrawFBO();
    }

    GPU::Present();
}

void GFXEngine::SetColorEffectsPowers(const std::vector<ColorFx> &arg)
{
    if (arg.empty())
    {
        _normClr = vec3d(1.0, 1.0, 1.0);
        _invClr = vec3d(0.0, 0.0, 0.0);
        return;
    }

    _normClr = vec3d(0.0, 0.0, 0.0);
    _invClr = vec3d(0.0, 0.0, 0.0);
    bool applied = false;

    for (ColorFx fx : arg)
    {
        vec3d color;
        bool inverse = false;

        if (fx.Id >= 0 && fx.Id < (int)_clrEff.size())
        {
            color = _clrEff.at(fx.Id);
            inverse = (fx.Id == 4 || fx.Id == 5 || fx.Id == 7);
        }
        else if (fx.Id >= 8 && fx.Id < (int)_customClrEff.size() &&
                 _customClrEffDefined.at(fx.Id))
        {
            color = _customClrEff.at(fx.Id);
        }
        else
        {
            continue;
        }

        applied = true;
        if (inverse)
            _invClr += color * fx.Pwr;
        else
            _normClr += color * fx.Pwr;
    }

    // An undefined custom slot is a safe no-op, not a black-screen effect.
    if (!applied)
        _normClr = vec3d(1.0, 1.0, 1.0);
}

void GFXEngine::LoadCustomColorEffectsFromConfig()
{
    _customClrEff.fill(vec3d());
    _customClrEffDefined.fill(false);

    Common::Ini::Key *keys[] =
    {
        &System::IniConf::GfxColorEff8,
        &System::IniConf::GfxColorEff9,
        &System::IniConf::GfxColorEff10,
        &System::IniConf::GfxColorEff11,
        &System::IniConf::GfxColorEff12,
        &System::IniConf::GfxColorEff13,
        &System::IniConf::GfxColorEff14,
        &System::IniConf::GfxColorEff15,
        &System::IniConf::GfxColorEff16
    };

    for (int i = 0; i < 9; ++i)
    {
        const int slot = 8 + i;
        const std::string value = keys[i]->Get<std::string>();
        if (value.empty())
            continue;

        vec3d color;
        if (!ParseColorEffectRgb(value, &color))
        {
            ypa_log_out("WARNING: invalid custom palette color [gfx.color_eff[%d]=%s]; expected R_G_B with each component in 0..255. Slot disabled.\n",
                        slot, value.c_str());
            continue;
        }

        _customClrEff.at(slot) = color;
        _customClrEffDefined.at(slot) = true;
    }
}

bool GFXEngine::AllocTexture(ResBitmap *bitm)
{
    if (!bitm->swTex || bitm->hwTex)
        return true;

    SDL_Surface *source = bitm->swTex;
    SDL_Surface *converted = nullptr;
    if (source->format != _pixfmt->format)
    {
        converted = ConvertSDLSurface(source, _pixfmt->format);
        if (!converted)
            return false;
        source = converted;
    }

    // Mipmaps always made: only world meshes sample them, with gfx.mipmaps (RenderingMesh).
    bitm->hwTex = GPU::CreateTexture(source->w, source->h, _texFormat, GPU::USAGE_SAMPLED | GPU::USAGE_MIPMAPS);
    if (bitm->hwTex)
    {
        SDL_LockSurface(source);
        GPU::UploadTexture(bitm->hwTex, source->pixels, source->pitch);
        SDL_UnlockSurface(source);
    }

    if (converted)
        SDL_DestroySurface(converted);
    return bitm->hwTex != 0;
}

void GFXEngine::FreeTexture(ResBitmap *bitm)
{
    if ( !bitm->hwTex )
        return;

    // Ids are reused: forget the cached binding of the old texture.
    if ( _states.Tex == bitm->hwTex )
        _states.Tex = 0;
    if ( _lastStates.Tex == bitm->hwTex )
        _lastStates.Tex = 0;

    GPU::DestroyTexture(bitm->hwTex);
    bitm->hwTex = 0;
}

void GFXEngine::display_func271(IDVPair *stak)
{

}

void GFXEngine::SaveScreenshot(const std::string &screenName)
{
    auto fil = uaOpenFile(screenName + ".ppm", "wb");
    if (!fil.OK())
        return;

    std::vector<uint8_t> rgb;
    auto res = System::GetResolution();
    int w = res.x & ~1, h = res.y & ~1;
    if (!GPU::ReadLastFrameRGB(&rgb, &w, &h) || w <= 0 || h <= 0)
        return;

    const size_t stride = static_cast<size_t>(w) * 3;
    if (rgb.size() / stride < static_cast<size_t>(h))
        return;

    fil.printf("P6\n#YPA screenshot\n%d %d\n255\n", w, h);
    for (int y = h; y > 0; --y)
        if (fil.write(rgb.data() + stride * (y - 1), stride) != stride)
            break;
}

void GFXEngine::windd_func320(IDVPair *)
{
}

void GFXEngine::windd_func321(IDVPair *)
{
}

uint32_t GFXEngine::CursPix(uint8_t *data, int ofs, int bpp)
{
    switch (bpp)
    {
    case 1:
        return (data[ofs / 8] >> (7 - ofs % 8)) & 1;
    case 2:
        return (data[ofs / 4] >> ((3 - ofs % 4) << 1)) & 3;
    case 4:
        return (data[ofs / 2] >> ((1 - ofs % 2) << 2)) & 15;
    case 8:
        return data[ofs];
    case 16:
        return data[2 * ofs] | data[2 * ofs + 1] << 8;
    case 24:
        return data[3 * ofs] | data[3 * ofs + 1] << 8 | data[ 3 * ofs + 2] << 16;
    case 32:
        return data[4 * ofs] | data[4 * ofs + 1] << 8 | data[4 * ofs + 2] << 16 | data[4 * ofs + 3] << 24;
    }

    return 0;
}
}
