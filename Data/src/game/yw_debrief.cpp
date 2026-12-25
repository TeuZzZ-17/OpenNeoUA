// Debriefing screen: conquered sectors, kills, scores, time and tech upgrades.
#include <algorithm>
#include <cinttypes>
#include <limits>
#include <cstring>
#include <cmath>
#include "common/includes.h"
#include "game/yw.h"
#include "game/yw_internal.h"
#include "game/yw_game_ui_internal.h"
#include "gui/lstvw.h"
#include "gui/font.h"
#include "common/env.h"
#include "system/inivals.h"
#include "system/system.h"
#include "world/locations.h"
#include "game/yw_brif_parts.h"

// Debrif


void sub_449310(Common::FRect *rect)
{
    if ( rect->left > 1.0 )
        rect->left = 1.0;
    else if ( rect->left < -1.0 )
        rect->left = -1.0;

    if ( rect->top > 1.0 )
        rect->top = 1.0;
    else if ( rect->top < -1.0 )
        rect->top = -1.0;

    if ( rect->right > 1.0 )
        rect->right = 1.0;
    else if ( rect->right < -1.0 )
        rect->right = -1.0;

    if ( rect->bottom > 1.0 )
        rect->bottom = 1.0;
    else if ( rect->bottom < -1.0 )
        rect->bottom = -1.0;
}

void ypaworld_func158__sub4__sub1__sub6__sub0(NC_STACK_ypaworld *yw, TInputState *struc, TBriefengScreen *brf)
{
    brf->StartTime = brf->CurrTime;
    brf->Stage = TBriefengScreen::STAGE_SCALING;

    brf->MapBlitParams.pbitm = brf->MbmapImg->GetBitmap();

    float v21, v22;

    if ( yw->_mapSize.x > yw->_mapSize.y )
    {
        v21 = 1.0;
        v22 = (float)yw->_mapSize.y / (float)yw->_mapSize.x;
    }
    else if ( yw->_mapSize.y > yw->_mapSize.x )
    {
        v22 = 1.0;
        v21 = (float)yw->_mapSize.x / (float)yw->_mapSize.y;
    }
    else
    {
        v21 = 1.0;
        v22 = 1.0;
    }

    float v19 = 1.0 / (float)yw->_mapSize.y;
    float v20 = 1.0 / (float)yw->_mapSize.x;

    Common::Point tmp;
    if ( brf->ZoomFromGate )
    {
        tmp = yw->_levelInfo.Gates[ yw->_levelInfo.GateCompleteID ].CellId;
    }
    else
    {
        tmp = {yw->_mapSize.x / 2, yw->_mapSize.y / 2};
    }

    float v11 = 2.0 * ((float)tmp.y / (float)yw->_mapSize.y) - 1.0;
    float v12 = 2.0 * ((float)tmp.x / (float)yw->_mapSize.x) - 1.0;

    brf->MapBlitStart.left = v12 - v20;
    brf->MapBlitStart.top = v11 - v19;
    brf->MapBlitStart.right = v20 + v12;
    brf->MapBlitStart.bottom = v11 + v19;
    sub_449310(&brf->MapBlitStart);

    brf->MapBlitEnd.left = -0.4515625 - v21 * 0.4828125;
    brf->MapBlitEnd.top = -0.325 - v22 * 0.6083333333333334;
    brf->MapBlitEnd.right = brf->MapBlitEnd.left + v21 * 0.965625;
    brf->MapBlitEnd.bottom = brf->MapBlitEnd.top + v22 * 1.216666666666667;
    sub_449310(&brf->MapBlitEnd);

    brf->MapBlitParams.float4 = brf->MapBlitStart;
    brf->MapBlitParams.float14 = brf->MapBlitEnd;

    if ( yw->_GameShell )
        SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, 11);
}

void ypaworld_func158__sub4__sub1__sub6__sub1(NC_STACK_ypaworld *yw, TInputState *struc, TBriefengScreen *brf)
{
    int v4 = brf->CurrTime - brf->StartTime;

    if ( v4 >= 600 )
    {
        brf->MapBlitParams.float4 = Common::FRect(-1.0, -1.0, 1.0, 1.0);
        brf->MapBlitParams.float14 = brf->MapBlitEnd;
        brf->Stage = TBriefengScreen::STAGE_SCALEEND;
    }
    else
    {
        float v3 = v4 / 600.0;
        brf->MapBlitParams.float4.left = brf->MapBlitStart.left + (-1.0 - brf->MapBlitStart.left) * v3;
        brf->MapBlitParams.float4.top = brf->MapBlitStart.top + (-1.0 - brf->MapBlitStart.top) * v3;
        brf->MapBlitParams.float4.right = brf->MapBlitStart.right + (1.0 - brf->MapBlitStart.right) * v3;
        brf->MapBlitParams.float4.bottom = brf->MapBlitStart.bottom + (1.0 - brf->MapBlitStart.bottom) * v3;
        brf->MapBlitParams.float14 = brf->MapBlitEnd;
    }
}

void ypaworld_func158__sub4__sub1__sub6__sub2(NC_STACK_ypaworld *yw, TInputState *struc, TBriefengScreen *brf)
{
    brf->StartTime = brf->CurrTime;
    brf->Stage = TBriefengScreen::STAGE_PLAYER_RN;
    brf->LastFrameTimeStamp = 0;

    brf->OwnMap = yw->_lvlPrimevalOwnMap;
    brf->TypMap = yw->_lvlPrimevalTypeMap;

    for (int i = 0; i < 8; i++)
        brf->StatsGlobal[i] = yw->_alternateFactionDebrief ? World::TPlayerStatus() : yw->_playersStats[i];

    brf->StatsIngame.fill(World::TPlayerStatus());
    brf->PlasmaObtained = 0;

    brf->Upgrades.clear();
}

void yw_DebriefConqSector(NC_STACK_ypaworld *yw, TBriefengScreen *brf, World::History::Conq *arg, uint32_t time, uint32_t stime)
{
    uint32_t dtime = time - stime;

    brf->OwnMap(arg->secX, arg->secY) = arg->owner;

    if ( stime == brf->LastFrameTimeStamp )
    {
        arg->AddScore(&brf->StatsIngame);

        if ( yw->_GameShell )
            SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, 12);
    }

    if ( dtime < 30000 )
    {
        if ( arg->owner )
        {
            if ( brf->VectorGfx[3] )
            {
                float v20 = brf->MapBlitEnd.Width() / (float)yw->_mapSize.x;
                float v21 = brf->MapBlitEnd.Height() / (float)yw->_mapSize.y;

                float a3a = (float)arg->secX * v20 + brf->MapBlitEnd.left + v20 * 0.5;
                float a4a = (float)arg->secY * v21 + brf->MapBlitEnd.top + v21 * 0.5;

                float v19 = 1.0 - (float )dtime / 30000.0;

                if ( v19 > 1.0 )
                    v19 = 1.0;
                else if ( v19 < 0.0)
                    v19 = 0.0;

                float a9 = v20 * v19;
                float a10 = v21 * v19;

                yw_RenderVector2D(yw, brf->VectorGfx[3]->GetSkelet(), a3a, a4a, 1.0, 0.0, 0.0, 1.0, a9, a10,  yw->GetColor(arg->owner), nullptr, nullptr);
            }
        }
    }
}

void yw_DebriefVhclKill(NC_STACK_ypaworld *yw, TBriefengScreen *brf, World::History::VhclKill *arg, uint32_t time, uint32_t stime)
{
    int own = arg->owners & 7;
    uint32_t dtime = time - stime;

    if ( stime == brf->LastFrameTimeStamp )
    {
        arg->AddScore(&brf->StatsIngame);

        if ( yw->_GameShell )
            SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, 13);
    }

    if ( dtime < 120000 )
    {
        if ( brf->VectorGfx[1] )
        {
            float v12 = brf->MapBlitEnd.Width();
            float v13 = brf->MapBlitEnd.Height();

            float a3a = v12 * (arg->posX / 256.0) + brf->MapBlitEnd.left;
            float a4a = v13 * (arg->posY / 256.0) + brf->MapBlitEnd.top;

            float v25;

            if ( dtime >= 30000 )
            {
                v25 = 0.1;
            }
            else
            {
                v25 = 1.0 - dtime / 30000.0;

                if ( v25 < 0.1 )
                    v25 = 0.1;
                else if ( v25 > 1.0 )
                    v25 = 1.0;
            }

            float a9 = ((v12 / (float)yw->_mapSize.x) / 2.0) * v25;
            float a10 = ((v13 / (float)yw->_mapSize.y) / 2.0) * v25;

            yw_RenderVector2D(yw, brf->VectorGfx[1]->GetSkelet(), a3a, a4a, 1.0, 0.0, 0.0, 1.0, a9, a10, yw->GetColor(own), nullptr, nullptr);
        }
    }
}

void yw_DebriefVhclCreate(NC_STACK_ypaworld *yw, TBriefengScreen *brf, World::History::VhclCreate *arg, int time, int stime)
{
    int dtime = time - stime;
    if ( dtime < 45000 )
    {
        if ( brf->VectorGfx[1] )
        {
            float v13 = brf->MapBlitEnd.Width();
            float v14 = brf->MapBlitEnd.Height();

            float a3a = v13 * (arg->posX / 256.0) + brf->MapBlitEnd.left;
            float a4a = v14 * (arg->posY / 256.0) + brf->MapBlitEnd.top;

            float v22 = dtime / 45000.0;

            if ( v22 > 1.0 )
                v22 = 1.0;
            else if ( v22 < 0.0 )
                v22 = 0.0;

            float a9 = ((v13 / (float)yw->_mapSize.x) / 8.0) * v22;
            float a10 = ((v14 / (float)yw->_mapSize.y) / 8.0) * v22;

            yw_RenderVector2D(yw, brf->VectorGfx[1]->GetSkelet(), a3a, a4a, 1.0, 0.0, 0.0, 1.0, a9, a10, yw->GetColor(arg->owner), nullptr, nullptr);
        }
    }
}

void yw_DebriefPlasma(NC_STACK_ypaworld *yw, TBriefengScreen *brf,
                      World::History::Plasma *arg, uint32_t time, uint32_t stime)
{
    if ( stime == brf->LastFrameTimeStamp )
    {
        const uint64_t available = std::numeric_limits<uint64_t>::max()
                                 - brf->PlasmaObtained;
        brf->PlasmaObtained += std::min(arg->amount, available);

        if ( yw->_GameShell )
            SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, 14);
    }

    const uint32_t dtime = time - stime;
    if ( dtime >= 45000 || !brf->VectorGfx[0] )
        return;

    const float mapWidth = brf->MapBlitEnd.Width();
    const float mapHeight = brf->MapBlitEnd.Height();
    const float mapX = mapWidth * (arg->posX / 256.0f)
                     + brf->MapBlitEnd.left;
    const float mapY = mapHeight * (arg->posY / 256.0f)
                     + brf->MapBlitEnd.top;
    const float life = 1.0f - dtime / 45000.0f;
    const float markerScale = 0.25f + 0.75f * life;
    const float scaleX = ((mapWidth / (float)yw->_mapSize.x) / 3.0f)
                       * markerScale;
    const float scaleY = ((mapHeight / (float)yw->_mapSize.y) / 3.0f)
                       * markerScale;

    yw_RenderVector2D(yw, brf->VectorGfx[0]->GetSkelet(),
                      mapX, mapY, 1.0f, 0.0f, 0.0f, 1.0f,
                      scaleX, scaleY, yw->GetColor(arg->owner),
                      nullptr, nullptr);
}

void yw_DebriefAddTechUpgrade(NC_STACK_ypaworld *yw, TBriefengScreen *brf, World::History::Upgrade *arg)
{
    if ( !yw->_gameWasNetGame || arg->owner == yw->_userOwnerIdWasInNetGame )
    {
        for (auto &u : brf->Upgrades)
        {
            if ( u.upgradeType == arg->upgradeType && u.lastVhcl == arg->lastVhcl && u.lastWeapon == arg->lastWeapon && u.lastBuild == arg->lastBuild &&
                 u.lastAbility == arg->lastAbility )
                return;
        }

        //CHECKME if it needed to limit
        /*if ( brf->tp1_count >= 7 )
            brf->tp1_count = 6;*/

        brf->Upgrades.push_back(*arg);
    }
}

void yw_DebriefRenderSectorsOwners(NC_STACK_ypaworld *yw, TBriefengScreen *brf)
{
    float v3 = brf->MapBlitEnd.Width() / (float)yw->_mapSize.x;
    float v4 = brf->MapBlitEnd.Height() / (float)yw->_mapSize.y;

    float v19 = v3 / 10.0;
    float v16 = v4 / 10.0;

    float v21 = brf->MapBlitEnd.top + v4 * 0.5;

    for (int yy = 0; yy < yw->_mapSize.y; yy++)
    {
        float v23 = brf->MapBlitEnd.left + v3 * 0.5;

        uint8_t *ownmap = brf->OwnMap.Line(yy);

        for (int xx = 0; xx < yw->_mapSize.x; xx++)
        {
            int owner = *ownmap;

            if ( owner != 0 )
            {
                if ( yw->IsGamePlaySector( {xx, yy} ) )
                {
                    Common::FLine arg198;
                    Common::FLine arg198_1;

                    arg198.x1 = v23 - v19;
                    arg198.y1 = v21;
                    arg198.x2 = v19 + v23;
                    arg198.y2 = v21;

                    arg198_1.x1 = v23;
                    arg198_1.y1 = v21 - v16;
                    arg198_1.x2 = v23;
                    arg198_1.y2 = v21 + v16;

                    GFX::Engine.raster_func217( yw->GetColor(owner) );
                    GFX::Engine.raster_func198(arg198);
                    GFX::Engine.raster_func198(arg198_1);
                }
            }

            v23 += v3;
            ownmap++;
        }

        v21 += v4;
    }
}

void ypaworld_func158__sub4__sub1__sub6__sub3__sub6(NC_STACK_ypaworld *yw, TBriefengScreen *brf)
{
    int v14 = (yw->_screenSize.x / 2) * -0.934375;
    int v13 = (yw->_screenSize.x / 2) * 0.03125;
    int v16 = (yw->_screenSize.y / 2) * -0.985; // level name as high as possible, clear of the map grid

    const std::string v7 = yw->GetLevelName(yw->_levelInfo);

    CmdStream cmdBuff;
    cmdBuff.reserve(264);

    FontUA::select_tileset(&cmdBuff, 16);
    FontUA::set_center_xpos(&cmdBuff, v14);
    FontUA::set_center_ypos(&cmdBuff, v16);

    FontUA::set_txtColor(&cmdBuff, yw->_iniColors[66].r, yw->_iniColors[66].g, yw->_iniColors[66].b);

    FontUA::FormateCenteredSkipableItem(yw->_guiTiles[16].get(), &cmdBuff, v7, v13 - v14);

    FontUA::set_end(&cmdBuff);

    GFX::Engine.ProcessDrawSeq(cmdBuff);
}

void yw_DebriefKillsTitleLine(NC_STACK_ypaworld *yw, TBriefengScreen *brf, CmdStream *in, int a4)
{
    FontUA::set_txtColor(in, yw->_iniColors[67].r, yw->_iniColors[67].g, yw->_iniColors[67].b);
    FontUA::ColumnItem elms[3];

    elms[0].txt = Locale::Text::Advanced(Locale::ADV_KILLSFACTION);
    elms[0].spaceChar = 32;
    elms[0].prefixChar = 0;
    elms[0].postfixChar = 0;
    elms[0].width = a4 * 0.4;
    elms[0].flags = 36;
    elms[0].fontID = 15;

    elms[1].txt = Locale::Text::Advanced(Locale::ADV_KILLSBYPLAYER);
    elms[1].fontID = 15;
    elms[1].width = a4 * 0.3;
    elms[1].spaceChar = 32;
    elms[1].flags = 36;
    elms[1].prefixChar = 0;
    elms[1].postfixChar = 0;

    elms[2].txt = Locale::Text::Advanced(Locale::ADV_KILLSALL);
    elms[2].width = a4 * 0.3;
    elms[2].fontID = 15;
    elms[2].spaceChar = 32;
    elms[2].flags = 36;
    elms[2].prefixChar = 0;
    elms[2].postfixChar = 0;

    FormateColumnItem(yw, in, 3, elms);
}

// Highest status first; equal ones keep the owner order.
static void yw_SortByStatus(debrif_t1 *first, int count)
{
    std::stable_sort(first, first + count, [](const debrif_t1 &a, const debrif_t1 &b) { return a.status > b.status; });
}

void yw_DebriefKillsScore(NC_STACK_ypaworld *yw, TBriefengScreen *brf, CmdStream *in, int a4)
{
    int a2 = 0;

    debrif_t1 v28[8];

    for (int i = 0; i < 8; i++)
    {
        if ( (1 << i) & yw->_levelInfo.OwnerMask )
        {
            v28[a2].owner = i;
            v28[a2].status = brf->StatsIngame[i].DestroyedUnits;
            a2++;
        }
    }

    yw_SortByStatus(v28, a2);


    for (int i = 0; i < a2; i++)
    {
        int clr_id;
        std::string who;

        switch ( v28[i].owner )
        {
        case 1:
            who = Locale::Text::Advanced(Locale::ADV_RESIST);
            clr_id = 1;
            break;

        case 2:
            who = Locale::Text::Advanced(Locale::ADV_SULG);
            clr_id = 2;
            break;

        case 3:
            who = Locale::Text::Advanced(Locale::ADV_MYKO);
            clr_id = 3;
            break;

        case 4:
            who = Locale::Text::Advanced(Locale::ADV_TAER);
            clr_id = 4;
            break;

        case 5:
            who = Locale::Text::Advanced(Locale::ADV_BLKSCT);
            clr_id = 5;
            break;

        case 6:
            who = Locale::Text::Advanced(Locale::ADV_GHOR);
            clr_id = 6;
            break;

        default:
            who = Locale::Text::Advanced(Locale::ADV_NEUTRAL);
            clr_id = 7;
            break;
        }

        FontUA::ColumnItem elms[3];

        FontUA::set_txtColor(in, yw->_iniColors[clr_id].r, yw->_iniColors[clr_id].g, yw->_iniColors[clr_id].b);

        elms[0].txt = who;
        elms[0].spaceChar = 32;
        elms[0].fontID = 15;
        elms[0].width = a4 * 0.4;
        elms[0].prefixChar = 0;
        elms[0].postfixChar = 0;
        elms[0].flags = 36;

        if ( yw->_gameWasNetGame || v28[i].owner == yw->_playerOwner )
            elms[1].txt = fmt::sprintf("%d", brf->StatsIngame[ v28[i].owner ].DestroyedByUser);
        else
            elms[1].txt = "-";
        elms[1].spaceChar = 32;
        elms[1].fontID = 15;
        elms[1].prefixChar = 0;
        elms[1].postfixChar = 0;
        elms[1].flags = 36;
        elms[1].width = a4 * 0.3;

        elms[2].txt = fmt::sprintf("%d", brf->StatsIngame[ v28[i].owner ].DestroyedUnits);
        elms[2].width = a4 * 0.3;
        elms[2].fontID = 15;
        elms[2].spaceChar = 32;
        elms[2].flags = 36;
        elms[2].prefixChar = 0;
        elms[2].postfixChar = 0;

        FormateColumnItem(yw, in, 3, elms);

        FontUA::next_line(in);
    }
}

void yw_DebriefMPlayScoreTitle(NC_STACK_ypaworld *yw, CmdStream *in, int a4)
{
    FontUA::set_txtColor(in, yw->_iniColors[67].r, yw->_iniColors[67].g, yw->_iniColors[67].b);

    FontUA::ColumnItem elm;

    elm.txt = Locale::Text::Advanced(Locale::ADV_SCORE);
    elm.width = a4;
    elm.spaceChar = 32;
    elm.fontID = 15;
    elm.prefixChar = 0;
    elm.postfixChar = 0;
    elm.flags = 36;

    FormateColumnItem(yw, in, 1, &elm);
}

void yw_DebriefMPlayScore(NC_STACK_ypaworld *yw, TBriefengScreen *brf, CmdStream *in, int a4)
{
    if ( yw->_gameWasNetGame )
    {
        yw_DebriefMPlayScoreTitle(yw, in, a4);

        FontUA::next_line(in);

        debrif_t1 v32[8];
        int a2 = 0;

        for (int i = 0; i < 8; i++)
        {
            if ( (1 << i) & yw->_levelInfo.OwnerMask )
            {
                v32[a2].owner = i;
                v32[a2].status = brf->StatsIngame[i].Score;
                a2++;
            }
        }

        yw_SortByStatus(v32, a2);

        for (int i = 0; i < a2; i++)
        {
            int clr_id;
            std::string who;

            switch ( v32[i].owner )
            {
            case 1:
                who = Locale::Text::Advanced(Locale::ADV_RESIST);
                clr_id = 1;
                break;

            case 2:
                who = Locale::Text::Advanced(Locale::ADV_SULG);
                clr_id = 2;
                break;

            case 3:
                who = Locale::Text::Advanced(Locale::ADV_MYKO);
                clr_id = 3;
                break;

            case 4:
                who = Locale::Text::Advanced(Locale::ADV_TAER);
                clr_id = 4;
                break;

            case 5:
                who = Locale::Text::Advanced(Locale::ADV_BLKSCT);
                clr_id = 5;
                break;

            case 6:
                who = Locale::Text::Advanced(Locale::ADV_GHOR);
                clr_id = 6;
                break;

            default:
                who = Locale::Text::Advanced(Locale::ADV_NEUTRAL);
                clr_id = 7;
                break;
            }

            FontUA::set_txtColor(in, yw->_iniColors[clr_id].r, yw->_iniColors[clr_id].g, yw->_iniColors[clr_id].b);

            FontUA::ColumnItem a4a[2];

            a4a[0].txt = who;
            a4a[0].spaceChar = 32;
            a4a[0].fontID = 15;
            a4a[0].prefixChar = 0;
            a4a[0].postfixChar = 0;
            a4a[0].flags = 36;
            a4a[0].width = a4 * 0.5;

            a4a[1].txt = fmt::sprintf("%d", brf->StatsIngame[ v32[i].owner ].Score);
            a4a[1].width = a4 * 0.5;
            a4a[1].fontID = 15;
            a4a[1].spaceChar = 32;
            a4a[1].flags = 36;
            a4a[1].prefixChar = 0;
            a4a[1].postfixChar = 0;

            FormateColumnItem(yw, in, 2, a4a);

            FontUA::next_line(in);
        }
    }
    else
    {
        FontUA::set_txtColor(in, yw->_iniColors[67].r, yw->_iniColors[67].g, yw->_iniColors[67].b);

        FontUA::ColumnItem v35[2];

        if ( yw->IsPlasmaCurrencyEnabled() )
        {
            v35[0].txt = Locale::Text::OpenUA(Locale::OUA_PLASMA_OBTAINED);
            v35[0].spaceChar = 32;
            v35[0].prefixChar = 0;
            v35[0].postfixChar = 0;
            v35[0].width = a4 * 0.7;
            v35[0].fontID = 15;
            v35[0].flags = 36;

            v35[1].txt = fmt::sprintf("%" PRIu64, brf->PlasmaObtained);
            v35[1].fontID = 15;
            v35[1].spaceChar = 32;
            v35[1].prefixChar = 0;
            v35[1].width = a4 * 0.3;
            v35[1].postfixChar = 0;
            v35[1].flags = 36;

            FormateColumnItem(yw, in, 2, v35);
            FontUA::next_line(in);
        }

        v35[0].txt = Locale::Text::Advanced(Locale::ADV_SCOREMISSION);
        v35[0].spaceChar = 32;
        v35[0].prefixChar = 0;
        v35[0].postfixChar = 0;
        v35[0].width = a4 * 0.7;
        v35[0].fontID = 15;
        v35[0].flags = 36;

        v35[1].txt = fmt::sprintf("%d", brf->StatsIngame[yw->_playerOwner].Score);
        v35[1].fontID = 15;
        v35[1].spaceChar = 32;
        v35[1].prefixChar = 0;
        v35[1].width = a4 * 0.3;
        v35[1].postfixChar = 0;
        v35[1].flags = 36;

        FormateColumnItem(yw, in, 2, v35);

        FontUA::next_line(in);

        v35[0].txt = Locale::Text::Advanced(Locale::ADV_SCOREOVERALL);
        v35[0].flags = 36;
        v35[0].spaceChar = 32;
        v35[0].width = a4 * 0.7;
        v35[0].prefixChar = 0;
        v35[0].postfixChar = 0;
        v35[0].fontID = 15;



        v35[1].txt = fmt::sprintf("%d", brf->StatsIngame[yw->_playerOwner].Score + brf->StatsGlobal[yw->_playerOwner].Score);
        v35[1].fontID = 15;
        v35[1].spaceChar = 32;
        v35[1].postfixChar = 0;
        v35[1].width = a4 * 0.3;
        v35[1].prefixChar = 0;
        v35[1].flags = 36;

        FormateColumnItem(yw, in, 2, v35);

        FontUA::next_line(in);
    }
}

void yw_DebriefRenderTime(NC_STACK_ypaworld *yw, TBriefengScreen *brf, CmdStream *in, int a4)
{
    FontUA::set_txtColor(in, yw->_iniColors[67].r, yw->_iniColors[67].g, yw->_iniColors[67].b);

    if ( yw->_gameWasNetGame )
    {
        FontUA::ColumnItem v30[2];
        v30[0].txt = Locale::Text::Advanced(Locale::ADV_PLAYTIME);
        v30[0].spaceChar = 32;
        v30[0].prefixChar = 0;
        v30[0].postfixChar = 0;
        v30[0].width = a4 * 0.7;
        v30[0].flags = 36;
        v30[0].fontID = 15;

        int v12 = brf->LastFrameTimeStamp / 1024;

        v30[1].txt = fmt::sprintf("%02d:%02d:%02d", v12 / 60 / 60, v12 / 60 % 60, v12 % 60);
        v30[1].fontID = 15;
        v30[1].spaceChar = 32;
        v30[1].prefixChar = 0;
        v30[1].postfixChar = 0;
        v30[1].flags = 36;
        v30[1].width = a4 * 0.3;

        FormateColumnItem(yw, in, 2, v30);
    }
    else
    {

        FontUA::ColumnItem a4a[2];
        a4a[0].txt = Locale::Text::Advanced(Locale::ADV_MISSIONTIME);
        a4a[0].spaceChar = 32;
        a4a[0].prefixChar = 0;
        a4a[0].postfixChar = 0;
        a4a[0].width = a4 * 0.7;
        a4a[0].flags = 36;
        a4a[0].fontID = 15;

        int v19 = brf->LastFrameTimeStamp / 1024;

        a4a[1].txt = fmt::sprintf("%02d:%02d:%02d", v19 / 60 / 60, v19 / 60 % 60, v19 % 60);
        a4a[1].width = a4 * 0.3;
        a4a[1].fontID = 15;
        a4a[1].spaceChar = 32;
        a4a[1].prefixChar = 0;
        a4a[1].postfixChar = 0;
        a4a[1].flags = 36;

        FormateColumnItem(yw, in, 2, a4a);

        FontUA::next_line(in);

        a4a[0].txt = Locale::Text::Advanced(Locale::ADV_OVERALLTIME);
        a4a[0].flags = 36;
        a4a[0].spaceChar = 32;
        a4a[0].width = a4 * 0.7;
        a4a[0].prefixChar = 0;
        a4a[0].postfixChar = 0;
        a4a[0].fontID = 15;

        v19 = (brf->LastFrameTimeStamp + brf->StatsGlobal[yw->_playerOwner].ElapsedTime) / 1024;

        a4a[1].txt = fmt::sprintf("%02d:%02d:%02d", v19 / 60 / 60, v19 / 60 % 60, v19 % 60);
        a4a[1].fontID = 15;
        a4a[1].spaceChar = 32;
        a4a[1].width = a4 * 0.3;
        a4a[1].prefixChar = 0;
        a4a[1].postfixChar = 0;
        a4a[1].flags = 36;

        FormateColumnItem(yw, in, 2, a4a);
    }

    FontUA::next_line(in);
}

void yw_DebriefScoreTable(NC_STACK_ypaworld *yw, TBriefengScreen *brf, CmdStream *in)
{
    FontUA::select_tileset(in, 15);
    FontUA::set_center_xpos(in, ((yw->_screenSize.x / 2) * 0.15) );
    FontUA::set_center_ypos(in, ((yw->_screenSize.y / 2) * -0.821) );

    int v14 = (yw->_screenSize.x / 2) * 0.796875;

    yw_DebriefKillsTitleLine(yw, brf, in, v14);

    FontUA::next_line(in);

    yw_DebriefKillsScore(yw, brf, in, v14);

    FontUA::next_line(in);

    yw_DebriefMPlayScore(yw, brf, in, v14);

    FontUA::next_line(in);

    yw_DebriefRenderTime(yw, brf, in, v14);
}

void yw_DebriefTechUpgradeLine(NC_STACK_ypaworld *yw, TBriefengScreen *brf, const World::History::Upgrade &upg, CmdStream *in, int a5)
{
    int lastWeapon = upg.lastWeapon;
    int lastVhcl   = upg.lastVhcl;
    int lastBuild  = upg.lastBuild;

    if ( lastVhcl == 0 && lastWeapon != 0 )
    {
        int i = 0;
        for (const World::TVhclProto &vhcl : yw->_vhclProtos)
        {
            if (vhcl.weapon == lastWeapon)
            {
                lastVhcl = i;
                break;
            }

            i++;
        }

        if ( !lastVhcl && !upg.lastAbility )
            return;
    }

    if ( lastWeapon == 0 && lastVhcl != 0 )
    {
        lastWeapon = yw->_vhclProtos[ lastVhcl ].weapon;

        if ( lastWeapon == -1 )
            lastWeapon = 0;
    }

    World::TVhclProto *vhcl = nullptr;
    World::TWeapProto *wpn  = nullptr;
    World::TBuildingProto *bld = nullptr;

    if ( lastVhcl && lastVhcl < (int32_t)yw->_vhclProtos.size() )
        vhcl = &yw->_vhclProtos.at(lastVhcl);

    if ( lastBuild && lastBuild < (int32_t)yw->_buildProtos.size() )
        bld = &yw->_buildProtos.at(lastBuild);

    if ( lastWeapon && lastWeapon < (int32_t)yw->_weaponProtos.size() )
        wpn = &yw->_weaponProtos.at(lastWeapon);

    std::string v13 = " ";
    std::string v14 = " ";
    std::string v33 = " ";

    if ( vhcl )
    {
        v33 = yw->GetVehicleName(*vhcl);
    }
    else if ( bld )
    {
        if ( yw->_gameWasNetGame )
            v33 = yw->GetBuildingName(*bld, true);
        else
            v33 = yw->GetBuildingName(*bld, false);
    }

    switch ( upg.upgradeType )
    {
    case World::UPGRADE_WEAPON:
        if ( wpn )
        {
            if ( vhcl )
            {
                v13 = Locale::Text::Advanced(Locale::ADV_WEAPONUPG);

                int minWeaponCount = 1;
                int maxWeaponCount = 1;
                vhcl->GetWeaponProjectileCountRange(
                    0, minWeaponCount, maxWeaponCount);

                int minDisplayCount = minWeaponCount;
                int maxDisplayCount = maxWeaponCount;
                wpn->GetCombinedProjectileCountRange(
                    minWeaponCount, maxWeaponCount,
                    minDisplayCount, maxDisplayCount);

                std::string countSuffix;
                if ( maxDisplayCount > 1 )
                {
                    if ( minDisplayCount == maxDisplayCount )
                        countSuffix = fmt::sprintf("x%d", maxDisplayCount);
                    else
                        countSuffix = fmt::sprintf("x%d-%d",
                                                   minDisplayCount,
                                                   maxDisplayCount);
                }

                const float weaponRate = wpn->GetDisplayEnergyPerSecond(&yw->_weaponProtos);
                if ( weaponRate > 0.0f )
                {
                    v14 = fmt::sprintf("(%s%s)",
                                       yw_FormatInfoDamageRate((int)std::lround(weaponRate)).c_str(),
                                       countSuffix.c_str());
                }
                else
                {
                    v14 = fmt::sprintf("(%d%s)", wpn->GetDisplayEnergy(&yw->_weaponProtos) / 100,
                                       countSuffix.c_str());
                }
            }
        }
        break;

    case World::UPGRADE_ARMOR:
        if ( vhcl )
        {
            v13 = Locale::Text::Advanced(Locale::ADV_ARMORUPG);

            v14 = fmt::sprintf("(%d%%)", vhcl->shield);
        }
        break;

    case World::UPGRADE_VEHICLE:
        if ( vhcl )
        {
            v13 = Locale::Text::Advanced(Locale::ADV_NEWVEHICLE);
        }
        break;

    case World::UPGRADE_BUILDING:
        if ( bld )
        {
            v13 = Locale::Text::Advanced(Locale::ADV_NEWBUILDING);
        }
        break;

    case World::UPGRADE_RADARE:
        if ( vhcl )
        {
            v13 = Locale::Text::Advanced(Locale::ADV_RADARUPG);
        }
        break;

    case World::UPGRADE_BLDVHCL:
        if ( vhcl )
        {
            if ( bld )
            {
                if ( yw->_gameWasNetGame )
                    v14 = yw->GetBuildingName(*bld, true);
                else
                    v14 = yw->GetBuildingName(*bld, false);

                v13 = Locale::Text::Advanced(Locale::ADV_COMBINEDUPG);
            }
        }
        break;

    case World::UPGRADE_GENERIC:
        v13 = Locale::Text::Advanced(Locale::ADV_GENERICUPG);
        break;

    default:
        break;
    }

    // A GEM that unlocked only a special ability names it instead of the empty generic row.
    const World::TSpecialAbilityProfile *ability = vhcl || bld ? nullptr : yw->FindSpecialAbility(upg.lastAbility);
    if ( ability )
    {
        v13 = Locale::Text::OpenUA(Locale::OUA_GEM_NEW_ABILITY);
        v33 = ability->DisplayName();
    }

    FontUA::ColumnItem elm[3];

    elm[0].txt = v13;
    elm[0].spaceChar = 32;
    elm[0].flags = 36;
    elm[0].prefixChar = 0;
    elm[0].postfixChar = 0;
    elm[0].width = a5 * 0.48;
    elm[0].fontID = 15;

    elm[1].flags = 36;
    elm[1].fontID = 15;
    elm[1].spaceChar = 32;
    elm[1].prefixChar = 0;
    elm[1].postfixChar = 0;
    elm[1].txt = v33;
    elm[1].width = a5 * 0.3;

    elm[2].flags = 36;
    elm[2].fontID = 15;
    elm[2].spaceChar = 32;
    elm[2].prefixChar = 0;
    elm[2].postfixChar = 0;
    elm[2].width = a5 * 0.22;
    elm[2].txt = v14;

    FontUA::FormateColumnItem(yw, in, 3, elm);

    FontUA::next_line(in);
}

void yw_DebriefTechUpgradesTable(NC_STACK_ypaworld *yw, TBriefengScreen *brf, CmdStream *in)
{
    FontUA::select_tileset(in, 15);
    FontUA::set_center_xpos(in, ((yw->_screenSize.x / 2) * -0.9875) );
    FontUA::set_center_ypos(in, ((yw->_screenSize.y / 2) * 0.35) );

    FontUA::set_txtColor(in, yw->_iniColors[67].r, yw->_iniColors[67].g, yw->_iniColors[67].b);

    for ( const auto &upg : brf->Upgrades )
        yw_DebriefTechUpgradeLine(yw, brf, upg, in,  (yw->_screenSize.x / 2) * 0.984375 );
}

void yw_DebriefRunDebrief(NC_STACK_ypaworld *yw, TInputState *struc, TBriefengScreen *brf)
{
    CmdStream cmdbuf;
    cmdbuf.reserve(2048);

    uint32_t dtime = brf->CurrTime - brf->StartTime;

    yw_DebriefRenderSectorsOwners(yw, brf);

    yw_DebriefScoreTable(yw, brf, &cmdbuf);
    yw_DebriefTechUpgradesTable(yw, brf, &cmdbuf);

    FontUA::set_end(&cmdbuf);

    uint32_t lastFrameTimeStamp = 0;

    GFX::Engine.ProcessDrawSeq(cmdbuf);

    int v26 = 0;



    if ( brf->Stage == TBriefengScreen::STAGE_PLAYER_RN )
    {
        bool readLoop = true;
        auto reader = yw->_history.GetReader();

        World::History::Instance HistDecoders;

        while (readLoop && !reader.Eof())
        {
            World::History::Record *decoder = HistDecoders[ reader.ReadU8() ];
            if (decoder)
            {
                World::History::FillDecoderBStrm(decoder, &reader);

                switch(decoder->type)
                {
                case World::History::TYPE_FRAME:
                {
                    World::History::Frame *frm = static_cast<World::History::Frame *>(decoder);

                    lastFrameTimeStamp = frm->TimeStamp;

                    if ( lastFrameTimeStamp >= brf->LastFrameTimeStamp )
                        brf->LastFrameTimeStamp = lastFrameTimeStamp;

                    if ( lastFrameTimeStamp >= dtime )
                    {
                        v26 = 1;
                        readLoop = false;
                    }
                }
                break;

                case World::History::TYPE_CONQ:
                    yw_DebriefConqSector(yw, brf, static_cast<World::History::Conq *>(decoder), dtime, lastFrameTimeStamp);
                    break;

                case World::History::TYPE_VHCLKILL:
                    yw_DebriefVhclKill(yw, brf, static_cast<World::History::VhclKill *>(decoder), dtime, lastFrameTimeStamp);
                    break;

                case World::History::TYPE_VHCLCREATE:
                    yw_DebriefVhclCreate(yw, brf, static_cast<World::History::VhclCreate *>(decoder), dtime, lastFrameTimeStamp);
                    break;

                case World::History::TYPE_PLASMA:
                    yw_DebriefPlasma(yw, brf,
                                     static_cast<World::History::Plasma *>(decoder),
                                     dtime, lastFrameTimeStamp);
                    break;

                case World::History::TYPE_POWERST:
                    if ( lastFrameTimeStamp == brf->LastFrameTimeStamp )
                    {
                        decoder->AddScore(&brf->StatsIngame);

                        if ( yw->_GameShell )
                            SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, 14);
                    }
                    break;

                case World::History::TYPE_UPGRADE:
                    if ( lastFrameTimeStamp == brf->LastFrameTimeStamp )
                    {
                        decoder->AddScore(&brf->StatsIngame);
                        yw_DebriefAddTechUpgrade(yw, brf, static_cast<World::History::Upgrade *>(decoder));

                        if ( yw->_GameShell )
                            SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, 14);

                    }
                    break;

                default:
                    readLoop = false;
                    break;
                }
            }
            else
            {
                readLoop = false;
            }
        }

        if ( !v26 )
        {
            brf->Stage = TBriefengScreen::STAGE_PLAYER_END;
            if ( yw->_gameWasNetGame )
            {
                brf->StatsIngame = yw->_gameplayStats;
            }
        }
    }

    ypaworld_func158__sub4__sub1__sub6__sub3__sub6(yw, brf);
}

void yw_debriefUpdate(NC_STACK_ypaworld *yw, TInputState *inpt)
{
    TBriefengScreen *brf = &yw->_briefScreen;

    if ( yw->_briefScreen.TimerStatus == TBriefengScreen::TIMER_NORMAL )
    {
        if ( brf->Stage == TBriefengScreen::STAGE_PLAYER_RN )
        {
            brf->CurrTime += 60 * inpt->Period;
        }
        else if ( brf->Stage != TBriefengScreen::STAGE_PLAYER_END )
        {
            brf->CurrTime += inpt->Period;
        }
    }
    else if ( yw->_briefScreen.TimerStatus == TBriefengScreen::TIMER_STOP )
    {
        inpt->Period = 1;
    }
    else if ( yw->_briefScreen.TimerStatus == TBriefengScreen::TIMER_RESTART )
    {
        brf->TimerStatus = TBriefengScreen::TIMER_NORMAL;
        brf->Stage = TBriefengScreen::STAGE_PLAYER_ST;
    }

    if ( brf->Stage != TBriefengScreen::STAGE_LOADED )
    {
        if ( brf->BriefingMapImg )
        {
            GFX::rstr_arg204 arg204;
            arg204.pbitm = brf->BriefingMapImg->GetBitmap();

            arg204.float4 = Common::FRect(-1.0, -1.0, 1.0, 1.0);
            arg204.float14 = Common::FRect(-1.0, -1.0, 1.0, 1.0);

            GFX::Engine.raster_func204(&arg204);
        }

        GFX::Engine.raster_func204(&brf->MapBlitParams);
        yw_RenderBriefingLocations(yw, brf, true, 0);
    }

    switch ( brf->Stage )
    {
    case TBriefengScreen::STAGE_LOADED:
        ypaworld_func158__sub4__sub1__sub6__sub0(yw, inpt, brf);
        break;

    case TBriefengScreen::STAGE_SCALING:
        ypaworld_func158__sub4__sub1__sub6__sub1(yw, inpt, brf);
        break;

    case TBriefengScreen::STAGE_SCALEEND:
        brf->Stage = TBriefengScreen::STAGE_PLAYER_ST;
        break;

    case TBriefengScreen::STAGE_PLAYER_ST:
        ypaworld_func158__sub4__sub1__sub6__sub2(yw, inpt, brf);
        break;

    case TBriefengScreen::STAGE_PLAYER_RN:
    case TBriefengScreen::STAGE_PLAYER_END:
        yw_DebriefRunDebrief(yw, inpt, brf);
        break;

    default:
        break;
    }

    // Location names last, so no map icon covers them.
    if ( brf->Stage != TBriefengScreen::STAGE_LOADED )
        yw_RenderBriefingLocations(yw, brf, true, 1);
}
