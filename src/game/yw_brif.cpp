// Briefing and debriefing screens.
// Split from this file:
//   yw_debrief.cpp - Debriefing screen: conquered sectors, kills, scores, time and tech upgrades
//   shared declarations: yw_brif_parts.h
#include <inttypes.h>
#include <limits>
#include <string.h>
#include "common/includes.h"
#include "game/yw.h"
#include "game/yw_internal.h"
#include "gui/lstvw.h"
#include "gui/font.h"
#include "common/env.h"
#include "system/inivals.h"
#include "system/system.h"
#include "world/locations.h"
#include "game/yw_brif_parts.h"

extern GuiList stru_5C91D0;

void ypaworld_func158__sub4__sub1__sub4__sub3(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    SFXEngine::SFXe.StopMusicTrack();
    if ( yw->_GameShell->missiontrack )
    {
        SFXEngine::SFXe.SetMusicTrack(yw->_GameShell->missiontrack, yw->_GameShell->missiontrack__adv.min_delay, yw->_GameShell->missiontrack__adv.max_delay);
        SFXEngine::SFXe.PlayMusicTrack();
    }

    brf->StartTime = brf->CurrTime;
    brf->Stage = TBriefengScreen::STAGE_SCALING;

    brf->MapBlitParams.pbitm = brf->MbmapImg->GetBitmap();

    brf->MapBlitStart.left = -0.4515625;
    brf->MapBlitStart.top = -0.324999988079;
    brf->MapBlitStart.right = brf->MapBlitStart.left;
    brf->MapBlitStart.bottom = brf->MapBlitStart.top;

    float v17, v16;

    if ( yw->_mapSize.x == yw->_mapSize.y )
    {
        v17 = 1.0;
        v16 = 1.0;
    }
    else if (yw->_mapSize.x < yw->_mapSize.y)
    {
        v16 = 1.0;
        v17 = (float)yw->_mapSize.x / (float)yw->_mapSize.y;
    }
    else if (yw->_mapSize.x > yw->_mapSize.y)
    {
        v17 = 1.0;
        v16 = (float)yw->_mapSize.y / (float)yw->_mapSize.x;
    }

    brf->MapBlitParams.float4 = Common::FRect(-1.0, -1.0, 1.0, 1.0);

    brf->MapBlitEnd.left = -0.4515625 - v17 * 0.4828125;
    brf->MapBlitEnd.top = -0.325 - v16 * 0.6083333333333334;
    brf->MapBlitEnd.right = brf->MapBlitEnd.left + v17 * 0.965625;
    brf->MapBlitEnd.bottom = brf->MapBlitEnd.top + v16 * 1.216666666666667;
    brf->MapBlitParams.float14 = brf->MapBlitStart;
    brf->TextTime = 0;
    brf->PreTextTime = brf->CurrTime;
}

void ypaworld_func158__sub4__sub1__sub4__sub4(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    int v5 = brf->CurrTime - brf->StartTime;

    if ( v5 >= 600 )
    {
        brf->MapBlitParams.float14 = brf->MapBlitEnd;
        brf->Stage = TBriefengScreen::STAGE_SCALEEND;

        GFX::displ_arg263 v4;
        if (yw->_mousePointers[5])
            v4.bitm = yw->_mousePointers[5]->GetBitmap();
        v4.pointer_id = 6;

        GFX::Engine.SetCursor(v4.pointer_id, 0);
    }
    else
    {
        float v3 = v5 * 0.0016666667;
        brf->MapBlitParams.float14.left = (brf->MapBlitEnd.left - brf->MapBlitStart.left) * v3 + brf->MapBlitStart.left;
        brf->MapBlitParams.float14.top = (brf->MapBlitEnd.top - brf->MapBlitStart.top) * v3 + brf->MapBlitStart.top;
        brf->MapBlitParams.float14.right = (brf->MapBlitEnd.right - brf->MapBlitStart.right) * v3 + brf->MapBlitStart.right;
        brf->MapBlitParams.float14.bottom = (brf->MapBlitEnd.bottom - brf->MapBlitStart.bottom) * v3 + brf->MapBlitStart.bottom;
    }
}

int yw_MBLoadSet(NC_STACK_ypaworld *yw, int setID)
{
    NC_STACK_rsrc::ScopedFallbackArchiveBatch fallbackBatch;
    std::string oldRsrc = Common::Env.SetPrefix("rsrc", fmt::sprintf("data:set%d:", setID));

    if ( setID != yw->_setId )
    {
        // External sectors hold SET textures too: release them before the SET changes.
        yw->ClearExternalSectors();
        yw->ClearSharedExternalBases();
    }

    if ( setID != yw->_setId && setID != 46 )
    {
        if ( yw->_setData )
        {
            ypa_log_out("yw_MBLoadSet(): killing set object %d\n", yw->_setId);
            yw->_setData->Delete();
            yw->_setData = nullptr;
            yw->_setId = 0;
        }

        yw->_setData = load_set_base();
        if ( !yw->_setData )
        {
            ypa_log_out("yw_MBLoadSet(): loading set object %d failed\n", setID);
            Common::Env.SetPrefix("rsrc", oldRsrc);
            return 0;
        }

        yw->_setData->MakeVBO();

        yw->_setId = setID;
        ypa_log_out("yw_MBLoadSet(): loaded set object %d ok\n", setID);
    }

    if ( setID != 46 )
    {
        yw->ClearExternalSectors(true);
        FSMgr::FileHandle *fil = uaOpenFileAlloc("rsrc:scripts/set.sdf", "r");
        if ( !fil )
        {
            ypa_log_out("Briefing: no set description file.\n");
            return 0;
        }

        int kid_id = 0;

        for( NC_STACK_base *& bs : yw->_setData->GetKidList() )
        {
            if ( kid_id == 0 )
            {
                if ( !sub_44A12C(yw, bs) )
                {
                    delete fil;
                    return 0;
                }
            }
            else if ( kid_id == 1 )
            {
                if ( !yw_parse_lego(yw, fil, bs) )
                {
                    delete fil;
                    return 0;
                }

                if ( !yw_parse_subSect(yw, fil) )
                {
                    delete fil;
                    return 0;
                }

                if ( !yw_parse_sektor(yw, fil) )
                {
                    delete fil;
                    return 0;
                }
            }
            else if ( kid_id == 2 )
            {
                if ( !sub_44A97C(yw, bs) )
                {
                    delete fil;
                    return 0;
                }
            }

            kid_id++;
        }

        delete fil;

        yw->LoadOverrideModels();
        yw->LoadExternalSectors();
    }

    Common::Env.SetPrefix("rsrc", oldRsrc);

    return 1;
}

void ypaworld_func158__sub4__sub1__sub4__sub5(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    brf->AddObjectsFlag = true;
    brf->TextTime = brf->CurrTime;
    brf->Objects.clear();

    if ( yw_MBLoadSet(yw, brf->Desc.SetID) )
    {
        brf->Stage = TBriefengScreen::STAGE_PLAYER_ST;

        GFX::displ_arg263 v6;
        if (yw->_mousePointers[0])
            v6.bitm = yw->_mousePointers[0]->GetBitmap();
        v6.pointer_id = 1;

        GFX::Engine.SetCursor(v6.pointer_id, 0);
    }
    else
    {
        brf->Stage = TBriefengScreen::STAGE_PLAYLEVEL;
    }
}

void ypaworld_func158__sub4__sub1__sub4__sub6(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    brf->ViewingObject = TBriefObject();

    brf->ActiveElementID = -1;
    brf->ElementsCount = 1;

    brf->Stage = TBriefengScreen::STAGE_PLAYER_RN;
    brf->StartTime = brf->CurrTime;

    brf->SelectedObjID = -1;
    brf->ObjDescription = Locale::Text::Brief(Locale::BRIEF_YOU);
}

void NC_STACK_ypaworld::BriefingSetObject(const TBriefObject &obj, bool doAdd)
{
    _briefScreen.ViewingObjectStartTime = _briefScreen.CurrTime;

    _briefScreen.ViewingObject = obj;

    if ( doAdd )
        _briefScreen.Objects.push_back( _briefScreen.ViewingObject );

    if ( _GameShell )
        SFXEngine::SFXe.startSound(&_GameShell->samples1_info, 11);
}

void ypaworld_func158__sub4__sub1__sub4__sub7(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    if ( brf->CurrTime - brf->StartTime >= 2500 )
    {
        brf->Stage = TBriefengScreen::STAGE_PLAYER_END;
    }
    else if ( brf->ActiveElementID )
    {
        MapRobo &robo = brf->Desc.Robos[0];

        brf->ActiveElementID = 0;
        yw->BriefingSetObject( TBriefObject(TBriefObject::TYPE_VEHICLE, robo.VhclID, robo.Pos.x, robo.Pos.z,
                                           26, 128 + robo.Owner, 25,
                                           yw->GetVehicleName(robo.VhclID), robo.Owner),
                               brf->AddObjectsFlag);
    }
}

void yw_BriefSetupKeySectors(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    brf->ViewingObject = TBriefObject();

    brf->ActiveElementID = -1;
    brf->ElementsCount = 0;
    brf->StartTime = brf->CurrTime;

    brf->ObjDescription = Locale::Text::Brief(Locale::BRIEF_PRIM);

    for (const TMapGate &gate : yw->_levelInfo.Gates )
    {
        if ( gate.MbStatus != 1 )
            brf->ElementsCount += gate.KeySectors.size();
    }

    if ( brf->ElementsCount == 0 )
        brf->Stage = TBriefengScreen::STAGE_KEYS_END;
    else
        brf->Stage = TBriefengScreen::STAGE_KEYS_RN;
}

void yw_BriefUpdateKeySectors(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    int elmID = (brf->CurrTime - brf->StartTime) / 2500;

    if ( elmID >= brf->ElementsCount )
    {
        brf->Stage = TBriefengScreen::STAGE_KEYS_END;
    }
    else if ( elmID != brf->ActiveElementID )
    {
        brf->ActiveElementID = elmID;
        int ksID = 0; /* Current key sector */

        for ( const TMapGate &gate : yw->_levelInfo.Gates )
        {
            if ( gate.MbStatus != 1 )
            {
                for (const TMapKeySector &ks : gate.KeySectors)
                {
                    if ( elmID == ksID)
                    {
                        vec2d ps = World::SectorIDToCenterPos2( ks.CellId );

                        uint8_t v12 = yw->_lvlTypeMap(ks.CellId);

                        yw->BriefingSetObject( TBriefObject( TBriefObject::TYPE_SECTOR, v12, ps.x, ps.y, 26, 146, 25,
                                                            Locale::Text::Brief(Locale::BRIEF_KEYSECT)),
                                               brf->AddObjectsFlag);
                    }

                    ksID++;
                }
            }
        }
    }
}

void ypaworld_func158__sub4__sub1__sub4__sub10(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    brf->ViewingObject = TBriefObject();

    brf->ActiveElementID = -1;
    brf->ElementsCount = 0;
    brf->StartTime = brf->CurrTime;
    brf->ObjDescription = Locale::Text::Brief(Locale::BRIEF_TECH);

    for ( const TMapGem &gem : yw->_techUpgrades)
    {
        if ( gem.MbStatus != 1 )
            brf->ElementsCount++;
    }

    brf->Stage = (brf->ElementsCount == 0) + TBriefengScreen::STAGE_TECH_RN;
}

void ypaworld_func158__sub4__sub1__sub4__sub11(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    int elmID = (brf->CurrTime - brf->StartTime) / 2500;
    if ( elmID >= brf->ElementsCount )
    {
        brf->Stage = TBriefengScreen::STAGE_TECH_END;
    }
    else if ( elmID != brf->ActiveElementID )
    {
        brf->ActiveElementID = elmID;

        const TMapGem * pGem = &yw->_techUpgrades[0];

        for (const TMapGem &gem : yw->_techUpgrades)
        {
            pGem = &gem;

            if (gem.MbStatus != 1)
            {
                if (elmID == 0)
                    break;

                elmID--;
            }
        }

        vec2d ps = World::SectorIDToCenterPos2( pGem->CellId );

        int v13 = yw->_buildProtos[pGem->BuildingID].SecType;

        yw->BriefingSetObject( TBriefObject( TBriefObject::TYPE_SECTOR, v13, ps.x, ps.y, 26, 144, 25,
                                            Locale::Text::Brief(Locale::BRIEF_TECH2), 0, pGem->BuildingID ),
                               brf->AddObjectsFlag);
    }
}

void ypaworld_func158__sub4__sub1__sub4__sub12(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    brf->ViewingObject = TBriefObject();

    brf->ActiveElementID = -1;
    brf->StartTime = brf->CurrTime;

    brf->ObjDescription = Locale::Text::Brief(Locale::BRIEF_ENMYHS);
    brf->ElementsCount = 0;

    for (size_t i = 1; i < brf->Desc.Robos.size(); i++)
    {
        if (brf->Desc.Robos[i].MbStatus != 1)
            brf->ElementsCount++;
    }

    brf->Stage = TBriefengScreen::STAGE_ENMHS_RN + (brf->ElementsCount == 0);
}

void ypaworld_func158__sub4__sub1__sub4__sub13(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    int v5 = (brf->CurrTime - brf->StartTime) / 2500;

    if ( v5 >= brf->ElementsCount )
    {
        brf->Stage = TBriefengScreen::STAGE_ENMHS_END;
    }
    else if ( v5 != brf->ActiveElementID )
    {
        int v6 = v5;
        brf->ActiveElementID = v5;

        MapRobo *robo = &brf->Desc.Robos[1];

        for (size_t i = 1; i < brf->Desc.Robos.size(); i++)
        {
            robo = &brf->Desc.Robos[i];

            if (robo->MbStatus != 1)
            {
                if (v6 == 0)
                    break;

                v6--;
            }
        }

        yw->BriefingSetObject( TBriefObject( TBriefObject::TYPE_VEHICLE, robo->VhclID, robo->Pos.x, robo->Pos.z, 26, 128 + robo->Owner, 25,
                                            yw->GetVehicleName(robo->VhclID), robo->Owner ),
                               brf->AddObjectsFlag);
    }
}

void ypaworld_func158__sub4__sub1__sub4__sub14(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    brf->ViewingObject = TBriefObject();

    brf->ActiveElementID = -1;
    brf->ElementsCount = 0;
    brf->StartTime = brf->CurrTime;

    brf->ObjDescription = Locale::Text::Brief(Locale::BRIEF_ENMYFORCE);

    for ( const MapSquad &squad : brf->Desc.Squads )
    {
        if ( squad.Owner != brf->Desc.PlayerOwner && squad.MbStatus != 1)
            brf->ElementsCount++;
    }

    brf->Stage = (brf->ElementsCount == 0) + TBriefengScreen::STAGE_ENMFRC_RN;
}

void ypaworld_func158__sub4__sub1__sub4__sub15(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    int v5 = (brf->CurrTime - brf->StartTime) / 2500;
    if ( v5 >= brf->ElementsCount )
    {
        brf->Stage = TBriefengScreen::STAGE_ENMFRC_END;
    }
    else if ( v5 != brf->ActiveElementID )
    {
        brf->ActiveElementID = v5;
        int v6 = v5;

        const MapSquad *squad = nullptr;

        for ( const MapSquad &it : brf->Desc.Squads )
        {
            squad = &it;

            if ( it.Owner != brf->Desc.PlayerOwner && it.MbStatus != 1)
            {
                if ( v6 == 0 )
                    break;
                v6--;
            }
        }

        if ( squad )
        {
            std::string nm = fmt::sprintf("%d %s", squad->Count, yw->GetVehicleName(squad->VhclID));

            yw->BriefingSetObject( TBriefObject( TBriefObject::TYPE_VEHICLE, squad->VhclID, squad->X, squad->Z, 26, 136 + squad->Owner, 36,
                                                nm, squad->Owner ),
                                   brf->AddObjectsFlag);
        }
    }
}

void ypaworld_func158__sub4__sub1__sub4__sub16(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    brf->ViewingObject = TBriefObject();

    brf->ActiveElementID = -1;
    brf->ElementsCount = 0;
    brf->Stage = TBriefengScreen::STAGE_BUDDY_RN;
    brf->ObjDescription = "FRIENDLY SUPPORT FORCES";

    brf->StartTime = brf->CurrTime;

    for ( const MapSquad &it : brf->Desc.Squads )
    {
        if ( it.Owner == brf->Desc.PlayerOwner && it.MbStatus != 1)
            brf->ElementsCount++;
    }

    brf->Stage = (brf->ElementsCount == 0) + TBriefengScreen::STAGE_BUDDY_RN;
}

void ypaworld_func158__sub4__sub1__sub4__sub17(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    int v5 = (brf->CurrTime - brf->StartTime) / 2500;
    if ( v5 >= brf->ElementsCount )
    {
        brf->Stage = TBriefengScreen::STAGE_BUDDY_END;
    }
    else if ( v5 != brf->ActiveElementID )
    {
        int v6 = v5;
        brf->ActiveElementID = v5;

        const MapSquad *squad = nullptr;

        for ( const MapSquad &it : brf->Desc.Squads )
        {
            squad = &it;

            if ( it.Owner == brf->Desc.PlayerOwner && it.MbStatus != 1)
            {
                if ( v6 == 0 )
                    break;

                v6--;
            }
        }

        if ( squad )
        {
            std::string nm = fmt::sprintf("%d %s", squad->Count, yw->GetVehicleName(squad->VhclID));

            yw->BriefingSetObject( TBriefObject( TBriefObject::TYPE_VEHICLE, squad->VhclID, squad->X, squad->Z, 26, 136 + squad->Owner, 25,
                                                nm, squad->Owner ),
                                   brf->AddObjectsFlag);
        }
    }
}

void ypaworld_func158__sub4__sub1__sub4__sub18(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    brf->ViewingObject = TBriefObject();

    brf->ActiveElementID = -1;
    brf->ElementsCount = 0;

    brf->Stage = TBriefengScreen::STAGE_GATE_RN;
    brf->StartTime = brf->CurrTime;

    brf->ObjDescription = Locale::Text::Brief(Locale::BRIEF_GATE);

    for ( const TMapGate &gate : yw->_levelInfo.Gates )
    {
        if (gate.MbStatus != 1)
            brf->ElementsCount++;
    }

    brf->Stage = (brf->ElementsCount == 0) + TBriefengScreen::STAGE_GATE_RN;
}

void ypaworld_func158__sub4__sub1__sub4__sub19(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    int elmID = (brf->CurrTime - brf->StartTime) / 2500;

    if ( elmID >= brf->ElementsCount )
    {
        brf->Stage = TBriefengScreen::STAGE_GATE_END;
    }
    else if ( elmID != brf->ActiveElementID )
    {
        brf->ActiveElementID = elmID;

        const TMapGate *pGate = &yw->_levelInfo.Gates[0];

        for ( const TMapGate &gate : yw->_levelInfo.Gates )
        {
            pGate = &gate;

            if (gate.MbStatus != 1)
            {
                if ( elmID == 0 )
                    break;

                elmID--;
            }
        }

        vec2d ps = World::SectorIDToCenterPos2( pGate->CellId );

        int v13 = yw->_buildProtos[ pGate->ClosedBldID ].SecType;

        yw->BriefingSetObject( TBriefObject( TBriefObject::TYPE_SECTOR, v13, ps.x, ps.y, 26, 145, 25,
                                            Locale::Text::Brief(Locale::BRIEF_GATE2), 0, pGate->ClosedBldID ),
                               brf->AddObjectsFlag);
    }
}

void ypaworld_func158__sub4__sub1__sub4__sub21(NC_STACK_ypaworld *yw, TInputState *inpt, TBriefengScreen *brf)
{
    int v20 = -1;

    if ( !inpt->ClickInf.selected_btn )
    {
        float mx = (float)inpt->ClickInf.move.ScreenPos.x / (float)yw->_screenSize.x;
        float my = (float)inpt->ClickInf.move.ScreenPos.y / (float)yw->_screenSize.y;

        for (size_t i = 0; i < brf->Objects.size(); i++)
        {
            TBriefObject &obj = brf->Objects[i];

            float v13 = obj.Pos.x / yw->_mapLength.x * brf->MapBlitEnd.Width() + brf->MapBlitEnd.left;
            float v15 = (v13 + 1.0) * 0.5;

            float v14 = -obj.Pos.y / yw->_mapLength.y * brf->MapBlitEnd.Height() + brf->MapBlitEnd.top;
            float v23 = 0.5 * (v14 + 1.0);

            if ( v15 + -0.025 < mx && v15 + 0.025 > mx && v23 + -0.025 < my && v23 + 0.025 > my )
                v20 = i;
        }

        if ( v20 == -1 || v20 == brf->SelectedObjID )
        {
            if ( v20 != brf->SelectedObjID && brf->SelectedObjID != -1 )
            {
                brf->ViewingObject = TBriefObject();
                brf->SelectedObjID = -1;
            }
        }
        else
        {
            brf->SelectedObjID = v20;
            yw->BriefingSetObject( brf->Objects[v20], false);
        }
    }
}

void sub_4ED434(NC_STACK_ypaworld *yw, TBriefengScreen *brf)
{
    stru_5C91D0.itemBlock.clear();

    if ( brf->TextTime > 0 )
    {
        int numLines = 1;
		size_t pos = brf->BriefingText.find_first_of("\n\r");
        while( pos != std::string::npos )
        {
			pos = brf->BriefingText.find_first_of("\n\r", pos + 1);
            numLines++;
        }

        int v34 = brf->CurrTime - brf->TextTime;
        int v33 = 100 * v34;

        stru_5C91D0.numEntries = numLines;

        stru_5C91D0.ItemsPreLayout(yw, &stru_5C91D0.itemBlock, 16, "   ");

        int v37 = 0;

        pos = 0;

        while ( 1 )
        {
            bool endline = false;

            size_t stpos = pos;
            pos = brf->BriefingText.find_first_of("\n\r", stpos);

            std::string line;

            if (pos == std::string::npos)
            {
                endline = true;
                line = brf->BriefingText.substr(stpos);
            }
            else
            {
                line = brf->BriefingText.substr(stpos, pos - stpos);
                pos++;
            }

            int v12 = 0;

            if ( v34 >= 500 )
            {
                v12 = 100;
            }
            else
            {
                v12 = v33 / 500;

                if ( v12 < 0 )
                {
                    v12 = 0;
                }
                else if ( v12 > 100 )
                {
                    v12 = 100;
                }
            }

            v33 -= 50000;
            v34 -= 500;

            if ( stru_5C91D0.firstShownEntries <= v37 && stru_5C91D0.firstShownEntries + stru_5C91D0.shownEntries > v37	&& v12 > 0 )
            {
                FontUA::set_txtColor(&stru_5C91D0.itemBlock, yw->_iniColors[63].r, yw->_iniColors[63].g, yw->_iniColors[63].b);

                FontUA::TextRelWidthItem(yw->_guiTiles[16], &stru_5C91D0.itemBlock, line.c_str(), v12, 4);

                FontUA::next_line(&stru_5C91D0.itemBlock);
            }

            v37++;

            if ( endline )
            {
                stru_5C91D0.ItemsPostLayout(yw, &stru_5C91D0.itemBlock, 16, "   ");
                break;
            }
        }
    }
    else
    {
        int v20 = brf->CurrTime - brf->PreTextTime;

        const std::string v21 = Locale::Text::Advanced(Locale::ADV_LOADINGOBJ);

        int v24;

        if ( v20 >= 600 )
            v24 = 100;
        else
        {
            v24 = 100 * v20 / 600;

            if ( v24 < 0 )
                v24 = 0;
            else if ( v24 > 100 )
                v24 = 100;
        }

        if ( v24 > 0 )
        {
            stru_5C91D0.ItemsPreLayout(yw, &stru_5C91D0.itemBlock, 16, "   ");

            FontUA::set_txtColor(&stru_5C91D0.itemBlock, yw->_iniColors[63].r, yw->_iniColors[63].g, yw->_iniColors[63].b);

            FontUA::TextRelWidthItem(yw->_guiTiles[16], &stru_5C91D0.itemBlock, v21, v24, 4);

            stru_5C91D0.ItemsPostLayout(yw, &stru_5C91D0.itemBlock, 16, "   ");
        }
    }

    FontUA::set_end(&stru_5C91D0.itemBlock);
}

void ypaworld_func158__sub4__sub1__sub4__sub1(NC_STACK_ypaworld *yw, TBriefengScreen *brf)
{
    CmdStream cmdStream;
    cmdStream.reserve(1024);

    int v39 = -1;

    for ( TBriefObject &obj : brf->Objects)
    {
        int v29 = 1;

        if ( brf->ViewingObject && brf->ViewingObject == obj )
        {
            if ( (brf->CurrTime / 200) & 1 )
            {
                v29 = 0;
            }
        }

        if ( v29 )
        {
            if ( v39 != obj.TileSet)
            {
                v39 = obj.TileSet;
                FontUA::select_tileset(&cmdStream, obj.TileSet);
            }

            int v38 = yw->_guiTiles[(int)obj.TileSet]->h / 2;

            float v15 = brf->MapBlitEnd.Width() * (obj.Pos.x / yw->_mapLength.x) + brf->MapBlitEnd.left;
            float v14 = brf->MapBlitEnd.Height() * (-obj.Pos.y / yw->_mapLength.y) + brf->MapBlitEnd.top;

            FontUA::set_center_xpos(&cmdStream, (v15 * (yw->_screenSize.x / 2)) - v38);
            FontUA::set_center_ypos(&cmdStream, (v14 * (yw->_screenSize.y / 2)) - v38);

            FontUA::store_u8(&cmdStream, obj.TileID);
        }
    }

    FontUA::set_end(&cmdStream);

    GFX::Engine.ProcessDrawSeq(cmdStream);
}

void ypaworld_func158__sub4__sub1__sub4__sub0(NC_STACK_ypaworld *yw)
{
    int w = yw->_screenSize.x / 2;
    int h = yw->_screenSize.y / 2;

    int v34 = w * 0.03125;
    int v35 = w * -0.934375;
    int v37 = h * -0.985; // level name as high as possible, clear of the map grid

    CmdStream buf;
    buf.reserve(260);

    FontUA::select_tileset(&buf, 16);
    FontUA::set_center_xpos(&buf, v35);
    FontUA::set_center_ypos(&buf, v37);
    FontUA::set_txtColor(&buf, yw->_iniColors[66].r, yw->_iniColors[66].g, yw->_iniColors[66].b);

    const std::string v7 = yw->GetLevelName(yw->_levelInfo);

    FontUA::FormateCenteredSkipableItem(yw->_guiTiles[16], &buf, v7, v34 - v35);
    FontUA::set_end(&buf);

    GFX::Engine.ProcessDrawSeq(buf);
}

void ypaworld_func158__sub4__sub1__sub4__sub2(NC_STACK_ypaworld *yw, TBriefengScreen *brf, TInputState *inpt, int obj_id, char a4)
{
    if ( brf->ViewingObject.ObjType )
    {
        int v8 = brf->CurrTime - brf->ViewingObjectStartTime;
        float v26 = -brf->ViewingObject.Pos.y / yw->_mapLength.y;
        float v27 = brf->ViewingObject.Pos.x / yw->_mapLength.x;

        if ( v8 > 50 )
        {
            if ( a4 & 1 )
            {
                Common::FLine v20;
                Common::FLine v21;

                v21.x1 = brf->MapBlitEnd.Width() * v27 + brf->MapBlitEnd.left;
                v21.x2 = v21.x1;
                v21.y1 = brf->MapBlitEnd.Height() * v26 + brf->MapBlitEnd.top;
                v21.y2 = brf->ViewingObjectRect.bottom;

                v20.y1 = v21.y2;
                v20.y2 = v21.y2;

                if ( obj_id >= 3 )
                {
                    v20.x1 = v21.x1;
                    v20.x2 = brf->ViewingObjectRect.right;
                }
                else
                {
                    v20.x1 = brf->ViewingObjectRect.left;
                    v20.x2 = v21.x1;
                }

                GFX::Engine.raster_func217(GFX::Engine.Color(0, 160, 160));
                GFX::Engine.raster_func198(v20);

                GFX::Engine.raster_func217(GFX::Engine.Color(0, 64, 64));
                GFX::Engine.raster_func198(v21);
            }
        }

        if ( System::IniConf::GameBriefingTextRender.Get<bool>() &&
             v8 > 50 && !brf->ViewingObject.Title.empty() )
        {
            if ( a4 & 2 )
            {
                int v11 = v8 - 50;
                int v13;

                if ( v11 >= 500 )
                    v13 = 100;
                else
                    v13 = 100 * v11 / 500;

                // The briefing renderer clips the larger font atlas in this
                // legacy panel. Keep the stable briefing font while centring
                // it in the now model-free preview area.
                const int fontID = 16;
                int xpos = ((brf->ViewingObjectRect.left +
                             brf->ViewingObjectRect.right) * 0.5) *
                           (yw->_screenSize.x / 2);
                int ypos = ((brf->ViewingObjectRect.top +
                             brf->ViewingObjectRect.bottom) * 0.5) *
                           (yw->_screenSize.y / 2);

                SDL_Color titleColor = yw->_iniColors[66];
                if ( brf->ViewingObject.ObjType == TBriefObject::TYPE_VEHICLE &&
                     brf->ViewingObject.Owner >= 1 &&
                     brf->ViewingObject.Owner <= 6 )
                {
                    titleColor = yw->GetColor(brf->ViewingObject.Owner);
                }

                CmdStream cmdbuf;
                cmdbuf.reserve(256);

                FontUA::select_tileset(&cmdbuf, fontID);
                FontUA::set_center_xpos(&cmdbuf, xpos + 1);
                FontUA::set_center_ypos(&cmdbuf, ypos + 1);
                FontUA::set_txtColor(&cmdbuf, 20, 20, 20);
                FontUA::TextRelWidthItem(yw->_guiTiles[fontID], &cmdbuf,
                                         brf->ViewingObject.Title.c_str(), v13, 16);

                FontUA::select_tileset(&cmdbuf, fontID);
                FontUA::set_center_xpos(&cmdbuf, xpos);
                FontUA::set_center_ypos(&cmdbuf, ypos);
                FontUA::set_txtColor(&cmdbuf, titleColor.r,
                                     titleColor.g, titleColor.b);
                FontUA::TextRelWidthItem(yw->_guiTiles[fontID], &cmdbuf,
                                         brf->ViewingObject.Title.c_str(), v13, 16);

                FontUA::set_end(&cmdbuf);

                GFX::Engine.ProcessDrawSeq(cmdbuf);
            }
        }
    }
}

static void yw_BriefingBlendRow(SDL_Surface *surface, int y, int x0, int x1,
                                uint8_t cr, uint8_t cg, uint8_t cb, uint8_t alpha)
{
    if (!surface || y < 0 || y >= surface->h || x0 > x1 || alpha == 0) return;
    const int bpp = SDL_BYTESPERPIXEL(surface->format);
    uint8_t *pixelPtr = static_cast<uint8_t *>(surface->pixels) + y * surface->pitch + x0 * bpp;
    const uint32_t invAlpha = 255u - alpha;

    if (bpp == 4) {
        uint32_t *p = reinterpret_cast<uint32_t *>(pixelPtr);
        for (int x = x0; x <= x1; ++x, ++p) {
            uint8_t dr, dg, db;
            SDL_GetRGB(*p, SDL_GetPixelFormatDetails(surface->format), SDL_GetSurfacePalette(surface), &dr, &dg, &db);
            const uint8_t nr = static_cast<uint8_t>((cr * alpha + dr * invAlpha) / 255u);
            const uint8_t ng = static_cast<uint8_t>((cg * alpha + dg * invAlpha) / 255u);
            const uint8_t nb = static_cast<uint8_t>((cb * alpha + db * invAlpha) / 255u);
            *p = SDL_MapSurfaceRGB(surface, nr, ng, nb);
        }
    } else if (bpp == 2) {
        uint16_t *p = reinterpret_cast<uint16_t *>(pixelPtr);
        for (int x = x0; x <= x1; ++x, ++p) {
            uint8_t dr, dg, db;
            SDL_GetRGB(*p, SDL_GetPixelFormatDetails(surface->format), SDL_GetSurfacePalette(surface), &dr, &dg, &db);
            const uint8_t nr = static_cast<uint8_t>((cr * alpha + dr * invAlpha) / 255u);
            const uint8_t ng = static_cast<uint8_t>((cg * alpha + dg * invAlpha) / 255u);
            const uint8_t nb = static_cast<uint8_t>((cb * alpha + db * invAlpha) / 255u);
            *p = static_cast<uint16_t>(SDL_MapSurfaceRGB(surface, nr, ng, nb));
        }
    }
}

static void yw_BriefingBlendPixel(SDL_Surface *surface, int x, int y,
                                  uint8_t cr, uint8_t cg, uint8_t cb, uint8_t alpha)
{
    if (!surface || x < 0 || x >= surface->w || y < 0 || y >= surface->h || alpha == 0) return;
    const int bpp = SDL_BYTESPERPIXEL(surface->format);
    uint8_t *pixelPtr = static_cast<uint8_t *>(surface->pixels) + y * surface->pitch + x * bpp;
    const uint32_t invAlpha = 255u - alpha;

    if (bpp == 4) {
        uint32_t *p = reinterpret_cast<uint32_t *>(pixelPtr);
        uint8_t dr, dg, db;
        SDL_GetRGB(*p, SDL_GetPixelFormatDetails(surface->format), SDL_GetSurfacePalette(surface), &dr, &dg, &db);
        const uint8_t nr = static_cast<uint8_t>((cr * alpha + dr * invAlpha) / 255u);
        const uint8_t ng = static_cast<uint8_t>((cg * alpha + dg * invAlpha) / 255u);
        const uint8_t nb = static_cast<uint8_t>((cb * alpha + db * invAlpha) / 255u);
        *p = SDL_MapSurfaceRGB(surface, nr, ng, nb);
    } else if (bpp == 2) {
        uint16_t *p = reinterpret_cast<uint16_t *>(pixelPtr);
        uint8_t dr, dg, db;
        SDL_GetRGB(*p, SDL_GetPixelFormatDetails(surface->format), SDL_GetSurfacePalette(surface), &dr, &dg, &db);
        const uint8_t nr = static_cast<uint8_t>((cr * alpha + dr * invAlpha) / 255u);
        const uint8_t ng = static_cast<uint8_t>((cg * alpha + dg * invAlpha) / 255u);
        const uint8_t nb = static_cast<uint8_t>((cb * alpha + db * invAlpha) / 255u);
        *p = static_cast<uint16_t>(SDL_MapSurfaceRGB(surface, nr, ng, nb));
    }
}

static void yw_BriefingDrawClippedLine(SDL_Surface *surface, int x0, int y0, int x1, int y1,
                                      int clipL, int clipT, int clipR, int clipB,
                                      uint8_t cr, uint8_t cg, uint8_t cb, uint8_t alpha)
{
    auto computeCode = [clipL, clipT, clipR, clipB](int x, int y) -> int {
        int code = 0;
        if (x < clipL) code |= 1;
        else if (x > clipR) code |= 2;
        if (y < clipT) code |= 4;
        else if (y > clipB) code |= 8;
        return code;
    };

    int code0 = computeCode(x0, y0);
    int code1 = computeCode(x1, y1);
    bool accept = false;

    while (true) {
        if (!(code0 | code1)) {
            accept = true;
            break;
        } else if (code0 & code1) {
            break;
        } else {
            const int codeOut = code0 ? code0 : code1;
            int x = 0, y = 0;
            if (codeOut & 8) {
                x = x0 + static_cast<int>(std::llround(static_cast<double>(x1 - x0) * (clipB - y0) / (y1 - y0)));
                y = clipB;
            } else if (codeOut & 4) {
                x = x0 + static_cast<int>(std::llround(static_cast<double>(x1 - x0) * (clipT - y0) / (y1 - y0)));
                y = clipT;
            } else if (codeOut & 2) {
                y = y0 + static_cast<int>(std::llround(static_cast<double>(y1 - y0) * (clipR - x0) / (x1 - x0)));
                x = clipR;
            } else if (codeOut & 1) {
                y = y0 + static_cast<int>(std::llround(static_cast<double>(y1 - y0) * (clipL - x0) / (x1 - x0)));
                x = clipL;
            }

            if (codeOut == code0) {
                x0 = x; y0 = y;
                code0 = computeCode(x0, y0);
            } else {
                x1 = x; y1 = y;
                code1 = computeCode(x1, y1);
            }
        }
    }

    if (!accept) return;

    const int dx = std::abs(x1 - x0);
    const int dy = std::abs(y1 - y0);
    const int sx = (x0 < x1) ? 1 : -1;
    const int sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;

    while (true) {
        yw_BriefingBlendPixel(surface, x0, y0, cr, cg, cb, alpha);
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 > -dy) {
            err -= dy;
            x0 += sx;
        }
        if (e2 < dx) {
            err += dx;
            y0 += sy;
        }
    }
}

// Briefing: locations come only from the level file read for this screen (never stale world data).
// Debriefing: the played level's locations, falling back to the file ones.
// pass 0 = translucent fill + perimeter (under the map icons); pass 1 = name labels (drawn last, above the icons).
void yw_RenderBriefingLocations(NC_STACK_ypaworld *yw, TBriefengScreen *brf, bool debrief, int pass)
{
    const bool drawAreas = (pass == 0);
    const bool drawLabels = (pass == 1);
    if (!yw || !brf || !brf->MbmapImg) return;
    const auto &locations = (debrief && !yw->_locations.empty()) ? yw->_locations : brf->Desc.Locations;
    if (locations.empty()) return;

    SDL_Surface *canvas = GFX::Engine.Screen();
    if (!canvas || canvas->w <= 0 || canvas->h <= 0 || !canvas->pixels) return;

    const Common::FRect &mapRect = brf->MapBlitParams.float14;
    const float mapW = mapRect.Width();
    const float mapH = mapRect.Height();
    if (mapW <= 0.0f || mapH <= 0.0f) return;
    if (yw->_mapLength.x <= 0.0f || yw->_mapLength.y <= 0.0f) return;

    const int clipLeft = std::max(0, int((mapRect.left + 1.0f) * 0.5f * canvas->w + 0.5f));
    const int clipTop = std::max(0, int((mapRect.top + 1.0f) * 0.5f * canvas->h + 0.5f));
    const int clipRight = std::min(canvas->w, int((mapRect.right + 1.0f) * 0.5f * canvas->w + 0.5f));
    const int clipBottom = std::min(canvas->h, int((mapRect.bottom + 1.0f) * 0.5f * canvas->h + 0.5f));
    if (clipRight <= clipLeft || clipBottom <= clipTop) return;

    // 0..1: current map size relative to its final size (1 when the map is fully open).
    float labelScale = 1.0f;
    const float finalW = brf->MapBlitEnd.Width();
    if (finalW > 0.0f) labelScale = std::max(0.0f, std::min(1.0f, mapW / finalW));

    const int fontHeight = std::max(11, int(canvas->h * 0.022f));
    static TTF_Font *s_briefLocationFont = nullptr;
    static int s_briefLocationFontHeight = 0;
    if (s_briefLocationFont && s_briefLocationFontHeight != fontHeight) {
        TTF_CloseFont(s_briefLocationFont);
        s_briefLocationFont = nullptr;
        s_briefLocationFontHeight = 0;
    }
    if (!s_briefLocationFont) {
        s_briefLocationFont = System::LoadFont("xolonium bold", fontHeight);
        s_briefLocationFontHeight = fontHeight;
    }
    TTF_Font *font = s_briefLocationFont ? s_briefLocationFont : GFX::Engine._font.ttfFont;

    struct LocationRenderItem {
        const World::Location *area = nullptr;
        std::vector<vec2d> poly;
        float minPx = 0, maxPx = 0, minPy = 0, maxPy = 0;
    };
    std::vector<LocationRenderItem> renderItems;
    renderItems.reserve(locations.size());

    if (drawAreas && SDL_MUSTLOCK(canvas)) {
        if (!SDL_LockSurface(canvas)) return;
    }

    std::vector<float> nodeX;
    nodeX.reserve(32);

    for (const auto &area : locations) {
        if (area.points.size() < 3) continue;

        LocationRenderItem item;
        item.area = &area;
        item.poly.reserve(area.points.size());
        item.minPx = item.minPy = 1e9f;
        item.maxPx = item.maxPy = -1e9f;

        for (const auto &p : area.points) {
            const float normX = mapRect.left + float(p.x / yw->_mapLength.x) * mapW;
            const float normY = mapRect.top + float(-p.z / yw->_mapLength.y) * mapH;
            const float px = (normX + 1.0f) * 0.5f * canvas->w;
            const float py = (normY + 1.0f) * 0.5f * canvas->h;
            item.poly.push_back(vec2d(px, py));
            item.minPx = std::min(item.minPx, px);
            item.maxPx = std::max(item.maxPx, px);
            item.minPy = std::min(item.minPy, py);
            item.maxPy = std::max(item.maxPy, py);
        }

        const World::LocationColorRgb rgb = World::LocationTextColor(area.color);
        const uint8_t cr = rgb.r, cg = rgb.g, cb = rgb.b;

        // 1. Scanline polygon translucent fill (light opacity ~16%)
        const int startScanY = std::max(clipTop, int(std::floor(item.minPy)));
        const int endScanY = std::min(clipBottom - 1, int(std::ceil(item.maxPy)));
        const size_t numPoints = item.poly.size();
        const uint8_t fillAlpha = 42;

        for (int y = startScanY; drawAreas && y <= endScanY; ++y) {
            nodeX.clear();
            const float yCenter = float(y) + 0.5f;
            for (size_t i = 0; i < numPoints; ++i) {
                const vec2d &p1 = item.poly[i];
                const vec2d &p2 = item.poly[(i + 1) % numPoints];
                if ((p1.y < yCenter && p2.y >= yCenter) || (p2.y < yCenter && p1.y >= yCenter)) {
                    const float t = (yCenter - p1.y) / (p2.y - p1.y);
                    nodeX.push_back(p1.x + t * (p2.x - p1.x));
                }
            }
            if (nodeX.empty()) continue;
            std::sort(nodeX.begin(), nodeX.end());
            for (size_t i = 0; i + 1 < nodeX.size(); i += 2) {
                const int x0 = std::max(clipLeft, int(std::ceil(nodeX[i])));
                const int x1 = std::min(clipRight - 1, int(std::floor(nodeX[i + 1])));
                if (x0 <= x1) {
                    yw_BriefingBlendRow(canvas, y, x0, x1, cr, cg, cb, fillAlpha);
                }
            }
        }

        // 2. Crisp perimeter lines (2px wide)
        const uint8_t lineAlpha = 225;
        for (size_t i = 0; drawAreas && i < numPoints; ++i) {
            const vec2d &p1 = item.poly[i];
            const vec2d &p2 = item.poly[(i + 1) % numPoints];
            const int x0 = int(std::round(p1.x));
            const int y0 = int(std::round(p1.y));
            const int x1 = int(std::round(p2.x));
            const int y1 = int(std::round(p2.y));
            yw_BriefingDrawClippedLine(canvas, x0, y0, x1, y1, clipLeft, clipTop, clipRight - 1, clipBottom - 1, cr, cg, cb, lineAlpha);
            if (std::abs(x1 - x0) >= std::abs(y1 - y0)) {
                yw_BriefingDrawClippedLine(canvas, x0, y0 + 1, x1, y1 + 1, clipLeft, clipTop, clipRight - 1, clipBottom - 1, cr, cg, cb, lineAlpha);
            } else {
                yw_BriefingDrawClippedLine(canvas, x0 + 1, y0, x1 + 1, y1, clipLeft, clipTop, clipRight - 1, clipBottom - 1, cr, cg, cb, lineAlpha);
            }
        }

        renderItems.push_back(std::move(item));
    }

    if (drawAreas && SDL_MUSTLOCK(canvas)) {
        SDL_UnlockSurface(canvas);
    }

    // 3. Render tactical HUD badges with location names
    for (const auto &item : renderItems) {
        if (!drawLabels || !font || item.area->name.empty()) continue;
        const World::LocationColorRgb rgb = World::LocationTextColor(item.area->color);
        const uint8_t cr = rgb.r, cg = rgb.g, cb = rgb.b;
        const std::string displayName = World::LocationDisplayName(item.area->name);

        SDL_Surface *textSurf = TTF_RenderText_Blended(font, displayName.c_str(), 0, SDL_Color{cr, cg, cb, 255});
        if (!textSurf) continue;

        int textW = textSurf->w;
        int textH = textSurf->h;
        const int maxTextW = std::max(20, (clipRight - clipLeft) - 16);
        if (textW > maxTextW) {
            textH = std::max(8, int(textH * float(maxTextW) / float(textW)));
            textW = maxTextW;
        }
        // While the map is still scaling up, shrink the label in proportion to the map.
        if (labelScale < 1.0f) {
            textW = int(textW * labelScale);
            textH = int(textH * labelScale);
            if (textW < 4 || textH < 3) { SDL_DestroySurface(textSurf); continue; }
        }

        const float centerX = (item.minPx + item.maxPx) * 0.5f;
        int labelX = int(centerX - textW * 0.5f);
        int labelY = int(item.minPy + 3);
        if (labelY + textH + 4 > int(item.maxPy)) {
            labelY = int(item.minPy - textH - 3);
        }
        labelX = std::max(clipLeft + 4, std::min(clipRight - textW - 5, labelX));
        labelY = std::max(clipTop + 4, std::min(clipBottom - textH - 5, labelY));

        const int padX = std::max(1, int(std::max(3, int(fontHeight * 0.22f)) * labelScale));
        const int padY = std::max(1, int(std::max(1, int(fontHeight * 0.12f)) * labelScale));
        const int boxX0 = std::max(clipLeft, labelX - padX);
        const int boxY0 = std::max(clipTop, labelY - padY);
        const int boxX1 = std::min(clipRight - 1, labelX + textW + padX);
        const int boxY1 = std::min(clipBottom - 1, labelY + textH + padY);

        if (SDL_MUSTLOCK(canvas)) SDL_LockSurface(canvas);
        // Translucent dark plate (75% opacity)
        for (int by = boxY0; by <= boxY1; ++by) {
            yw_BriefingBlendRow(canvas, by, boxX0, boxX1, 8, 12, 16, 190);
        }
        // 1px border in location color
        yw_BriefingDrawClippedLine(canvas, boxX0, boxY0, boxX1, boxY0, clipLeft, clipTop, clipRight - 1, clipBottom - 1, cr, cg, cb, 210);
        yw_BriefingDrawClippedLine(canvas, boxX1, boxY0, boxX1, boxY1, clipLeft, clipTop, clipRight - 1, clipBottom - 1, cr, cg, cb, 210);
        yw_BriefingDrawClippedLine(canvas, boxX1, boxY1, boxX0, boxY1, clipLeft, clipTop, clipRight - 1, clipBottom - 1, cr, cg, cb, 210);
        yw_BriefingDrawClippedLine(canvas, boxX0, boxY1, boxX0, boxY0, clipLeft, clipTop, clipRight - 1, clipBottom - 1, cr, cg, cb, 210);
        if (SDL_MUSTLOCK(canvas)) SDL_UnlockSurface(canvas);

        SDL_Rect dstRect{labelX, labelY, textW, textH};
        SDL_SetSurfaceBlendMode(textSurf, SDL_BLENDMODE_BLEND);
        if (textW == textSurf->w && textH == textSurf->h) {
            SDL_BlitSurface(textSurf, nullptr, canvas, &dstRect);
        } else {
            SDL_BlitSurfaceScaled(textSurf, nullptr, canvas, &dstRect, SDL_SCALEMODE_NEAREST);
        }
        SDL_DestroySurface(textSurf);
    }
}

void ypaworld_func158__sub4__sub1__sub4(NC_STACK_ypaworld *yw, UserData *usr, TInputState *inpt)
{
    TBriefengScreen *brf = &yw->_briefScreen;

    if ( yw->_briefScreen.Stage == TBriefengScreen::STAGE_MOVIE )
    {
        yw->sub_4491A0(yw->_briefScreen.MovieStr);
        brf->Stage = TBriefengScreen::STAGE_LOADED;
    }
    else
    {

        switch ( yw->_briefScreen.TimerStatus )
        {
        case TBriefengScreen::TIMER_NORMAL:
            yw->_briefScreen.CurrTime += inpt->Period;
            break;

        case TBriefengScreen::TIMER_STOP:
            inpt->Period = 1;
            yw->_briefScreen.CurrTime += inpt->Period;
            break;

        case TBriefengScreen::TIMER_FAST:
            yw->_briefScreen.CurrTime += inpt->Period;

            if ( yw->_briefScreen.Stage == 30 )
            {
                yw->_briefScreen.Stage = 31;
                yw->_briefScreen.TimerStatus = TBriefengScreen::TIMER_NORMAL;
            }
            else if ( yw->_briefScreen.ActiveElementID == -1 )
            {
                yw->_briefScreen.TimerStatus = TBriefengScreen::TIMER_NORMAL;
            }
            else
            {
                switch (yw->_briefScreen.Stage)
                {
                case TBriefengScreen::STAGE_PLAYER_RN:
                case TBriefengScreen::STAGE_KEYS_RN:
                case TBriefengScreen::STAGE_TECH_RN:
                case TBriefengScreen::STAGE_ENMHS_RN:
                case TBriefengScreen::STAGE_ENMFRC_RN:
                case TBriefengScreen::STAGE_BUDDY_RN:
                case TBriefengScreen::STAGE_GATE_RN:
                    yw->_briefScreen.CurrTime = 2500 * (yw->_briefScreen.ActiveElementID + 1) + yw->_briefScreen.StartTime;
                    break;
                default:
                    break;
                }

                yw->_briefScreen.TimerStatus = TBriefengScreen::TIMER_NORMAL;
            }
            break;

        case TBriefengScreen::TIMER_RESTART:
            yw->_briefScreen.TimerStatus = TBriefengScreen::TIMER_NORMAL;
            yw->_briefScreen.Stage = 29;
            break;

        default:
            break;
        }

        switch ( yw->_briefScreen.Stage )
        {
        case TBriefengScreen::STAGE_LOADED:
            ypaworld_func158__sub4__sub1__sub4__sub3(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_SCALING:
            ypaworld_func158__sub4__sub1__sub4__sub4(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_SCALEEND:
            ypaworld_func158__sub4__sub1__sub4__sub5(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_PLAYER_ST:
            ypaworld_func158__sub4__sub1__sub4__sub6(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_PLAYER_RN:
            if ( yw->_briefScreen.SelectedObjID == -1 )
                ypaworld_func158__sub4__sub1__sub4__sub7(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_PLAYER_END:
            yw->_briefScreen.Stage = TBriefengScreen::STAGE_GATE_ST;
            break;
        case TBriefengScreen::STAGE_KEYS_ST:
            yw_BriefSetupKeySectors(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_KEYS_RN:
            if ( yw->_briefScreen.SelectedObjID == -1 )
                yw_BriefUpdateKeySectors(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_KEYS_END:
            yw->_briefScreen.Stage = TBriefengScreen::STAGE_TECH_ST;
            break;
        case TBriefengScreen::STAGE_TECH_ST:
            ypaworld_func158__sub4__sub1__sub4__sub10(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_TECH_RN:
            if ( yw->_briefScreen.SelectedObjID == -1 )
                ypaworld_func158__sub4__sub1__sub4__sub11(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_TECH_END:
            yw->_briefScreen.Stage = TBriefengScreen::STAGE_ENMHS_ST;
            break;
        case TBriefengScreen::STAGE_ENMHS_ST:
            ypaworld_func158__sub4__sub1__sub4__sub12(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_ENMHS_RN:
            if ( yw->_briefScreen.SelectedObjID == -1 )
                ypaworld_func158__sub4__sub1__sub4__sub13(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_ENMHS_END:
            yw->_briefScreen.Stage = TBriefengScreen::STAGE_ENMFRC_ST;
            break;
        case TBriefengScreen::STAGE_ENMFRC_ST:
            ypaworld_func158__sub4__sub1__sub4__sub14(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_ENMFRC_RN:
            if ( yw->_briefScreen.SelectedObjID == -1 )
                ypaworld_func158__sub4__sub1__sub4__sub15(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_ENMFRC_END:
            yw->_briefScreen.Stage = TBriefengScreen::STAGE_BUDDY_ST;
            break;
        case TBriefengScreen::STAGE_BUDDY_ST:
            ypaworld_func158__sub4__sub1__sub4__sub16(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_BUDDY_RN:
            if ( yw->_briefScreen.SelectedObjID == -1 )
                ypaworld_func158__sub4__sub1__sub4__sub17(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_BUDDY_END:
            yw->_briefScreen.AddObjectsFlag = false;
            yw->_briefScreen.Stage = TBriefengScreen::STAGE_PLAYER_ST;
            break;
        case TBriefengScreen::STAGE_GATE_ST:
            ypaworld_func158__sub4__sub1__sub4__sub18(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_GATE_RN:
            if ( yw->_briefScreen.SelectedObjID == -1 )
                ypaworld_func158__sub4__sub1__sub4__sub19(yw, inpt, brf);
            break;
        case TBriefengScreen::STAGE_GATE_END:
            yw->_briefScreen.Stage = TBriefengScreen::STAGE_KEYS_ST;
            break;
        default:
            break;
        }

        stru_5C91D0.InputHandle(yw, inpt);
        stru_5C91D0.Formate(yw);

        sub_4ED434(yw, brf);

        ypaworld_func158__sub4__sub1__sub4__sub21(yw, inpt, brf);

        if ( brf->BriefingMapImg )
        {
            GFX::rstr_arg204 a4;

            a4.pbitm = brf->BriefingMapImg->GetBitmap();

            a4.float4 = Common::FRect(-1.0, -1.0, 1.0, 1.0);
            a4.float14 = Common::FRect(-1.0, -1.0, 1.0, 1.0);

            GFX::Engine.raster_func204(&a4);
        }

        GFX::Engine.raster_func204(&brf->MapBlitParams);
        yw_RenderBriefingLocations(yw, brf, false, 0);

        GFX::Engine.draw2DandFlush();

        if ( !System::IniConf::GameBriefingTextRender.Get<bool>() )
            ypaworld_func158__DrawVehicle(yw, brf, inpt);

        ypaworld_func158__sub4__sub1__sub4__sub1(yw, brf);
        ypaworld_func158__sub4__sub1__sub4__sub0(yw);

        GFX::Engine.ProcessDrawSeq(stru_5C91D0.cmdCommands, &stru_5C91D0.cmdInclude);

        ypaworld_func158__sub4__sub1__sub4__sub2(yw, brf, inpt, 0, 2);

        // Location names last, so no map icon covers them.
        yw_RenderBriefingLocations(yw, brf, false, 1);
    }
}
