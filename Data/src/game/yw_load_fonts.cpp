// Fonts, tile sets and icon loading.
#include "common/glyph_key.h"
// World helpers: base/level loading support, sky and miscellaneous ypaworld functions.
#include <inttypes.h>
#include <cctype>
#include <string.h>

#include "common/includes.h"
#include "system/movie.h"
#include "game/yw.h"
#include "game/yw_internal.h"
#include "gui/lstvw.h"
#include "gui/font.h"
#include "gui/button.h"
#include "platform/windp.h"
#include "common/env.h"
#include "nucleus/loaders.h"
#include "nucleus/ilbm.h"
#include "system/inivals.h"
#include "common/utils.h"

static std::string FontPageMakePngName(const std::string &bitmapName)
{
    std::string pngName = bitmapName;
    size_t dotPos = pngName.find_last_of('.');
    size_t sepPos = pngName.find_last_of("/\\");

    if ( dotPos != std::string::npos && (sepPos == std::string::npos || dotPos > sepPos) )
        pngName.resize(dotPos);

    pngName += ".PNG";
    return pngName;
}

static NC_STACK_bitmap *FontPageLoadImage(const std::string &bitmapName, bool disableShared)
{
    auto loadImage = [disableShared](const std::string &name) -> NC_STACK_bitmap *
    {
        IDVList attrs;
        attrs.Add(NC_STACK_rsrc::RSRC_ATT_NAME, std::string(name));

        if ( disableShared )
            attrs.Add(NC_STACK_rsrc::RSRC_ATT_TRYSHARED, (int32_t)0);

        attrs.Add(NC_STACK_bitmap::BMD_ATT_CONVCOLOR, (int32_t)1);
        attrs.Add(NC_STACK_ilbm::ATT_ALPHAPALETTE, (int32_t)0);

        return Utils::ProxyLoadImage(attrs);
    };

    std::string pngName = FontPageMakePngName(bitmapName);
    if ( !uaFileExist("rsrc:" + pngName) )
        return loadImage(bitmapName);

    NC_STACK_bitmap *pngImage = loadImage(pngName);

    if ( pngImage && pngImage->GetBitmap() && pngImage->GetSwTex() )
    {
        NC_STACK_bitmap *legacyImage = loadImage(bitmapName);
        if ( legacyImage && legacyImage->GetBitmap() && pngImage->GetBitmap() )
        {
            ResBitmap *pngBitmap = pngImage->GetBitmap();
            ResBitmap *legacyBitmap = legacyImage->GetBitmap();

            if ( pngBitmap->width != legacyBitmap->width || pngBitmap->height != legacyBitmap->height )
            {
                ypa_log_out("FontPageLoadImage(): PNG override %s size %dx%d differs from legacy %s size %dx%d.\n",
                            pngName.c_str(), pngBitmap->width, pngBitmap->height,
                            bitmapName.c_str(), legacyBitmap->width, legacyBitmap->height);
            }
        }

        if ( legacyImage )
            legacyImage->Delete();

        return pngImage;
    }

    if ( pngImage )
        pngImage->Delete();

    ypa_log_out("FontPageLoadImage(): PNG override %s exists but failed to load, falling back to %s.\n", pngName.c_str(), bitmapName.c_str());

    return loadImage(bitmapName);
}

// Reads the "key x y width" lines of a .FON (key = byte, #number or U+XXXX).
template <class Store>
static void FontReadGlyphs(FSMgr::FileHandle *fil, Store store)
{
    std::string buf;
    while ( fil->ReadLine(&buf) )
    {
        Utils::StringSetEnd(&buf, "\n\r");
        Stok tkc(buf, " \t");

        uint32_t chr = 0;
        bool valid = false;
        if (!buf.empty() && buf[0] == ' ')
            valid = GlyphKey::Parse(" ", chr);
        else
        {
            std::string token;
            if (tkc.GetNext(&token)) valid = GlyphKey::Parse(token, chr, true);
        }
        if (valid)
        {
            std::string sX, sY, sW;
            if (tkc.GetNext(&sX) && tkc.GetNext(&sY) && tkc.GetNext(&sW))
                store(chr, (int)std::stol(sX, nullptr, 0), (int)std::stol(sY, nullptr, 0), (int)std::stol(sW, nullptr, 0));
        }
    }
}

// OpenNeoUA unit icons live in Graphics/UnitIcons, so Fonts/ keeps the original
// H_FINDER. The .FON there uses the same format; its keys replace the same keys
// of TYPE_NS. A missing or broken file leaves the vanilla icons untouched.
static void FontLoadOpenUASheet(TileMap *tileset)
{
    // Optional sheet (not distributed with the source): check quietly so a
    // missing file does not log an open failure.
    const std::string sheetPath = "data:Graphics/UnitIcons/H_FINDER_OpenNeoUA.FON";
    if ( !uaFileExist(sheetPath) )
        return;

    FSMgr::FileHandle *fil = uaOpenFileAlloc(sheetPath, "r");
    if ( !fil )
        return;

    std::string buf, bitmap_name, fntHeight;
    if ( fil->ReadLine(&buf) )
    {
        if (buf.compare(0, 3, "\xef\xbb\xbf") == 0) buf.erase(0, 3);
        Utils::StringSetEnd(&buf, ";\n\r");
    }
    Stok tk(buf, " \t");

    if ( tk.GetNext(&bitmap_name) && tk.GetNext(&fntHeight) )
    {
        const std::string oldRsrc = Common::Env.SetPrefix("rsrc", "data:Graphics/UnitIcons");
        tileset->extraImg = FontPageLoadImage(bitmap_name, true);
        Common::Env.SetPrefix("rsrc", oldRsrc);

        if ( tileset->extraImg )
        {
            ILBM_NormalizeLegacyColorKeyPngSurface(tileset->extraImg->GetSwTex());
            SDL_SetSurfaceColorKey(tileset->extraImg->GetSwTex(), true, SDL_MapSurfaceRGB(tileset->extraImg->GetSwTex(), 255, 255, 0));

            const int h = (int)std::stol(fntHeight, nullptr, 0);
            FontReadGlyphs(fil, [&](uint32_t chr, int x, int y, int w)
            {
                Common::PointRect &glyph = tileset->extraGlyphs[chr];
                glyph.x = x;
                glyph.y = y;
                glyph.w = w;
                glyph.h = h;
            });
        }
        else
            ypa_log_out("yw_LoadFont(): OpenNeoUA icon sheet %s not loaded, vanilla icons only.\n", bitmap_name.c_str());
    }

    delete fil;
}

TileMap * NC_STACK_ypaworld::yw_LoadFont(const std::string &fontname)
{
    FSMgr::FileHandle *fil = uaOpenFileAlloc("rsrc:hfonts/" + fontname, "r");
    if ( !fil )
        return nullptr;

    TileMap *tileset = new TileMap;
    if ( !tileset )
    {
        delete fil;
        return nullptr;
    }

    std::string buf;
    if ( !fil->ReadLine(&buf) )
    {
        ypa_log_out("yw_LoadFont(): font %s, font definition file corrupt.\n", fontname.c_str());
        delete tileset;
        delete fil;
        return nullptr;
    }

    if (buf.compare(0, 3, "\xef\xbb\xbf") == 0) buf.erase(0, 3);
    Utils::StringSetEnd(&buf, ";\n\r");

    std::string bitmap_name;
    std::string fntHeight;
    Stok tk(buf, " \t");

    if ( !tk.GetNext(&bitmap_name) || !tk.GetNext(&fntHeight) )
    {
        delete tileset;
        ypa_log_out("yw_LoadFont(): font %s, font definition file corrupt.\n", fontname.c_str());
        delete fil;
        return nullptr;
    }

    tileset->img = FontPageLoadImage(bitmap_name, true);
    if ( !tileset->img )
    {
        delete tileset;
        ypa_log_out("yw_LoadFont(): font %s, couldn't load fontpage %s.\n", fontname.c_str(), bitmap_name.c_str());
        delete fil;
        return nullptr;
    }

    ILBM_NormalizeLegacyColorKeyPngSurface(tileset->img->GetSwTex());
    SDL_SetSurfaceColorKey(tileset->img->GetSwTex(), true, SDL_MapSurfaceRGB(tileset->img->GetSwTex(), 255, 255, 0));

    tileset->h = std::stol(fntHeight, nullptr, 0);

    FontReadGlyphs(fil, [&](uint32_t chr, int x, int y, int w)
    {
        Common::PointRect &glyph = chr < 256 ? tileset->map[chr] : tileset->extendedGlyphs[chr];
        glyph.x = x;
        glyph.y = y;
        glyph.w = w;
        glyph.h = tileset->h;
    });

    // Only the gameplay unit icons (TYPE_NS) have an OpenNeoUA sheet.
    std::string stem = fontname;
    for (char &c : stem) c = (char)std::tolower((unsigned char)c);
    if ( stem == "type_ns.font" || stem == "type_ns.fon" )
        FontLoadOpenUASheet(tileset);

    // All empty to first non-empty
    for ( auto &i : tileset->map)
    {
        if ( !i.IsEmpty() )
        {
            for ( auto &j : tileset->map)
            {
                if ( j.IsEmpty() )
                    j = i;
            }
            break;
        }
    }
    delete fil;
    return tileset;
}

TileMap * NC_STACK_ypaworld::yw_LoadTileSet(const std::string &bitmap, Common::Point chrSz, Common::Point delta, Common::Point cr, Common::Point offset)
{
    TileMap *tileset = new TileMap;

    if ( !tileset )
        return nullptr;

    tileset->img = FontPageLoadImage(bitmap, false);
    if ( !tileset->img )
    {
        delete tileset;
        return nullptr;
    }

    ILBM_NormalizeLegacyColorKeyPngSurface(tileset->img->GetSwTex());
    SDL_SetSurfaceColorKey(tileset->img->GetSwTex(), true, SDL_MapSurfaceRGB(tileset->img->GetSwTex(), 255, 255, 0));

    tileset->h = chrSz.y;

    int id = 0;
    int y_pos = offset.y;
    for (int j = 0; j < cr.y; j++)
    {
        int x_pos = offset.x;

        for (int i = 0; i < cr.x; i++ )
        {
            ResBitmap *bitm = tileset->img->GetBitmap();

            if ( x_pos + chrSz.x > bitm->width )
                x_pos = bitm->width - chrSz.x;

            if ( y_pos + chrSz.y > bitm->height )
                y_pos = bitm->height - chrSz.y;

            tileset->map[id].w = chrSz.x;
            tileset->map[id].h = chrSz.y;
            tileset->map[id].x = x_pos;
            tileset->map[id].y = y_pos;

            id++;
            x_pos += delta.x;
        }
        y_pos += delta.y;
    }
    return tileset;
}

int NC_STACK_ypaworld::load_fonts_and_icons()
{
    const std::array<std::string, 32> fontNames
    {
        "default.font", //0
        "maprobo.font",
        "icondown.font",
        "defblue.font",
        "defwhite.font",
        "menublue.font", //5
        "menugray.font",
        "menuw.font",
        "gadget.font",
        "menudown.font",
        "mapbtns.font", //10
        "maphorz.font",
        "mapvert.font",
        "mapvert1.font",
        "gauge4.font",
        "tracy.font", //15
        "mapcur4.font",
        "mapcur8.font",
        "mapcur16.font",
        "mapcur32.font",
        "mapcur64.font", //20
        "icon_nb.font",
        "icon_pb.font",
        "icon_db.font",
        "icon_ns.font",
        "icon_ps.font", //25
        "type_nb.font",
        "type_pb.font",
        "type_ns.font",
        "type_ps.font",
        "energy.font", //30
        "ltracy.font"
    };

    for (int i = 0; i < 32; i++)
    {
        _guiTiles[i] = yw_LoadFont(fontNames.at(i));
        if ( !_guiTiles[i] )
        {
            ypa_log_out("Could not load font (%s)", fontNames.at(i).c_str());
            return 0;
        }

        GFX::Engine.SetTileset(_guiTiles[i], i);
    }

    _guiTiles[40] = yw_LoadTileSet("lego16.ilbm", Common::Point(16, 16), Common::Point(16, 16), Common::Point(16, 16), Common::Point());
    if ( !_guiTiles[40] )
        return 0;
    GFX::Engine.SetTileset(_guiTiles[40], 40);

    _guiTiles[41] = yw_LoadTileSet("lego8.ilbm", Common::Point(8, 8), Common::Point(8, 8), Common::Point(16, 16), Common::Point());
    if ( !_guiTiles[41] )
        return 0;
    GFX::Engine.SetTileset(_guiTiles[41], 41);

    _guiTiles[42] = yw_LoadTileSet("lego4.ilbm", Common::Point(4, 4), Common::Point(4, 4), Common::Point(16, 16), Common::Point());
    if ( !_guiTiles[42] )
        return 0;
    GFX::Engine.SetTileset(_guiTiles[42], 42);

    _guiTiles[43] = yw_LoadTileSet("sec4.ilbm", Common::Point(4, 4), Common::Point(4, 4), Common::Point(16, 16), Common::Point());
    if ( !_guiTiles[43] )
        return 0;
    GFX::Engine.SetTileset(_guiTiles[43], 43);

    _guiTiles[44] = yw_LoadTileSet("sec8.ilbm", Common::Point(8, 8), Common::Point(8, 8), Common::Point(16, 16), Common::Point());
    if ( !_guiTiles[44] )
        return 0;
    GFX::Engine.SetTileset(_guiTiles[44], 44);

    _guiTiles[50] = yw_LoadTileSet("mapmisc.ilbm", Common::Point(4, 4), Common::Point(4, 0), Common::Point(9, 1), Common::Point(504, 64));
    if ( !_guiTiles[50] )
        return 0;
    GFX::Engine.SetTileset(_guiTiles[50], 50);

    _guiTiles[51] = yw_LoadTileSet("mapmisc.ilbm", Common::Point(8, 8), Common::Point(8, 0), Common::Point(9, 1), Common::Point(432, 64));
    if ( !_guiTiles[51] )
        return 0;
    GFX::Engine.SetTileset(_guiTiles[51], 51);

    _guiTiles[52] = yw_LoadTileSet("mapmisc.ilbm", Common::Point(16, 16), Common::Point(16, 0), Common::Point(9, 1), Common::Point(288, 64));
    if ( !_guiTiles[52] )
        return 0;
    GFX::Engine.SetTileset(_guiTiles[52], 52);

    _guiTiles[53] = yw_LoadTileSet("mapmisc.ilbm", Common::Point(32, 32), Common::Point(32, 0), Common::Point(9, 1), Common::Point(0, 64));
    if ( !_guiTiles[53] )
        return 0;
    GFX::Engine.SetTileset(_guiTiles[53], 53);

    _guiTiles[54] = yw_LoadTileSet("mapmisc.ilbm", Common::Point(64, 64), Common::Point(64, 0), Common::Point(9, 1), Common::Point(0, 0));
    if ( !_guiTiles[54] )
        return 0;
    GFX::Engine.SetTileset(_guiTiles[54], 54);

    for (int i = 50; i < 55; i++)
    {
        TileMap *t = _guiTiles[i];

        // Keep glyph 8 empty for neutral ownership. The old map glyph 9 was
        // the diagonal peripheral mask; the strategic map no longer emits it.
        t->map[8] = t->map[0];
    }

    _guiTiles[59] = yw_LoadFont("mapvhcl3.font");
    if ( !_guiTiles[59] )
        return 0;
    GFX::Engine.SetTileset(_guiTiles[59], 59);

    _guiTiles[60] = yw_LoadFont("mapvhcl5.font");
    if ( !_guiTiles[60] )
        return 0;
    GFX::Engine.SetTileset(_guiTiles[60], 60);

    _guiTiles[61] = yw_LoadFont("mapvhcl7.font");
    if ( !_guiTiles[61] )
        return 0;
    GFX::Engine.SetTileset(_guiTiles[61], 61);

    _guiTiles[62] = yw_LoadFont("mapvhcl9.font");
    if ( !_guiTiles[62] )
        return 0;
    GFX::Engine.SetTileset(_guiTiles[62], 62);

    _fontH = _guiTiles[0]->h;
    _fontDefCloseW = _guiTiles[0]->map[97].w; // a
    _fontBorderW = _guiTiles[0]->map[98].w; // b

    _fontVBScrollW = _guiTiles[12]->map[66].w; // B (Y-Scroller, Background-Inners)
    _fontHScrollH = _guiTiles[11]->h;

    _fontBorderH = 2;

    _fontVScrollH = _guiTiles[12]->h;

    _iconOrderW = _guiTiles[21]->map[65].w; // A (Mode:      ORDER)
    _iconOrderH = _guiTiles[21]->h;

    _iconHelpW = _guiTiles[24]->map[65].w; // A (NEU: DER HILFEBUTTTON)
    _iconHelpH = _guiTiles[24]->h;

    _upScreenBorder = _guiTiles[30]->h; // ENERGIE height
    _downScreenBorder = _iconOrderH;

    UpdateGuiSettings();

    return 1;
}

int NC_STACK_ypaworld::yw_ParseWorldIni(const std::string &filename)
{
	ScriptParser::HandlersList hndls {
		new World::Parsers::BkgParser(this),
		new World::Parsers::ColorParser(this),
		new World::Parsers::MovieParser(this),
		new World::Parsers::SuperItemParser(this),
		new World::Parsers::MiscParser(this)
	};

	return ScriptParser::ParseFile(filename, hndls, 0);
}

bool NC_STACK_ypaworld::InitMapRegionsNet()
{
    _iniColors.fill( GFX::Engine.Color(255, 255, 0) );

    bool parsedWorldIni = false;

    // Current layout stores world.ini under data; env is kept as legacy fallback.
    if ( uaFileExist("data:world.ini") )
        parsedWorldIni = yw_ParseWorldIni("data:world.ini");

    if ( !parsedWorldIni && uaFileExist("env:world.ini") )
        parsedWorldIni = yw_ParseWorldIni("env:world.ini");

    if ( !parsedWorldIni )
    {
        ypa_log_out("yw_ParseWorldIni() failed.\n");
        return false;
    }

    if ( !yw_ScanLevels() )
    {
        ypa_log_out("yw_ScanLevels() failed.\n");
        return false;
    }

    _levelInfo.JodieFoster.fill(0);

    return true;
}

int yw_InitNetwork(NC_STACK_ypaworld *yw)
{

    NC_STACK_windp *windp = Nucleus::CInit<NC_STACK_windp>();

    yw->_netDriver = windp;

    if ( !windp )
    {
        ypa_log_out("Unable to create network-Object\n");
        return 0;
    }

    yw->_netInterpolate = true;

    yw->_netTcpAddress.clear();

    yw->_netDriver->SetVersion(yw->_buildDate);

    return 1;
}

bool NC_STACK_ypaworld::ParseColorString(int color_id, const std::string &color_string)
{
    Stok stok(color_string, "_");
    std::string sr, sg, sb, si;

    if ( stok.GetNext(&sr) && stok.GetNext(&sg) && stok.GetNext(&sb) /*&& stok.GetNext(&si)*/)
    {
        int r = std::stoi(sr);
        int g = std::stoi(sg);
        int b = std::stoi(sb);
        _iniColors.at(color_id) = GFX::Engine.Color(r, g, b);
        return true;
    }

    return false;
}

int get_level_numb(const std::string &filename)
{
    std::string buf = filename.substr(1);

    size_t pos = buf.find('.');
    if (pos != std::string::npos)
        buf.resize(pos);

    if ( buf.size() == 4 )
        buf.resize(2);
    else if ( buf.size() == 6 )
        buf.resize(3);

    int v10 = std::stoi(buf);
    if ( v10 < 1 || v10 >= 256 )
    {
        v10 = -1;
        ypa_log_out("Invalid level num [valid: 0..127] for %s.\n", filename.c_str());
    }
    return v10;
}

bool NC_STACK_ypaworld::sb_0x4e1a88__sub0__sub0(TLevelDescription *mapp, const std::string &fname)
{
    *mapp = TLevelDescription();
    ScriptParser::HandlersList handlers {
        new World::Parsers::LevelDataParser(this, mapp),
        new World::Parsers::LevelLocationParser(&mapp->Locations),
        new World::Parsers::LevelBriefingTextParser(mapp),
        new World::Parsers::MapRobosParser(mapp),
        new World::Parsers::MapSizesParser(mapp)
    };

    return ScriptParser::ParseFile(fname, handlers, ScriptParser::FLAG_NO_INCLUDE);
}

bool NC_STACK_ypaworld::sb_0x4e1a88__sub0(const std::string &fname, bool multiplayer)
{
    int levelnmb = get_level_numb(fname);
    if ( levelnmb == -1 )
        return false;

    std::string buf;
    if ( multiplayer )
        buf = std::string("levels:multi/") + fname;
    else
        buf = std::string("levels:single/") + fname;

    TLevelDescription mapp;
    sb_0x4e1a88__sub0__sub0(&mapp, buf);

    TMapRegionInfo &minf = _globalMapRegions.MapRegions[levelnmb];

    if ( multiplayer )
        minf.Status = TMapRegionInfo::STATUS_NETWORK;
    else
        minf.Status = TMapRegionInfo::STATUS_ENABLED;

    minf.MapDirectory = buf;

    minf.MapName = _levelInfo.MapName;

    minf.Rect = Common::FRect();

    minf.FractionsBits = 0;
    minf.RoboCount = mapp.Robos.size();

    for ( const MapRobo &robo : mapp.Robos )
        minf.FractionsBits |= 1 << robo.Owner;

    minf.MapSize = mapp.MapSize;
    minf.SlowConnection = mapp.SlowConnection;
    return true;
}

int NC_STACK_ypaworld::sb_0x4e1a88(bool multiplayer)
{
    int v10 = 1;

    std::string path;

    if ( multiplayer )
        path = "levels:multi/";
    else
        path = "levels:single/";

    FSMgr::DirIter dir = uaOpenDir(path);
    if ( dir )
    {
        FSMgr::iNode *fsnode;
        while ( dir.getNext(&fsnode) )
        {
            if ( strcmp(fsnode->getName().c_str(), ".") && strcmp(fsnode->getName().c_str(), "..") )
            {
                if ( sb_0x4e1a88__sub0(fsnode->getName(), multiplayer) )
                {
                    ypa_log_out("Scanning [%s%s] .. ok.\n", path.c_str(), fsnode->getName().c_str());
                }
                else
                {
                    ypa_log_out("Scanning [%s%s] .. FAILED.\n", path.c_str(), fsnode->getName().c_str());
                    v10 = 0;
                }
            }
        }
    }

    return v10;
}
