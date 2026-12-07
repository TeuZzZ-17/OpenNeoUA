// Rendering of the game view: sectors, fillers, sky, super waves, transient VPs and camera preparation.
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

void NC_STACK_ypaworld::RenderAdditionalBeeBox(Common::Point sect, TRenderingSector *sct, baseRender_msg *bs77)
{
    sct->dword8 = 0;
    sct->dword4 = 0;

    if ( IsSector( sect ) )
    {
        sct->dword4 = 1;
        sct->p_cell = &_cells( sect );

        vec3d pos = World::SectorIDToCenterPos3( sect );
        pos.y = sct->p_cell->height;

        _beeBox->SetPosition(pos);

        if ( _beeBox->Render(bs77, nullptr) )
        {
            sct->dword8 = 1;
        }
    }
}

namespace {
// animatedOnly: first pass looks for the animated plasma mesh (the one the
// vehicle Genesis cycles through), second pass accepts any textured mesh.
const GFX::TMesh *FindBuildingGenesisReference(NC_STACK_base *base, bool animatedOnly)
{
    if (!base) return nullptr;
    for (const auto &mesh : base->Meshes)
    {
        const bool animated = (mesh.Mat.Flags & GFX::RFLAGS_DYNAMIC_TEXTURE) &&
                              mesh.Mat.TexSource && !mesh.CoordsCache.empty();
        if ((mesh.Mat.Flags & GFX::RFLAGS_TEXTURED) && (!animatedOnly || animated) &&
            (mesh.Mat.Tex || mesh.Mat.TexSource || !mesh.CoordsCache.empty()))
            return &mesh;
    }
    for (auto *kid : base->GetKidList())
        if (const auto *reference = FindBuildingGenesisReference(kid, animatedOnly)) return reference;
    return nullptr;
}

const GFX::TMesh *FindBuildingGenesisReference(NC_STACK_base *base)
{
    if (const auto *animated = FindBuildingGenesisReference(base, true)) return animated;
    return FindBuildingGenesisReference(base, false);
}
}

void NC_STACK_ypaworld::RenderSector(TRenderingSector *sct, baseRender_msg *bs77)
{
    cellArea *pcell = sct->p_cell;

    // Buildings share the same render-message tint path as Vehicle/Weapon VPs.
    // Keep it strictly per draw because the BASE models and render message are
    // shared; leaking these values would tint unrelated sectors or actors.
    auto renderBuilding = [this, bs77, pcell](NC_STACK_base *base,
                                 NC_STACK_base::Instance *instance,
                                 const World::TVisualTint &tint,
                                 const GFX::TMesh *genesis = nullptr, int owner = 0)
    {
        if ( !base )
            return;

        const GFX::TMesh *oldGenesis = bs77->genesisReference;
        const GFX::TColorF oldTint = bs77->tint;
        const GFX::TColorF oldParticleTint = bs77->particleTint;
        const bool oldColorizeTint = bs77->colorizeTint;
        const bool oldParticleColorizeTint = bs77->particleColorizeTint;
        const bool oldExcludeSectorTerrainFromTint = bs77->excludeSectorTerrainFromTint;

        if ( !tint.IsNeutral() )
        {
            const GFX::TColorF renderTint(tint.r, tint.g, tint.b, tint.a);
            bs77->tint = renderTint;
            bs77->particleTint = renderTint;
            bs77->colorizeTint = tint.ColorizesRGB();
            bs77->particleColorizeTint = tint.ColorizesRGB();
            bs77->excludeSectorTerrainFromTint = true;
        }
        else
        {
            bs77->tint = GFX::TColorF(1.0, 1.0, 1.0, 1.0);
            bs77->particleTint = GFX::TColorF(1.0, 1.0, 1.0, 1.0);
            bs77->colorizeTint = false;
            bs77->particleColorizeTint = false;
            bs77->excludeSectorTerrainFromTint = false;
        }

        bs77->genesisReference = genesis;
        if (genesis)
        {
            GFX::TColorF plasmaTint(1.0f, 1.0f, 1.0f, 1.0f);
            const bool colorize = GetPlasmaFactionTint(owner, &plasmaTint);
            bs77->tint = plasmaTint;
            bs77->particleTint = plasmaTint;
            bs77->colorizeTint = colorize;
            bs77->particleColorizeTint = colorize;
            bs77->excludeSectorTerrainFromTint = true;
        }

        // Terrain and buildings of the sector receive decals, its units do not.
        const uint32_t oldFlags = bs77->flags;
        bs77->flags |= GFX::RFLAGS_DECAL_RECEIVER;
        // Its sun shadows stay on the level of this sector.
        bs77->shadowGround = pcell->height;

        base->Render(bs77, instance);

        bs77->shadowGround = NAN;
        bs77->genesisReference = oldGenesis;
        bs77->flags = oldFlags;
        bs77->tint = oldTint;
        bs77->particleTint = oldParticleTint;
        bs77->colorizeTint = oldColorizeTint;
        bs77->particleColorizeTint = oldParticleColorizeTint;
        bs77->excludeSectorTerrainFromTint = oldExcludeSectorTerrainFromTint;
    };

    // The legacy sector proxy is centered on the terrain. At high altitude,
    // looking upward can move that proxy completely outside the camera frustum
    // even though the player cockpit body or a tall RAND border wall is still
    // visible. Keep ordinary sector culling unchanged, but allow those two
    // camera-relevant visuals to reach their own mesh clipping stage.
    const bool renderSectorContents = sct->dword8 != 0;
    const bool scanBorderWalls = !renderSectorContents && pcell->IsBorder() && !_hideMapBorderWalls;

    if ( renderSectorContents || scanBorderWalls )
    {
        int v22 = 0;
        int constructionOwner = 0;
        const GFX::TMesh *constructionGenesis = nullptr;
        int constructionGround = -1;
        World::TVisualTint buildingTint;
        bool hasBuildingVisual = pcell->PurposeType != cellArea::PT_NONE;

        vec3d scel;
        if ( pcell->PurposeType == cellArea::PT_CONSTRUCTING )
        {
            auto it = _inBuildProcess.find(pcell->Id);
            if (it != _inBuildProcess.end())
            {
                TConstructInfo &bldProc = it->second;

                scel = vec3d::OY(bldProc.EndTime > 0 ? (float)bldProc.Time / (float)bldProc.EndTime : 1.0f);

                const World::TBuildingProto &proto = _buildProtos[ bldProc.BuildID ];
                pcell->type_id = proto.SecType;
                pcell->SectorType = _secTypeArray[ pcell->type_id ].SectorType;
                buildingTint = proto.tint;
                constructionOwner = bldProc.Owner;
                if (System::IniConf::GameBuildingVisualGenesis.Get<bool>() && _vhclModels.size() > 5)
                {
                    constructionGenesis = FindBuildingGenesisReference(_vhclModels[5]);
                    constructionGround = bldProc.GroundSecType;
                }

                v22 = 1;
            }
            else
            {
                hasBuildingVisual = false;
            }
        }
        else if ( hasBuildingVisual )
        {
            // sb_0x456384 stores this before special systems repurpose
            // PurposeIndex for a gate/gem/super-item index.
            buildingTint = pcell->BuildingTint;
        }

        // The construction plasma is transparent: under the building footprint
        // there is no ground, only the black void. Draw a plain-ground sector of
        // the set there, a little lower so the building's own ground and floor
        // stay on top of it, until construction completes.
        if ( v22 && constructionGenesis && constructionGround >= 0 && renderSectorContents )
        {
            static constexpr float kConstructionGroundDrop = 4.0f; // y grows downward
            TSectorDesc &groundDesc = _secTypeArray[ constructionGround ];
            for (int zz = 0; zz < 3; zz++)
            {
                for (int xx = 0; xx < 3; xx++)
                {
                    const TSubSectorDesc *sub = groundDesc.SubSectors.At(xx, zz);
                    NC_STACK_base *ground = sub ? _legoArray[ sub->HPModels[0] ].Base : nullptr;
                    if ( !ground )
                        continue;

                    ground->SetPosition(sct->p_cell->CenterPos +
                                        vec3d((xx - 1) * 300.0, kConstructionGroundDrop, (zz - 1) * 300.0));
                    renderBuilding(ground, nullptr, World::TVisualTint());
                }
            }
        }

        int v17, v20;

        if ( pcell->SectorType == 1 )
        {
            v17 = 0;
            v20 = 1;
        }
        else
        {
            v17 = -1;
            v20 = 3;
        }

        TF::TForm3D *view = TF::Engine.GetViewPoint();
        const float shadowDist = (float)System::IniConf::GfxShadowDistance.Get<int32_t>();
        const float pieceRadius = (pcell->SectorType == 1) ? 1100.0f : 500.0f;

        for (int zz = 0; zz < v20; zz++)
        {
            for (int xx = 0; xx < v20; xx++)
            {
                vec3d pos = sct->p_cell->CenterPos + vec3d((v17 + xx) * 300.0, 0.0, (v17 + zz) * 300.0);

                if ( v22 )
                {
                    if ( !renderSectorContents )
                        continue;

                    bool pieceShadowOnly = false;
                    if ( view )
                    {
                        const vec3d viewPos = view->CalcSclRot.Transform(pos - view->CalcPos);
                        if ( !GFX::Engine.IsViewSphereVisible(viewPos, pieceRadius) )
                        {
                            if ( shadowDist <= 0.0f || (float)viewPos.length() - pieceRadius > shadowDist )
                                continue;
                            pieceShadowOnly = true;
                        }
                    }

                    NC_STACK_base *bld = _legoArray[ _secTypeArray[ pcell->type_id ].SubSectors.At(xx, zz)->HPModels[0] ].Base;

                    bld->SetStatic(false);

                    bld->SetScale(scel, NC_STACK_base::UF_Y); //Scale only Y
                    bld->SetPosition(pos);

                    NC_STACK_base::CheckOpts( &pcell->BldVPOpts.At(xx, zz), bld );

                    const uint32_t savedFlags = bs77->flags;
                    if ( pieceShadowOnly )
                        bs77->flags |= GFX::RFLAGS_SHADOW_ONLY;
                    renderBuilding(bld, pcell->BldVPOpts.At(xx, zz), buildingTint,
                                   constructionGenesis, constructionOwner);
                    bs77->flags = savedFlags;

                    bld->SetStatic(true);
                }
                else
                {
                    const int legoId = GetLegoBld(pcell, xx, zz);
                    NC_STACK_base *bld = _legoArray[ legoId ].Base;

                    const bool borderWallModel =
                        pcell->IsBorder() &&
                        legoId >= kMapBorderWallFirstLego &&
                        legoId <= kMapBorderWallLastLego;

                    if ( !renderSectorContents && !borderWallModel )
                        continue;

                    bool pieceShadowOnly = false;
                    if ( !borderWallModel && view )
                    {
                        const vec3d viewPos = view->CalcSclRot.Transform(pos - view->CalcPos);
                        if ( !GFX::Engine.IsViewSphereVisible(viewPos, pieceRadius) )
                        {
                            if ( shadowDist <= 0.0f || (float)viewPos.length() - pieceRadius > shadowDist )
                                continue;
                            pieceShadowOnly = true;
                        }
                    }

                    const bool hideBorderWall = _hideMapBorderWalls && borderWallModel;
                    const bool straightenBorderWall =
                        !hideBorderWall && _borderWallTopReady && borderWallModel;
                    const bool transformBorderWall = hideBorderWall || straightenBorderWall;

                    vec3d originalScale;
                    bool originalStatic = false;

                    if ( transformBorderWall )
                    {
                        originalScale = bld->GetScale();
                        originalStatic = bld->IsStatic();

                        vec3d wallScale = originalScale;
                        if ( hideBorderWall )
                        {
                            // RAND boundary BASEs contain both the vertical wall and
                            // their ground strip. Collapse only Y so wall polygons become
                            // degenerate while the XZ ground geometry remains rendered.
                            wallScale.y = 0.0f;
                        }
                        else
                        {
                            wallScale.y = (pcell->CenterPos.y - _borderWallTopY) /
                                          kMapBorderWallVanillaHeight;

                            // The target is selected from the highest vanilla wall,
                            // therefore this normally only extends shorter segments.
                            if ( !isfinite(wallScale.y) || wallScale.y < 1.0 )
                                wallScale.y = 1.0;
                        }

                        // Static BASE rendering ignores scale. Temporarily use the
                        // full transform and restore the shared model immediately.
                        bld->SetStatic(false);
                        bld->SetScale(wallScale, NC_STACK_base::UF_Y);
                    }

                    bld->SetPosition(pos);

                    NC_STACK_base::CheckOpts( &pcell->BldVPOpts.At(xx, zz), bld );

                    // OpenNeoUA custom: a piece reached by a terrain crater
                    // draws its own dug copy instead of the shared model.
                    NC_STACK_base::Instance *pieceOpts = pcell->BldVPOpts.At(xx, zz);
                    if ( pieceOpts )
                        pieceOpts->meshOverride = transformBorderWall
                            ? nullptr
                            : TerrainCraterPieceMeshes(*pcell, xx, zz, legoId, pos);

                    const uint32_t savedFlags = bs77->flags;
                    if ( pieceShadowOnly )
                        bs77->flags |= GFX::RFLAGS_SHADOW_ONLY;
                    renderBuilding(bld, pcell->BldVPOpts.At(xx, zz),
                                   hasBuildingVisual ? buildingTint : World::TVisualTint());
                    bs77->flags = savedFlags;

                    if ( pieceOpts )
                        pieceOpts->meshOverride = nullptr;

                    if ( transformBorderWall )
                    {
                        bld->SetScale(originalScale, NC_STACK_base::UF_Y);
                        bld->SetStatic(originalStatic);
                    }
                }
            }
        }
    }

    // Dynamic actors must not inherit visibility from the terrain-centered
    // sector proxy. At high altitude that proxy can leave the frustum while an
    // aircraft in the same sector is still visible. Each actor keeps its own
    // VP/skeleton clipping, stealth and first-person body rules in Render().
    for ( NC_STACK_ypabact* &bact : pcell->unitsList )
        bact->Render(bs77);
}

void NC_STACK_ypaworld::yw_renderSky(baseRender_msg *rndr_params)
{
    if ( _skyObject )
    {
        float v6 = rndr_params->maxZ;
        uint32_t flags = rndr_params->flags;

        const int32_t horizonDistance = GetSkyHorizonDistance();
        if ( _skyAppliedHorizonDistance != horizonDistance )
        {
            const float scale =
                (float)horizonDistance / (float)YW_SKY_HORIZON_DISTANCE_REFERENCE;
            _skyObject->SetScale(_skyBaseScale * scale,
                                 NC_STACK_base::UF_X |
                                 NC_STACK_base::UF_Y |
                                 NC_STACK_base::UF_Z);
            _skyAppliedHorizonDistance = horizonDistance;
        }

        // The sky remains centered on the controlled viewer exactly like the
        // original game; only its radius changes with gfx.skydistance.
        _skyObject->SetPosition( _viewerBact->_position + vec3d::OY(_skyHeight) );

        rndr_params->maxZ = GFX::SKY_FAR_CLIP;

        // The visible sky uses the extended sky projection and therefore must
        // not write incompatible depth values. Rasterize() follows it with an
        // invisible world-projection depth pass of the same dome, restoring the
        // continuous vanilla-style horizon mask without sacrificing modern sky range.
        rndr_params->flags = GFX::RFLAGS_SKY
                           | GFX::RFLAGS_COMPUTED_COLOR
                           | GFX::RFLAGS_DISABLE_ZWRITE;

        _skyObject->Render(rndr_params, nullptr);

        rndr_params->maxZ = v6;
        rndr_params->flags = flags;
    }
}

bool NC_STACK_ypaworld::IsVisibleMapPos(vec2d pos)
{
    Common::Point pt( ((pos.x + 150) / 300) / 4, ((-pos.y + 150) / 300) / 4 );

    if ( !IsGamePlaySector( pt ) || !_viewerBact )
        return false;

    Common::Point dist = _viewerBact->_cellId.AbsDistance( pt );
    const int visibleRadius = (_renderSectors - 1) / 2;

    return dist.x + dist.y <= visibleRadius;
}

void NC_STACK_ypaworld::PrepareFiller(cellArea *sct, cellArea *sct2, float v9h, float v8h, bool vertical, TCellFillerCh *out, bool force)
{
    int x = _secTypeArray[ sct->type_id ].SurfaceType;
    int y = _secTypeArray[ sct2->type_id ].SurfaceType;

    const bool cached = out->Id1 == x && out->Id2 == y &&
        out->Heights[0] == sct->height && out->Heights[1] == sct2->height &&
        out->Heights[2] == v8h && out->Heights[3] == v9h;

    // OpenNeoUA custom: a seam changed by a terrain crater keeps its old shape
    // while this frame's crater rebuild budget is spent.
    if (!force && cached && (!out->craterStale || !TerrainCraterRebuildAllowed()))
        return;

    NC_STACK_base *bs;
    if (vertical)
        bs = _fillersVertical(x, y);
    else
        bs = _fillersHorizontal(x, y);

    UAskeleton::Data *skel = bs->GetSkeleton()->GetSkelet();

    vec2d pos = World::SectorIDToCenterPos2( sct2->CellId );

    bs->SetPosition( vec3d::X0Z( pos ), NC_STACK_base::UF_XZ );

    for (int i = 0; i < 4; i++)
        skel->POO[i].y = sct->height;

    for (int i = 4; i < 8; i++)
        skel->POO[i].y = sct2->height;

    skel->POO[8].y = v8h;
    skel->POO[9].y = v9h;

    bs->RecalcInternal(true);
    bs->MakeCoordsCache();

    out->FreeVBO();

    bs->MakeCache(out);
    ApplyTerrainCratersToFiller(out);

    out->MakeVBO();

    out->Id1 = x;
    out->Id2 = y;
    out->Heights[0] = sct->height;
    out->Heights[1] = sct2->height;
    out->Heights[2] = v8h;
    out->Heights[3] = v9h;
    out->craterStale = false;
}

void NC_STACK_ypaworld::PrepareAllFillers()
{
    for (int i = 0; i < _mapSize.x - 1; i++)
    {
        for (int j = 0; j < _mapSize.y - 2; j++)
        {
            cellArea *sct = &_cells(i, j);
            cellArea *sct2 = &_cells(i, j + 1);

            float h;
            if (i == _mapSize.x - 1)
                h = sct2->averg_height;
            else
                h = _cells(i + 1, j + 1).averg_height;

            PrepareFiller(sct, sct2, sct2->averg_height, h, false, &_cellsHFCache(i, j), true);
        }
    }

    for (int i = 0; i < _mapSize.x - 2; i++)
    {
        for (int j = 0; j < _mapSize.y - 1; j++)
        {
            cellArea *sct = &_cells(i, j);
            cellArea *sct2 = &_cells(i + 1, j);

            float h;
            if (i == _mapSize.x - 1)
                h = sct2->averg_height;
            else
                h = _cells(i + 1, j + 1).averg_height;

            PrepareFiller(sct, sct2, sct2->averg_height, h, true, &_cellsVFCache(i, j), true);
        }
    }
}

void NC_STACK_ypaworld::RenderFillers(baseRender_msg *arg)
{
    const uint32_t oldFlags = arg->flags;
    // Seams between sectors are ground: they receive decals and shadows, cast none.
    arg->flags |= GFX::RFLAGS_DECAL_RECEIVER | GFX::RFLAGS_NO_SHADOW_CAST;

    TF::TForm3D *view = TF::Engine.GetViewPoint();
    const auto fillerVisible = [view](const cellArea *sct, const cellArea *sct2)
    {
        if ( !view )
            return true;
        vec3d pos = vec3d::X0Z(World::SectorIDToCenterPos2(sct2->CellId));
        pos.y = (sct->height + sct2->height) * 0.5;
        return GFX::Engine.IsViewSphereVisible(view->CalcSclRot.Transform(pos - view->CalcPos), 850.0f);
    };

    //Render landscape linking parts
    for (int i = 0; i < _renderSectors; i++)
    {
        for (int j = 0; j < _renderSectors - 1; j++)
        {
            TRenderingSector &sct = rendering_sectors[j][i];
            TRenderingSector &sct2 = rendering_sectors[j + 1][i];

            if (sct.dword4 == 1 && sct2.dword4 == 1 &&
                (sct.dword8 == 1 || sct2.dword8 == 1) &&
                fillerVisible(sct.p_cell, sct2.p_cell))
            {
                float h;
                if (rendering_sectors[j + 1][i + 1].dword4 == 1)
                    h = rendering_sectors[j + 1][i + 1].p_cell->averg_height;
                else
                    h = sct2.p_cell->averg_height;

                TCellFillerCh &filler = _cellsVFCache( sct2.p_cell->CellId.x - 1, sct2.p_cell->CellId.y );
                PrepareFiller(sct.p_cell, sct2.p_cell, sct2.p_cell->averg_height, h, true, &filler);
                filler.Render(arg);
            }
        }
    }

    for (int i = 0; i < _renderSectors - 1; i++)
    {
        for (int j = 0; j < _renderSectors; j++)
        {
            TRenderingSector &sct = rendering_sectors[j][i];
            TRenderingSector &sct2 = rendering_sectors[j][i + 1];

            if (sct.dword4 == 1 && sct2.dword4 == 1 &&
                (sct.dword8 == 1 || sct2.dword8 == 1) &&
                fillerVisible(sct.p_cell, sct2.p_cell))
            {
                float h;
                if (rendering_sectors[j + 1][i + 1].dword4 == 1)
                    h = rendering_sectors[j + 1][i + 1].p_cell->averg_height;
                else
                    h = sct2.p_cell->averg_height;

                TCellFillerCh &filler = _cellsHFCache( sct2.p_cell->CellId.x, sct2.p_cell->CellId.y - 1 );
                PrepareFiller(sct.p_cell, sct2.p_cell, sct2.p_cell->averg_height, h, false, &filler);
                filler.Render(arg);
            }
        }
    }

    arg->flags = oldFlags;
}

void NC_STACK_ypaworld::RenderGame(base_64arg *bs64, int a2)
{
    if ( !_viewerBact )
        return;

    // Crater copies replaced last frame are no longer referenced.
    ReleaseRetiredTerrainCraters();
    RefreshTerrainCraterFootprints();

    TF::TForm3D *v5 = TF::Engine.GetViewPoint();

    if ( v5 )
        v5->CalcGlobal();

    baseRender_msg rndrs;

    rndrs.flags = (_skyRender && _skyObject) ? GFX::RFLAGS_ALPHA_FOG : 0;
    rndrs.frameTime = bs64->DTime;
    // Render-side animation belongs to the same gameplay clock as physics,
    // AI and timers.  Using the platform timestamp here let animated VP
    // textures and particle emitters continue at real speed during GEM
    // slowdown even though their spawn intervals and lifetimes were scaled.
    rndrs.globTime = GetGameplayRenderTimeStamp();
    rndrs.adeCount = 0;

    rndrs.minZ = 1.0;

    if ( _renderSectors == 5 )
        rndrs.maxZ = (float)_normalVizLimit + 100.0;
    else
        rndrs.maxZ = (float)_normalVizLimit + 400.0;

    const bool skyHorizonActive = _skyRender && _skyObject;
    const int32_t skyHorizonDistance = GetSkyHorizonDistance();

    // Keep CPU-side object preparation one sector beyond the visible horizon.
    // The sky depth mask performs the continuous final reveal; this budget only
    // prevents distant objects from being prepared unnecessarily early.
    if ( skyHorizonActive )
        rndrs.maxZ = std::min(rndrs.maxZ,
                              (float)skyHorizonDistance + World::CVSectorLength);

    int v6 = _renderSectors - 1;

    for (int j = 0; j < v6; j++)
    {
        for (int i = 0; i < v6; i++)
        {
            rendering_sectors[j][i].dword4 = 0;
            rendering_sectors[j][i].dword8 = 0;
        }
    }

    const int v29 = v6 / 2;

    // _renderSectors is already calculated from Sky Horizon Distance with
    // hidden safety sectors behind the dome. Do not clamp it again here:
    // doing so exposes black gaps between the terrain and the sky.
    const int renderRadius = v29;

    // Strict draw-distance sphere: a sector is only prepared and drawn when some part of it
    // can lie inside the visible-world sphere (the diamond window of sectors is wider).
    const float drawLimit = GetEffectDrawDistance();
    const vec3d viewPos = v5 ? v5->CalcPos : _viewerBact->_position;
    const float sectorReach = World::CVSectorLength * 0.7072f; // half diagonal of a sector
    const auto sectorInSphere = [&](const Common::Point &pt)
    {
        const vec3d center = World::SectorIDToCenterPos3(pt);
        const float dx = center.x - viewPos.x;
        const float dz = center.z - viewPos.z;
        return std::sqrt(dx * dx + dz * dz) - sectorReach <= drawLimit;
    };

    for (int i = 0; i <= renderRadius; i++)
    {
        int v28 = renderRadius - i;

        for (int j = -i; j <= i; j++)
        {
            TRenderingSector *sct = &rendering_sectors[v29 + j][v29 - v28];

            const Common::Point sectPt = _viewerBact->_cellId + Common::Point(j, -v28);
            if ( !sectorInSphere(sectPt) )
            {
                sct->dword4 = 0;
                sct->dword8 = 0;
                continue;
            }

            RenderAdditionalBeeBox( sectPt, sct, &rndrs);

            if ( sct->dword4 )
                RenderSector(sct, &rndrs);

        }

        if ( -v28 != v28 )
        {
            for (int j = -i; j <= i; j++)
            {
                TRenderingSector *sct = &rendering_sectors[v29 + j][v29 + v28];

                const Common::Point sectPt = _viewerBact->_cellId + Common::Point(j, v28);
                if ( !sectorInSphere(sectPt) )
                {
                    sct->dword4 = 0;
                    sct->dword8 = 0;
                    continue;
                }

                RenderAdditionalBeeBox( sectPt, sct, &rndrs);

                if ( sct->dword4 )
                    RenderSector(sct, &rndrs);
            }
        }
    }


    RenderSuperItems(&rndrs);

    RenderFillers(&rndrs);

    RenderProceduralEnergyFX(&rndrs);

    RenderGroundDecals(&rndrs);

    RenderGroundDecalSmoke(&rndrs);

    yw_RenderTransientVPs(this, &_transientVPs, &rndrs);

    bs64->field_C = rndrs.adeCount;

    _polysCount = rndrs.adeCount;
    _polysDraw = 7777;


    area_arg_65 rrg;
    rrg.timeStamp = GetGameplayRenderTimeStamp();
    rrg.frameTime = bs64->DTime;
    rrg.minZ = 1.0;
    // Particles outlive their emitter's visibility; use the visible-world limit
    // (sky horizon), not the CPU budget or the extra sectors behind the horizon.
    rrg.maxZ = drawLimit;
    rrg.fadeStart = drawLimit - (float)_normalFadeLength;
    rrg.fadeLength = (float)_normalFadeLength;
    rrg.ViewTForm = TF::Engine.GetViewPoint();
    rrg.OwnerTForm = nullptr;
    rrg.flags = 0;


    ParticleSystem().UpdateRender(&rrg, bs64->DTime);

    GFX::Engine.BeginScene();

    if ( _skyRender )
        yw_renderSky(&rndrs);

    PrepareFrameLighting();

    GFX::Engine.Rasterize();

    GFX::Engine.EndScene();

    if ( a2 )
    {
        uint32_t tpm = profiler_begin();
        sb_0x4d7c08__sub0(this);
        yw_FinalizePriorityGameplayUi(this);
        _profileVals[PFID_NEWGUITIME] = profiler_end(tpm);
    }
}

void NC_STACK_ypaworld::CameraPrepareRender(TGameRecorder *rcrd, NC_STACK_ypabact *bact, TInputState *inpt)
{
    extern tehMap robo_map;
    extern squadMan squadron_manager;

    float fperiod = inpt->Period / 1000.0;

    if ( inpt->ClickInf.flag & TClickBoxInf::FLAG_RM_DOWN )
    {

        if ( _mouseGrabbed )
            _mouseGrabbed = false;
        else if ( inpt->ClickInf.selected_btn != &robo_map  &&  inpt->ClickInf.selected_btn != &squadron_manager )
            _mouseGrabbed = true;
    }

    if ( inpt->Buttons.Is(0) )
        rcrd->rotation_matrix = mat3x3::Ident();

    ypaworld_func163__sub2__sub1(this, fperiod, inpt);

    if ( _mouseGrabbed )
        ypaworld_func163__sub2__sub0(this, fperiod, inpt);

    if ( rcrd->field_80 == 16 )
    {
        recorder_set_bact_pos(bact, rcrd->field_44);
        bact->_rotation = rcrd->rotation_matrix;
    }
    else if ( rcrd->field_80 == 18 )
    {
        for ( NC_STACK_ypabact * &unit : _userRobo->GetKidList() )
        {
            if ( rcrd->field_84 == unit->_gid )
            {
                vec3d v35 = unit->_position + unit->_rotation.Transpose().Transform(rcrd->field_44);
                recorder_set_bact_pos(bact, v35);

                bact->_rotation = rcrd->rotation_matrix * unit->_rotation;
                break;
            }
        }
    }
    else if ( rcrd->field_80 == 20 )
    {
        for ( NC_STACK_ypabact * &unit : _userRobo->GetKidList() )
        {
            if ( rcrd->ctrl_bact_id == unit->_gid )
            {
                vec3d a3a = unit->_position + unit->_rotation.Transpose().Transform(rcrd->field_44);
                recorder_set_bact_pos(bact, a3a);

                bact->_rotation = rcrd->rotation_matrix * unit->_rotation;
                break;
            }
        }
    }

    bact->_fly_dir = bact->_old_pos - bact->_position;

    float v39 = bact->_fly_dir.length();
    if ( v39 <= 0.0 )
    {
        bact->_fly_dir = vec3d::OX(1.0);
        bact->_fly_dir_length = 0;
    }
    else
    {
        bact->_fly_dir /= v39;

        if ( fperiod <= 0.0 )
            bact->_fly_dir_length = 0;
        else
            bact->_fly_dir_length = (v39 / fperiod) / 6.0;
    }

    bact->_tForm.Pos = bact->_position;
    bact->_tForm.SclRot = bact->_rotation;
}
