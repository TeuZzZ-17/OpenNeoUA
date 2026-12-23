// What the player sees of the arena modes: the flags in the world, their places for the
// map and the radar, the scores and the result. See world/arena.h.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include "common/includes.h"
#include "game/yw.h"
#include "game/yw_internal.h"
#include "game/yw_impl.h"
#include "game/yw_game_ui_internal.h"
#include "game/yparobo.h"
#include "gui/font.h"
#include "locale/locale.h"

void yw_DrawArenaFlagIcon(NC_STACK_ypaworld *yw, int owner, int left, int top, int size, uint8_t opacity);

namespace
{

int TextWidth(TileMap *font, const std::string &text)
{
    const int width = GFX::Engine.MeasureScreenTextWidth(text);
    return width > 0 ? width + 2 : font->GetWidth(text);
}

// The flag: a pennant on a pole, in world units, with y pointing down as everywhere in
// the engine. The cloth is drawn in white and gets the color of its faction. It waves
// through a fixed number of ready-made shapes.
constexpr int   CLOTH_SHAPES = 24;
constexpr int   CLOTH_PERIOD = 1300;            // milliseconds for one wave
constexpr float CLOTH_LENGTH = 230.0f;
constexpr float CLOTH_HEIGHT = 135.0f;
constexpr float POLE_HEIGHT  = 340.0f;
constexpr float POLE_RADIUS  = 3.5f;
constexpr float TWO_PI = 6.28318530718f;

struct TPoint
{
    vec3f pos;
    float light;
};

// Both sides, because the engine draws only the one that faces the viewer.
void AddTriangle(GFX::TMesh &mesh, const TPoint &a, const TPoint &b, const TPoint &c)
{
    const GFX::IndexType first = mesh.Vertexes.size();
    for (const TPoint *p : {&a, &b, &c})
        mesh.Vertexes.emplace_back(p->pos, tUtV(), GFX::TColorF(p->light, p->light, p->light));

    for (int i : {0, 1, 2, 0, 2, 1})
        mesh.Indixes.push_back(first + i);
}

void AddQuad(GFX::TMesh &mesh, const TPoint &a, const TPoint &b, const TPoint &c, const TPoint &d)
{
    AddTriangle(mesh, a, b, c);
    AddTriangle(mesh, a, c, d);
}

// A round body between two heights, closed on top.
void AddRound(GFX::TMesh &mesh, int sides, float yBottom, float rBottom, float yTop, float rTop, float light)
{
    const TPoint top = {vec3f(0.0f, yTop, 0.0f), light};

    for (int i = 0; i < sides; i++)
    {
        TPoint p[4];
        for (int k = 0; k < 2; k++)
        {
            const float angle = TWO_PI * (i + k) / sides;
            const float shade = light * (0.72f + 0.28f * std::cos(angle - 0.8f));
            p[k]     = {vec3f(rBottom * std::cos(angle), yBottom, rBottom * std::sin(angle)), shade};
            p[2 + k] = {vec3f(rTop * std::cos(angle), yTop, rTop * std::sin(angle)), shade};
        }
        AddQuad(mesh, p[0], p[1], p[3], p[2]);

        p[2].light = p[3].light = light;
        AddTriangle(mesh, p[2], p[3], top);
    }
}

TPoint ClothPoint(float u, float v, float time)
{
    // u runs from the pole to the tip, v from the lower to the upper edge.
    const float wave = TWO_PI * (1.3f * u - time);
    const float half = 0.5f * CLOTH_HEIGHT * (1.0f - 0.8f * u);
    const float swing = 30.0f * u;

    TPoint p;
    p.pos.x = POLE_RADIUS + CLOTH_LENGTH * u * (1.0f - 0.05f * u);
    p.pos.y = -POLE_HEIGHT + 8.0f + 0.5f * CLOTH_HEIGHT + 16.0f * u * u - half * (2.0f * v - 1.0f);
    p.pos.z = swing * std::sin(wave);
    p.light = (u < 0.09f ? 0.55f : 0.84f) + 0.2f * std::min(1.0f, 2.0f * u) * std::cos(wave);
    return p;
}

void BuildCloth(GFX::TMesh &mesh, float time)
{
    constexpr int COLUMNS = 12;
    constexpr int ROWS = 3;

    for (int x = 0; x < COLUMNS; x++)
    {
        for (int y = 0; y < ROWS; y++)
        {
            const float u0 = (float)x / COLUMNS, u1 = (float)(x + 1) / COLUMNS;
            const float v0 = (float)y / ROWS,    v1 = (float)(y + 1) / ROWS;
            AddQuad(mesh, ClothPoint(u0, v0, time), ClothPoint(u1, v0, time),
                          ClothPoint(u1, v1, time), ClothPoint(u0, v1, time));
        }
    }
}

// Mesh 0 is the pole, the others are the shapes of the cloth.
void BuildFlag(std::vector<GFX::TMesh> &meshes)
{
    meshes.clear();
    meshes.resize(1 + CLOTH_SHAPES);

    AddRound(meshes[0], 8, 0.0f, 38.0f, -10.0f, 30.0f, 0.42f);
    AddRound(meshes[0], 8, -10.0f, 16.0f, -24.0f, 9.0f, 0.55f);
    AddRound(meshes[0], 6, -24.0f, POLE_RADIUS, -POLE_HEIGHT, POLE_RADIUS, 0.75f);
    AddRound(meshes[0], 6, -POLE_HEIGHT, POLE_RADIUS * 2.0f, -POLE_HEIGHT - 12.0f, 1.0f, 0.95f);

    for (int i = 0; i < CLOTH_SHAPES; i++)
        BuildCloth(meshes[1 + i], (float)i / CLOTH_SHAPES);

    for (GFX::TMesh &mesh : meshes)
    {
        mesh.Mat = GFX::TRenderParams(GFX::RFLAGS_FOG | GFX::RFLAGS_SHADED);
        mesh.RecalcBoundBox();
        GFX::Engine.MeshMakeVBO(&mesh);
    }
}

void QueueMesh(baseRender_msg *arg, GFX::TMesh &mesh, const mat4x4 &transform,
               const GFX::TColorF &color, float vizLimit, float fadeLength)
{
    GFX::TRenderNode &node = GFX::Engine.AllocRenderNode();
    node = GFX::TRenderNode(GFX::TRenderNode::TYPE_MESH);
    node.Mesh = &mesh;
    node.Flags = mesh.Mat.Flags | arg->flags;
    node.Color = mesh.Mat.Color;
    node.ColorMul = color;
    node.TForm = transform;
    node.Distance = transform.getTranslate().length();
    node.TimeStamp = arg->globTime;
    node.FrameTime = arg->frameTime;
    node.FogStart = vizLimit - fadeLength;
    node.FogLength = fadeLength;

    arg->adeCount += mesh.Indixes.size() / 3;
    GFX::Engine.QueueRenderMesh(&node);
}

}

void NC_STACK_ypaworld::ArenaFreeModels()
{
    _arenaFlagMeshes.clear();
}

// `cloth` false leaves the bare pole of a flag that is away.
void NC_STACK_ypaworld::ArenaRenderFlag(baseRender_msg *arg, const vec3d &pos, const vec2d &wind,
                                        float scale, int owner, bool cloth)
{
    TF::TForm3D *view = TF::Engine.GetViewPoint();
    if ( !view )
        return;

    if ( _arenaFlagMeshes.empty() )
        BuildFlag(_arenaFlagMeshes);

    // The cloth points where the wind goes.
    mat4x4 world(mat3x3(wind.x * scale, 0.0,   -wind.y * scale,
                        0.0,            scale, 0.0,
                        wind.y * scale, 0.0,   wind.x * scale));
    world.m03 = pos.x;
    world.m13 = pos.y;
    world.m23 = pos.z;

    mat4x4 transform = view->CalcSclRot;
    transform *= (world - view->CalcPos);
    if ( transform.getTranslate().length() > _normalVizLimit + POLE_HEIGHT )
        return;

    QueueMesh(arg, _arenaFlagMeshes[0], transform, GFX::TColorF(0.86f, 0.88f, 0.92f),
              _normalVizLimit, _normalFadeLength);

    if ( !cloth )
        return;

    // The owner shifts the wave, so that two flags side by side do not move as one.
    const int32_t phase = (arg->globTime + owner * 377) % CLOTH_PERIOD;
    const int shape = phase * CLOTH_SHAPES / CLOTH_PERIOD;
    const SDL_Color color = GetColor(owner);
    QueueMesh(arg, _arenaFlagMeshes[1 + shape], transform,
              GFX::TColorF(color.r / 255.0f, color.g / 255.0f, color.b / 255.0f),
              _normalVizLimit, _normalFadeLength);
}

void NC_STACK_ypaworld::RenderArenaFlags(baseRender_msg *arg)
{
    if ( !_arena.IsCTF() )
        return;

    for (int owner = 1; owner < World::TArena::OwnerCount; owner++)
    {
        const World::FlagMatch::Flag &flag = _arena.Flags.GetFlag(owner);
        if ( !flag.inPlay )
            continue;

        const vec2d home = _arena.FlagPos[owner];
        if ( IsVisibleMapPos(home) )
        {
            ypaworld_arg136 ground;
            ground.stPos = vec3d(home.x, -50000.0, home.y);
            ground.vect = vec3d::OY(100000.0);
            ground.flags = 0;
            ypaworld_func136(&ground);

            const double height = ground.isect ? ground.isectPos.y : _cells.At(flag.home).height;
            ArenaRenderFlag(arg, vec3d(home.x, height, home.y), _arena.FlagWind[owner], 1.0f, owner, !flag.carrier);
        }

        NC_STACK_ypabact *carrier = flag.carrier ? FindLiveBactByGid(flag.carrier) : NULL;
        if ( !carrier || !IsVisibleMapPos(carrier->_position.XZ()) )
            continue;

        // It would fill the view of whoever sits in the vehicle.
        if ( carrier == _viewerBact && carrier->IsPlayerFirstPersonCameraActive() )
            continue;

        vec2d wind = -carrier->_rotation.AxisZ().XZ();
        if ( wind.normalise() <= 0.001 )
            wind = vec2d(1.0, 0.0);

        ArenaRenderFlag(arg, carrier->_position - vec3d::OY(carrier->_radius * 0.3), wind, 0.6f, owner, true);
    }
}

std::vector<NC_STACK_ypaworld::TArenaMark> NC_STACK_ypaworld::ArenaMarks()
{
    std::vector<TArenaMark> marks;
    if ( !_arena.IsCTF() )
        return marks;

    for (int owner = 1; owner < World::TArena::OwnerCount; owner++)
    {
        const World::FlagMatch::Flag &flag = _arena.Flags.GetFlag(owner);
        if ( !flag.inPlay )
            continue;

        marks.push_back({_arena.FlagPos[owner], owner, (uint8_t)(flag.carrier ? 90 : 255)});

        const NC_STACK_ypabact *carrier = flag.carrier ? FindLiveBactByGid(flag.carrier) : NULL;
        if ( !carrier || !carrier->_pSector )
            continue;

        // An AI always knows who has its flag. So does the player.
        const bool known = owner == _arena.PlayerOwner || flag.carrierOwner == _arena.PlayerOwner ||
                           carrier->_pSector->IsCanSee(_arena.PlayerOwner);
        if ( known && (_timeStamp / 300) & 1 )
            marks.push_back({carrier->_position.XZ(), owner, 255});
    }

    return marks;
}

void NC_STACK_ypaworld::RenderArenaHud(int top)
{
    if ( !_arena.Running )
        return;

    TileMap *font = _guiTiles[15];
    const int lineHeight = std::max(_fontH, font->h);
    const int iconSize = lineHeight - 2;
    const int right = _screenSize.x - 8;

    // The numbers stand in a column of their own, the names end in front of it.
    const int numberWidth = TextWidth(font, "000");
    int nameWidth = 0;
    for (int owner = 1; owner < World::TArena::OwnerCount; owner++)
    {
        if ( _arena.TookPart[owner] )
            nameWidth = std::max(nameWidth, TextWidth(font, yw_OwnerFactionName(owner)));
    }

    const int nameLeft = right - numberWidth - nameWidth;

    CmdStream buf;
    buf.reserve(512);
    int y = top;

    for (int owner = 1; owner < World::TArena::OwnerCount; owner++)
    {
        if ( !_arena.TookPart[owner] )
            continue;

        const SDL_Color color = GetColor(owner);

        if ( _arena.IsCTF() )
        {
            const bool away = _arena.Flags.GetFlag(owner).carrier != 0;
            if ( !away || (_timeStamp / 300) & 1 )
                yw_DrawArenaFlagIcon(this, owner, nameLeft - iconSize - 4, y + 1, iconSize, away ? 150 : 255);
        }

        FontUA::select_tileset(&buf, 15);
        FontUA::set_txtColor(&buf, color.r, color.g, color.b);
        FontUA::set_xpos(&buf, nameLeft);
        FontUA::set_ypos(&buf, y);
        FontUA::FormateClippedText(font, &buf, yw_OwnerFactionName(owner), nameWidth, 32);

        const std::string score = std::to_string(_arena.Score(owner));
        const int scoreWidth = TextWidth(font, score);
        FontUA::set_xpos(&buf, right - scoreWidth);
        FontUA::set_ypos(&buf, y);
        FontUA::FormateClippedText(font, &buf, score, scoreWidth, 32);

        y += lineHeight;
    }

    if ( _arena.Decided() )
    {
        std::string text;
        if ( _arena.Winner == _arena.PlayerOwner )
            text = Locale::Text::OpenUA(Locale::OUA_ARENA_YOU_WIN);
        else if ( _arena.Winner )
            text = fmt::sprintf(Locale::Text::OpenUA(Locale::OUA_ARENA_WINS),
                                yw_OwnerFactionName(_arena.Winner));
        else
            text = Locale::Text::OpenUA(Locale::OUA_ARENA_YOU_LOSE);

        FontUA::select_tileset(&buf, 15);
        FontUA::set_xpos(&buf, 0);
        FontUA::set_ypos(&buf, _screenSize.y * 2 / 5);
        FontUA::set_txtColor(&buf, 255, 255, 255);
        FontUA::FormateCenteredSkipableItem(font, &buf, text, _screenSize.x);
    }

    FontUA::set_end(&buf);
    GFX::Engine.ProcessDrawSeq(buf);
}

// Capture the Flag: a flag in the color of its faction, for the map and the scores.
void yw_DrawArenaFlagIcon(NC_STACK_ypaworld *yw, int owner, int left, int top, int size, uint8_t opacity)
{
    const SDL_Color tint = yw_GetUiOwnerTintColor(yw, owner);
    StatusIconRenderBitmapTinted(yw, StatusIconLoad("Graphics/Map/Markers/flag.svg", size, size),
                                 left, top, size, &tint, opacity);
}

// The homes of the flags, and whoever carries one of them.
void yw_RenderArenaMarks(NC_STACK_ypaworld *yw, int size)
{
    const std::vector<NC_STACK_ypaworld::TArenaMark> marks = yw->ArenaMarks();
    if ( marks.empty() )
        return;

    Common::Rect clipRect;
    clipRect.left = robo_map.field_200;
    clipRect.top = robo_map.field_204;
    clipRect.right = robo_map.field_200 + robo_map.field_1F8 - 1;
    clipRect.bottom = robo_map.field_204 + robo_map.field_1FC - 1;
    GFX::Engine.raster_func211(clipRect);

    for ( const NC_STACK_ypaworld::TArenaMark &mark : marks )
    {
        const Common::Point p = sub_4F681C(mark.pos);
        if ( p.x < clipRect.left || p.x > clipRect.right || p.y < clipRect.top || p.y > clipRect.bottom )
            continue;

        // The foot of the pole marks the place.
        yw_DrawArenaFlagIcon(yw, mark.owner, p.x + yw->_screenSize.x / 2 - size / 5,
                             p.y + yw->_screenSize.y / 2 - size, size, mark.opacity);
    }
}
