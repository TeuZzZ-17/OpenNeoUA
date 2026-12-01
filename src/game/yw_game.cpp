// ypaworld game logic core: splash screens, gates, sector ownership and health, units creation.
// Areas split into their own files:
//   yw_spectator.cpp ....... spectator mode and follow camera
//   yw_superitem.cpp ....... super items (custom waves, detonation, front)
//   yw_mobile_power.cpp .... power stations, mobile power generators and sector energy
//   yw_fx.cpp .............. transient visuals, chain/decoration/atmospheric FX
//   yw_render.cpp .......... rendering of sectors, fillers, sky, transient VPs and the game view
//   yw_recorder.cpp ........ replay recorder
//   yw_debug.cpp ........... debug overlays and F1 info overlay
//   yw_artillery_markers.cpp artillery shell map markers
// Shared helpers are declared in yw_game_impl.h.
// Split from this file:
//   yw_game_update.cpp - Per-frame world updates: sector power, unit PRT refresh, ypaworld_func64 sub-steps, voice messages, profile values and level passes
//   yw_game_cleanup.cpp - Network unit removal, prototype sound release, force feedback update, level-end helpers and history events
#include <inttypes.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
#include <algorithm>
#include <cctype>
#include <vector>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include "common/env.h"
#include "common/includes.h"
#include "game/yw_internal.h"
#include "game/yw.h"
#include "game/yw_net.h"
#include "platform/windp.h"
#include "nucleus/loaders.h"
#include "game/yparobo.h"
#include "gui/font.h"
#include "gui/uacommon.h"
#include "system/inivals.h"
#include "system/gametime.h"
#include "system/system.h"
#include "world/spin.h"
#include "common/crashdiag.h"
#include "game/yw_game_impl.h"
#include "world/collision_shape.h"
#include "game/ypatank.h"

TRenderingSector rendering_sectors[YW_RENDER_SECTORS_MAX + 1][ YW_RENDER_SECTORS_MAX + 1];

NC_STACK_bitmap * loadDisk_screen(NC_STACK_ypaworld *yw)
{
    SFXEngine::SFXe.StopMusicTrack();

    const char *stem;

    if ( yw->_screenSize.x <= 360 )
        stem = "disk320";
    else if ( yw->_screenSize.x > 600 )
        stem = "disk640";
    else
        stem = "disk512";

    std::string oldRsrc = Common::Env.SetPrefix("rsrc", "data:mc2res");

    auto tryLoad = [](const std::string &name) -> NC_STACK_bitmap *
    {
        return Utils::ProxyLoadImage({
            {NC_STACK_rsrc::RSRC_ATT_NAME, name},
            {NC_STACK_bitmap::BMD_ATT_CONVCOLOR, (int32_t)1}});
    };

    // Prefer PNG over vanilla ILBM; fall back to disk640 if a smaller size is absent.
    NC_STACK_bitmap *disk = tryLoad(std::string(stem) + ".png");
    if ( !disk )
        disk = tryLoad(std::string(stem) + ".ilbm");
    if ( !disk && strcmp(stem, "disk640") != 0 )
    {
        disk = tryLoad("disk640.png");
        if ( !disk )
            disk = tryLoad("disk640.ilbm");
    }

    Common::Env.SetPrefix("rsrc", oldRsrc);

    return disk;
}

void draw_splashScreen(NC_STACK_ypaworld *yw, NC_STACK_bitmap *splashScreen)
{
    if ( splashScreen )
    {
        GFX::rstr_arg204 a4;

        a4.pbitm = splashScreen->GetBitmap();

        a4.float4  = Common::FRect(-1.0, -1.0, 1.0, 1.0);
        a4.float14 = Common::FRect(-1.0, -1.0, 1.0, 1.0);

        GFX::displ_arg263 v4;
        if (yw->_mousePointers[5])
            v4.bitm = yw->_mousePointers[5]->GetBitmap();
        v4.pointer_id = 6;

        GFX::Engine.SetCursor(v4.pointer_id, 0);

        GFX::Engine.BeginFrame();
        GFX::Engine.raster_func202(&a4);
        GFX::Engine.EndFrame();

        GFX::Engine.BeginFrame();
        GFX::Engine.raster_func202(&a4);
        GFX::Engine.EndFrame();
    }
}

void drawSplashScreenWithTOD(NC_STACK_ypaworld *yw, NC_STACK_bitmap *splashScreen, const std::string &text)
{
    if ( splashScreen )
    {
        GFX::rstr_arg204 a4;

        a4.pbitm = splashScreen->GetBitmap();

        a4.float4  = Common::FRect(-1.0, -1.0, 1.0, 1.0);
        a4.float14 = Common::FRect(-1.0, -1.0, 1.0, 1.0);

        GFX::displ_arg263 v4;
        if (yw->_mousePointers[5])
            v4.bitm = yw->_mousePointers[5]->GetBitmap();
        v4.pointer_id = 6;

        GFX::Engine.SetCursor(v4.pointer_id, 0);

        GFX::Engine.BeginFrame();
        GFX::Engine.raster_func202(&a4);
        splashScreen_OutText(yw, text, yw->_screenSize.x / 7, yw->_screenSize.y / 5);
        GFX::Engine.EndFrame();

        GFX::Engine.BeginFrame();
        GFX::Engine.raster_func202(&a4);
        splashScreen_OutText(yw, text, yw->_screenSize.x / 7, yw->_screenSize.y / 5);
        GFX::Engine.EndFrame();
    }
}

void sb_0x44ca90__sub2(NC_STACK_ypaworld *yw, TLevelDescription *mapp)
{
    if (!mapp->Palettes.empty())
    {
        if (!mapp->Palettes[0].empty())
        {
            NC_STACK_bitmap *ilbm = Utils::ProxyLoadImage({
                {NC_STACK_rsrc::RSRC_ATT_NAME, mapp->Palettes[0]},
                {NC_STACK_bitmap::BMD_ATT_HAS_COLORMAP, (int32_t)1}});

            if (ilbm)
            {
                GFX::Engine.SetPalette(*ilbm->getBMD_palette());
                ilbm->Delete();
            }
            else
            {
                ypa_log_out("WARNING: slot #%d [%s] init failed!\n", 0, mapp->Palettes[0].c_str());
            }
        }
    }
}

void NC_STACK_ypaworld::InitGates()
{
    for (size_t i = 0; i < _levelInfo.Gates.size(); i++)
    {
        TMapGate &gate = _levelInfo.Gates[i];

        gate.PCell = &_cells(gate.CellId);

        ypaworld_arg148 arg148;
        arg148.owner = gate.PCell->owner;
        arg148.blg_ID = gate.ClosedBldID;
        arg148.field_C = 1;
        arg148.CellId = gate.CellId;
        arg148.field_18 = 0;

        ypaworld_func148(&arg148);

        gate.PCell->PurposeType = cellArea::PT_GATECLOSED;
        gate.PCell->PurposeIndex = i;

        for (TMapKeySector &ks : gate.KeySectors)
        {
            if ( IsGamePlaySector( ks.CellId ) )
            {
                ks.PCell = &_cells(ks.CellId);
            }
        }
    }
}

void NC_STACK_ypaworld::CellSetOwner(cellArea *cell, uint8_t owner)
{
    if ( cell->owner != owner )
    {
        HistoryEventAdd( World::History::Conq(cell->CellId.x, cell->CellId.y, owner) );

        if ( cell->PurposeType == cellArea::PT_POWERSTATION )
            HistoryEventAdd( World::History::PowerST(cell->CellId.x, cell->CellId.y, owner) );

        _countSectorsPerOwner[cell->owner]--;
        _countSectorsPerOwner[owner]++;

        cell->owner = owner;
    }
}

void NC_STACK_ypaworld::CellSetNewOwner(cellArea *cell, NC_STACK_ypabact *a5, int newOwner)
{
    int energon[World::FRACTION_MAXCOUNT];

    if ( newOwner < World::OWNER_UNKNOW )
    {
        newOwner = cell->owner;

        for( int &e : energon )
            e = 0;

        for ( NC_STACK_ypabact* &nod : cell->unitsList )
        {
            // Sector ownership is decided by living occupants.  Dead BACTs
            // remain in the cell while their recoverable plasma is visible;
            // SetStateInternal(DEAD) also gives them the legacy -10000 energy
            // sentinel.  A long death-plasma lifetime must therefore not let
            // corpses/plasma subtract energy from their faction and recapture
            // a sector long after the actual fight ended.
            if ( !nod ||
                 nod->_owner <= World::OWNER_0 ||
                 nod->_owner >= World::FRACTION_MAXCOUNT ||
                 nod->_bact_type == BACT_TYPES_MISSLE ||
                 nod->_status == BACT_STATUS_DEAD ||
                 (nod->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2)) ||
                 nod->_energy <= 0 )
                continue;

            energon[nod->_owner] += nod->_energy;
        }

        // Vanilla projectiles carried the attacker's faction into the hit
        // sector.  Projectiles are now excluded from the occupant totals, so
        // retain a minimal ownership vote from the authoritative damage source.
        if ( a5 &&
             a5->_owner > World::OWNER_0 &&
             a5->_owner < World::FRACTION_MAXCOUNT &&
             energon[a5->_owner] == 0 )
            energon[a5->_owner] = 1;

        energon[0] = 0;

        for (int i = 0; i < World::FRACTION_MAXCOUNT; i++)
        {
            if ( energon[i] > energon[newOwner] )
                newOwner = i;
        }
    }

    if ( cell->owner != newOwner )
    {
        if ( cell->PurposeType == cellArea::PT_POWERSTATION )
        {
            if ( _userRobo->_owner == newOwner )
            {
                if ( a5 )
                {
                    yw_arg159 v21;
                    v21.unit = a5;
                    v21.Priority = 78;
                    v21.MsgID = 45;

                    ypaworld_func159(&v21);
                }
            }
            else if ( cell->owner == _userRobo->_owner )
            {
                yw_arg159 v24;
                v24.unit = nullptr;
                v24.Priority = 78;
                v24.MsgID = 67;

                ypaworld_func159(&v24);
            }
        }
        else
        {
            for ( const TMapGate &gate : _levelInfo.Gates )
            {
                for ( const TMapKeySector &ks : gate.KeySectors )
                {
                    if ( cell == ks.PCell )
                    {
                        if ( _userRobo->_owner == newOwner )
                        {
                            yw_arg159 v23;
                            v23.unit = nullptr;
                            v23.Priority = 80;
                            v23.MsgID = 82;

                            ypaworld_func159(&v23);
                        }
                        else if ( _userRobo->_owner == cell->owner )
                        {
                            yw_arg159 v22;
                            v22.unit = nullptr;
                            v22.Priority = 80;
                            v22.MsgID = 81;

                            ypaworld_func159(&v22);
                        }
                    }
                }
            }
        }
    }

    CellSetOwner(cell, newOwner);
}

void NC_STACK_ypaworld::CellCheckHealth(cellArea *cell, int newOwner, NC_STACK_ypabact *a6)
{
    if ( cell->IsGamePlaySector() )
    {
        int helth = 0;

        for (auto h : cell->buildings_health)
            helth += h;

        if ( cell->PurposeType == cellArea::PT_POWERSTATION )
        {
            if ( helth )
            {
                auto psIt = _powerStations.find(cell->Id);
                if (psIt != _powerStations.end())
                {
                    TPowerStationInfo &psInf = psIt->second;
                    int effPower = (helth * psInf.Power) / 255 ;

                    if ( effPower < 0 )
                        effPower = 0;
                    else if ( effPower > 255 )
                        effPower = 255;

                    psInf.EffectivePower = effPower;
                }
            }
            else
            {
                PowerStationErase(cell);
            }
        }

        /* Fix for vanilla game bug that recalc sector owner after loading
         * saved game. */
        if (newOwner != World::OWNER_NOCHANGE)
        {
            if ( cell->SectorType == 1 )
            {
                if ( helth < 224 )
                    CellSetNewOwner(cell, a6, newOwner);
            }
            else if ( helth < 1728 )
            {
                CellSetNewOwner(cell, a6, newOwner);
            }
        }
    }
    else
    {
        CellSetOwner(cell, 0);
    }
}

TSectorCollision NC_STACK_ypaworld::sub_44DBF8(int _dx, int _dz, int _dxx, int _dzz, int flags)
{
    int v8 = flags;

    TSectorCollision tmp;
    tmp.sklt = nullptr;
    tmp.Flags = 0;
    tmp.CollisionType = 0;

    if ( _dxx > 0 && _dxx < 4 * _mapSize.x - 1 && _dzz > 0  &&  _dzz < 4 * _mapSize.y - 1)
    {
        tmp.Cell = Common::Point(_dxx / 4, _dzz / 4);

        cellArea &cell = _cells(tmp.Cell);

        if ( _dxx % 4 && _dzz % 4 )
        {
            tmp.CollisionType = 1;

            int v14, v16;

            if ( cell.SectorType == 1 )
            {
                v14 = 0;
                v16 = 0;

                if ( (_dxx / 4) == (_dx / 4)  &&  (_dz / 4) == (_dzz / 4) )
                    v8 = flags & ~1;

                tmp.pos = World::SectorIDToCenterPos3(tmp.Cell);
                tmp.pos.y = cell.height;
            }
            else
            {
                v16 = (_dxx % 4) - 1;
                v14 = 2 - ((_dzz % 4) - 1);

                if ( _dxx == _dx && _dzz == _dz )
                    v8 = flags & ~1;

                tmp.pos.z = -(_dzz * 300.0);
                tmp.pos.x = _dxx * 300.0;
                tmp.pos.y = cell.height;
            }

            tmp.Flags = v8;

            int model_id = GetLegoBld(&cell, v16, v14);

            if ( v8 & 1 )
                tmp.sklt = _legoArray[model_id].UseCollisionSkelet;
            else
                tmp.sklt = _legoArray[model_id].CollisionSkelet;
        }
        else
        {
            tmp.pos.y = 0;
            tmp.pos.x = _dxx * 300.0;
            tmp.pos.z = -(_dzz * 300.0);

            if ( _dxx == _dx && _dzz == _dz )
                v8 = flags & ~1;

            tmp.Flags = v8;

            if ( _dxx % 4 == 0 && _dzz % 4 == 0)
            {
                tmp.sklt = _fillerCross;
                tmp.CollisionType = 4;
            }
            else if ( _dxx % 4 == 0 && _dzz % 4 != 0 )
            {
                tmp.sklt = _fillerSide;
                tmp.CollisionType = 2;
            }
            else if ( _dxx % 4 != 0 && _dzz % 4 == 0 )
            {
                tmp.sklt = _fillerSide;
                tmp.CollisionType = 3;
            }
        }

        if ( tmp.CollisionType && !tmp.sklt )
        {
            ypa_log_out("yw_GetSklt: WARNING, not CZT_INVALID, but Sklt NULL!\n");

            const char *v17 = "UNKNOWN";

            switch ( tmp.CollisionType )
            {
            case 4:
                v17 = "czt_cross_slurp";
                break;
            case 2:
                v17 = "czt_vside_slurp";
                break;
            case 3:
                v17 = "czt_hside_slurp";
                break;
            case 1:
                v17 = "czt_lego";
                break;
            default:
                break;
            }
            ypa_log_out("    Type=%s, sec_x=%d, sec_y=%d.\n", v17, tmp.Cell.x, tmp.Cell.y);

            tmp.CollisionType = 0;
        }
    }

    // OpenNeoUA custom: sector pieces reached by a terrain crater collide with
    // their dug copy. Seams get theirs in sub_44E07C, once their heights are set.
    if ( tmp.CollisionType == 1 )
        ApplyTerrainCraterCollision(tmp);

    return tmp;
}

void sub_44DF60(UAskeleton::Data *arg, int id)
{
    UAskeleton::Polygon &tr = arg->polygons[id];

    int vtx1 = arg->polygons[id].v[0];
    int vtx2 = arg->polygons[id].v[1];
    int vtx3 = arg->polygons[id].v[2];

    vec3d tmp  = arg->POO[vtx2] - arg->POO[vtx1];
    vec3d tmp2 = arg->POO[vtx3] - arg->POO[vtx2];

    vec3d tmp3 = tmp * tmp2;
    tmp3.normalise();

    tr.A = tmp3.x;
    tr.B = tmp3.y;
    tr.C = tmp3.z;

    tr.D = -tmp3.dot( arg->POO[vtx1] );
}

void NC_STACK_ypaworld::sub_44E07C(TSectorCollision &arg)
{
    if ( arg.CollisionType == 2 )
    {
        cellArea &cur = _cells(arg.Cell);
        cellArea &left = _cells(arg.Cell + Common::Point(-1, 0));

        if ( !(arg.Flags & 1) || fabs( (int)(cur.height - left.height)) < 500.0 )
        {
            UAskeleton::Data *skel = arg.sklt->GetSkelet();
            skel->POO[0].y = left.height;
            skel->POO[1].y = cur.height;
            skel->POO[2].y = cur.height;
            skel->POO[3].y = left.height;

            sub_44DF60(skel, 0);
        }
        else
        {
            arg.sklt = _colsubSkeleton;

            if ( cur.height > left.height )
                arg.pos.y = cur.height;
            else
                arg.pos.y = left.height;
        }
    }
    else if ( arg.CollisionType == 3 )
    {
        cellArea &cur = _cells(arg.Cell);
        cellArea &up = _cells(arg.Cell + Common::Point(0, -1));

        if ( !(arg.Flags & 1) || fabs( (int)(cur.height - up.height)) < 500.0 )
        {
            UAskeleton::Data *skel = arg.sklt->GetSkelet();
            skel->POO[0].y = up.height;
            skel->POO[1].y = up.height;
            skel->POO[2].y = cur.height;
            skel->POO[3].y = cur.height;

            sub_44DF60(skel, 0);
        }
        else
        {
            arg.sklt = _colsubSkeleton;

            if ( cur.height > up.height )
                arg.pos.y = cur.height;
            else
                arg.pos.y = up.height;
        }
    }
    else if ( arg.CollisionType == 4 )
    {

        int kk = 0;

        cellArea &cur = _cells(arg.Cell);
        cellArea &left = _cells(arg.Cell + Common::Point(-1, 0));
        cellArea &up = _cells(arg.Cell + Common::Point(0, -1));
        cellArea &leftup = _cells(arg.Cell + Common::Point(-1, -1));

        if ( arg.Flags & 1 )
        {
            float cs = cur.height;
            float ls = left.height;
            float us = up.height;
            float lus = leftup.height;

            float v15, v16, v17, v18;

            if ( cs >= ls )
                v15 = ls;
            else
                v15 = cs;

            if ( us >= lus )
                v16 = lus;
            else
                v16 = us;

            if ( v15 < v16 )
                v16 = v15;

            if ( cs <= ls )
                v17 = ls;
            else
                v17 = cs;

            if ( us <= lus )
                v18 = lus;
            else
                v18 = us;

            if ( v17 > v18 )
                v18 = v17;

            if ( fabs( (int)(v18 - v16) ) > 300.0 )
            {
                arg.sklt = _colsubSkeleton;
                arg.pos.y = v18;
                kk = 1;
            }
        }
        if ( !kk )
        {
            UAskeleton::Data *skel = arg.sklt->GetSkelet();
            skel->POO[0].y = leftup.height;
            skel->POO[1].y = up.height;
            skel->POO[2].y = cur.height;
            skel->POO[3].y = left.height;
            skel->POO[4].y = cur.averg_height;

            sub_44DF60(skel, 0);
            sub_44DF60(skel, 1);
            sub_44DF60(skel, 2);
            sub_44DF60(skel, 3);
        }
    }

    // OpenNeoUA custom: seams reached by a terrain crater collide with their dug copy.
    ApplyTerrainCraterCollision(arg);
}

int sub_44D36C(const vec3d &v, int id, NC_STACK_skeleton *skeleton)
{
    UAskeleton::Data *sklt = skeleton->GetSkelet();

    int v7 = 0;

    const UAskeleton::Polygon &tr = sklt->polygons[id];
    float nX = fabs(tr.A);
    float nY = fabs(tr.B);
    float nZ = fabs(tr.C);

    float maxAx = (nX <= nY ? nY : nX );
    maxAx = (maxAx <= nZ ? nZ : maxAx);

    if ( maxAx == nX )
    {
        int prev = sklt->polygons[id].num_vertices - 1;

        for (int i = 0; i < sklt->polygons[id].num_vertices; i++)
        {
            const UAskeleton::Vertex &cur = sklt->POO[ sklt->polygons[id].v[i] ];
            const UAskeleton::Vertex &prv = sklt->POO[ sklt->polygons[id].v[prev] ];

            if ( ( (prv.z <= v.z && v.z < cur.z) ||
                    (cur.z <= v.z && v.z < prv.z) ) &&
                    prv.y + (cur.y - prv.y) * (v.z - prv.z) / (cur.z - prv.z) > v.y )
            {
                v7 = v7 == 0;
            }

            prev = i;
        }
    }
    else if ( maxAx == nY )
    {
        int prev = sklt->polygons[id].num_vertices - 1;

        for (int i = 0; i < sklt->polygons[id].num_vertices; i++)
        {
            const UAskeleton::Vertex &cur = sklt->POO[ sklt->polygons[id].v[i] ];
            const UAskeleton::Vertex &prv = sklt->POO[ sklt->polygons[id].v[prev] ];

            if ( ( (prv.z <= v.z && v.z < cur.z) ||
                    (cur.z <= v.z && v.z < prv.z) ) &&
                    prv.x + (cur.x - prv.x) * (v.z - prv.z) / (cur.z - prv.z) > v.x )
            {
                v7 = v7 == 0;
            }

            prev = i;
        }
    }
    else if ( maxAx == nZ )
    {
        int prev = sklt->polygons[id].num_vertices - 1;

        for (int i = 0; i < sklt->polygons[id].num_vertices; i++)
        {
            const UAskeleton::Vertex &cur = sklt->POO[ sklt->polygons[id].v[i] ];
            const UAskeleton::Vertex &prv = sklt->POO[ sklt->polygons[id].v[prev] ];

            if ( ( (prv.y <= v.y && v.y < cur.y) ||
                    (cur.y <= v.y && v.y < prv.y) ) &&
                    prv.x + (cur.x - prv.x) * (v.y - prv.y) / (cur.y - prv.y) > v.x )
            {
                v7 = v7 == 0;
            }

            prev = i;
        }
    }
    return v7;
}

// OpenNeoUA custom: is a point of a dug triangle's plane inside the triangle?
// Unlike sub_44D36C its border counts as inside. A dug surface has hundreds of
// small triangles on a regular lattice, so a ray often comes down exactly on a
// line or a corner they share: with the original rule each neighbour can leave
// that point to the other and the ray falls through the ground.
static bool DugTriangleHolds(const vec3d &p, const UAskeleton::Polygon &tr, const UAskeleton::Data *skel)
{
    // Seen along the axis the triangle faces most, as sub_44D36C does.
    const double nX = std::fabs(tr.A), nY = std::fabs(tr.B), nZ = std::fabs(tr.C);
    const int drop = (nX >= nY && nX >= nZ) ? 0 : (nY >= nZ ? 1 : 2);
    const auto flat = [drop](const vec3d &v, double *u, double *w)
    {
        *u = drop == 0 ? v.y : v.x;
        *w = drop == 2 ? v.y : v.z;
    };

    double u[3], w[3], pu, pw;
    for (int i = 0; i < 3; ++i)
        flat(skel->POO[tr.v[i]], &u[i], &w[i]);
    flat(p, &pu, &pw);

    // Signed distance from each side, with a hair of margin.
    const double margin = 0.02;
    bool left = true, right = true;
    for (int i = 0; i < 3; ++i)
    {
        const int next = (i + 1) % 3;
        const double eu = u[next] - u[i], ew = w[next] - w[i];
        const double length = std::sqrt(eu * eu + ew * ew);
        if ( length <= 0.0 )
            continue;
        const double side = (eu * (pw - w[i]) - ew * (pu - u[i])) / length;
        left = left && side >= -margin;
        right = right && side <= margin;
    }
    return left || right;
}

void NC_STACK_ypaworld::sub_44D8B8(ypaworld_arg136 *arg, const TSectorCollision &loc)
{
    UAskeleton::Data *skel = loc.sklt->GetSkelet();
    const auto testPolygon = [&](size_t i)
    {
        UAskeleton::Polygon &tr = skel->polygons[i];
        vec3d norm = tr.Normal();

        float v11 = norm.dot(arg->vect);
        if ( v11 > 0.0 )
        {
            float v19 = -(norm.dot( arg->stPos ) + tr.D) / v11;
            if ( v19 > 0.0 && v19 <= 1.0 && v19 < arg->tVal )
            {
                vec3d px = arg->vect * v19 + arg->stPos;

                // Triangles of a crater copy: see DugTriangleHolds.
                const bool inside = loc.craterGrid && tr.num_vertices == 3
                    ? DugTriangleHolds(px, tr, skel)
                    : sub_44D36C(px, i, loc.sklt) != 0;
                if ( inside )
                {
                    arg->isect = 1;
                    arg->tVal = v19;
                    arg->isectPos = loc.pos + px;
                    arg->polyID = i;
                    arg->skel = loc.sklt->GetSkelet();
                    arg->hitCell = loc.Cell;
                    arg->hitCollisionType = loc.CollisionType;
                    arg->hitSkelPos = loc.pos;
                }
            }
        }
    };

    // OpenNeoUA custom: a terrain crater surface tests only the polygons under the ray.
    if ( loc.craterGrid )
    {
        const vec3d end = arg->stPos + arg->vect;
        if ( loc.craterGrid->Query(std::min(arg->stPos.x, end.x), std::min(arg->stPos.z, end.z),
                                   std::max(arg->stPos.x, end.x), std::max(arg->stPos.z, end.z),
                                   testPolygon) )
            return;
    }

    for ( size_t i = 0; i < skel->polygons.size(); i++)
        testPolygon(i);
}

void NC_STACK_ypaworld::FFeedback_VehicleChanged()
{
    if ( _shellConfIsParsed )
    {
        if ( _preferences & (World::PREF_JOYDISABLE | World::PREF_FFDISABLE) )
            return;
    }

    if ( _userUnit )
    {
        _ffTimeStamp = _timeStamp;

        Input::Engine.ForceFeedback(Input::FF_STATE_STOP, Input::FF_TYPE_ALL);

        int effectType;
        float v13;
        float v14;
        float v15;
        float v16;
        float v17;
        float v18;
        float v19;
        float v22;
        float v24;
        float v25;

        switch ( _userUnit->_bact_type )
        {
        case BACT_TYPES_BACT:
            effectType = Input::FF_TYPE_HELIENGINE;
            v16 = 300.0;
            v13 = 800.0;
            v15 = 1.0;
            v14 = 2.0;
            v25 = 1.0;
            v18 = 0.0;
            v17 = 0.7;
            v24 = 0.3;
            v22 = 1.0;
            v19 = 0.5;
            break;

        case BACT_TYPES_TANK:
        case BACT_TYPES_CAR:
            effectType = Input::FF_TYPE_TANKENGINE;
            v16 = 200.0;
            v13 = 500.0;
            v15 = 0.6;
            v14 = 1.0;
            v25 = 1.0;
            v22 = 1.0;
            v17 = 0.1;
            v24 = 0.3;
            v19 = 0.4;
            v18 = 0.0;
            break;

        case BACT_TYPES_FLYER:
            effectType = Input::FF_TYPE_JETENGINE;
            v16 = 200.0;
            v13 = 500.0;
            v15 = 1.0;
            v14 = 2.0;
            v25 = 1.0;
            v18 = 0.0;
            v17 = 0.1;
            v24 = 0.3;
            v22 = 1.0;
            v19 = 0.75;
            break;

        default:
            effectType = -1;
            break;
        }

        if ( effectType != -1 )
        {
            float v4 = (_userUnit->_mass - v16) / (v13 - v16);
            float v5 = (_userUnit->_maxrot - v15) / (v14 - v15);

            float v21 = (v19 - v24) * v4 + v24;
            float v23 = (v18 - v22) * v4 + v22;

            float v20 = (v17 - v25) * v5 + v25;

            if ( v21 < v24)
                v21 = v24;
            else if (v21 > v19)
                v21 = v19;

            if ( v23 < v18 )
                v23 = v18;
            else if ( v23 > v22)
                v23 = v22;

            if ( v20 < v17)
                v20 = v17;
            else if ( v20 > v25)
                v20 = v25;

            _ffEffectType = effectType;
            _ffPeriod = v23;
            _ffMagnitude = v21;

            Input::Engine.ForceFeedback(Input::FF_STATE_START, effectType, v21, v23);
            Input::Engine.ForceFeedback(Input::FF_STATE_START, Input::FF_TYPE_ROTDAMPER, v20);
        }
    }
}

NC_STACK_ypabact *NC_STACK_ypaworld::yw_createUnit( int model_id)
{
    std::array<const std::string, 10> unit_classes_names
    {
        "dummy.class",      // 0
        "ypabact.class",    // 1
        "ypatank.class",    // 2
        "yparobo.class",    // 3
        "ypamissile.class", // 4
        "ypazepp.class",    // 5
        "ypaflyer.class",   // 6
        "ypaufo.class",     // 7
        "ypacar.class",     // 8
        "ypagun.class"      // 9
    };

    if ( model_id < 0 || (size_t)model_id >= unit_classes_names.size() )
        return nullptr;

    NC_STACK_ypabact *bacto = nullptr;

    // Find dead units
    for ( NC_STACK_ypabact * &unit : _deadCacheList )
    {
        if (unit->_bact_type == model_id)
        {
            bacto = unit;
            break;
        }
    }

    if ( !bacto )
    {
        bacto = Nucleus::CTFInit<NC_STACK_ypabact>(unit_classes_names[model_id],
            {{NC_STACK_ypabact::BACT_ATT_WORLD, this}} );

        if ( !bacto )
            return nullptr;
    }

    bacto->Renew(); // Reset bact

    bacto->_gid = bact_id;
    bacto->_owner = 0;

    bacto->_rotation = mat3x3::Ident();

    bact_id++;

    return bacto;
}

NC_STACK_ypabact *yw_FindLiveMissileByGidInList(World::MissileList &list, int32_t gid)
{
    for (NC_STACK_ypamissile *missile : list)
    {
        if ( missile->_gid == gid )
        {
            if ( missile->_kidRef.IsListType(World::BLIST_CACHE) || missile->_status == BACT_STATUS_DEAD )
                return nullptr;

            return missile;
        }

        NC_STACK_ypabact *kid = yw_FindLiveBactByGidInList(missile->_kidList, gid);
        if ( kid )
            return kid;

        NC_STACK_ypabact *childMissile = yw_FindLiveMissileByGidInList(missile->_missiles_list, gid);
        if ( childMissile )
            return childMissile;
    }

    return nullptr;
}

NC_STACK_ypabact *yw_FindLiveBactByGidInList(World::RefBactList &list, int32_t gid)
{
    for (NC_STACK_ypabact *unit : list)
    {
        if ( unit->_gid == gid )
        {
            if ( unit->_kidRef.IsListType(World::BLIST_CACHE) || unit->_status == BACT_STATUS_DEAD )
                return nullptr;

            return unit;
        }

        NC_STACK_ypabact *kid = yw_FindLiveBactByGidInList(unit->_kidList, gid);
        if ( kid )
            return kid;

        NC_STACK_ypabact *missile = yw_FindLiveMissileByGidInList(unit->_missiles_list, gid);
        if ( missile )
            return missile;
    }

    return nullptr;
}

NC_STACK_ypabact *NC_STACK_ypaworld::FindLiveBactByGid(int32_t gid)
{
    if ( gid <= 0 )
        return nullptr;

    return yw_FindLiveBactByGidInList(_unitsList, gid);
}

bool NC_STACK_ypaworld::IsAnyBuildingProcess(int owner) const
{
    for(const auto &it : _inBuildProcess)
    {
        if (it.second.Owner == owner)
            return true;
    }
    return false;
}

void NC_STACK_ypaworld::ypaworld_func64__sub6__sub0()
{
    for(int i = 0; i < 8; i++)
        _countUnitsPerOwner[i] = 0;

    for ( NC_STACK_ypabact * &robo : _unitsList )
    {
        if ( robo->_bact_type == BACT_TYPES_ROBO && robo->_status != BACT_STATUS_DEAD && robo->_status != BACT_STATUS_BEAM )
        {
            for( NC_STACK_ypabact * &comnd : robo->_kidList )
            {
                if ( comnd->_status != BACT_STATUS_DEAD && comnd->_status != BACT_STATUS_BEAM )
                {
                    if ( IsSpectatorBact(comnd) )
                        continue;

                    bool a4 = false;

                    if ( comnd->_bact_type == BACT_TYPES_GUN )
                    {
                        NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>( comnd );
                        a4 = gun->IsRoboGun();
                    }

                    if ( !a4 )
                    {
                        _countUnitsPerOwner[ comnd->_owner ]++;

                        for( NC_STACK_ypabact * &unit : comnd->_kidList )
                        {
                            if ( unit->_status != BACT_STATUS_DEAD && unit->_status != BACT_STATUS_BEAM && !IsSpectatorBact(unit) )
                                _countUnitsPerOwner[ unit->_owner ]++;
                        }
                    }
                }
            }
        }
    }
}

void ypaworld_func64__sub6(NC_STACK_ypaworld *yw)
{
    int v13[8];

    for (int i = 0; i < 8; i++)
        v13[i] = 0;

    for (const auto &ps : yw->_powerStations)
    {
        if (ps.second.pCell)
            v13[ ps.second.pCell->owner ] += ps.second.EffectivePower;
    }

    yw->ypaworld_func64__sub6__sub0();

    for (int i = 0; i < 8; i++)
    {
        v13[i] /= 2;

        if ( v13[i] <= 0 )
        {
            yw->_reloadRatioPositive[i] = 0;
            yw->_reloadRatioClamped[i] = 0;
        }
        else
        {
            int v15 = yw->_countSectorsPerOwner[i];

            if ( v15 < 0 )
                v15 = 0;

            yw->_reloadRatioClamped[i] = (float)v15 / (float)v13[i];
            yw->_reloadRatioPositive[i] = (float)v15 / (float)v13[i];

            if ( yw->_isNetGame )
            {
                if ( yw->_levelUnitLimitType == 1 )
                {
                    int v16 = yw->_countUnitsPerOwner[yw->_userRobo->_owner] - yw->_levelUnitLimit;

                    if ( v16 > 0 )
                    {
                        int v10 = (float)yw->_levelUnitLimitArg * 0.01 * (float)v16;

                        yw->_reloadRatioClamped[i] -= v10;
                        yw->_reloadRatioPositive[i] -= v10;
                    }
                }
            }

            if ( yw->_reloadRatioClamped[i] > 1.0 )
                yw->_reloadRatioClamped[i] = 1.0;
            else if ( yw->_reloadRatioClamped[i] < 0.0 )
                yw->_reloadRatioClamped[i] = 0;

            if ( yw->_reloadRatioPositive[i] < 0.0 )
                yw->_reloadRatioPositive[i] = 0;
        }
    }
}
