// HUD markers: spy opacity, unit life bars, overlay cursors, weapon lock and target markers, radar.
#include <inttypes.h>
#include <string.h>
#include <math.h>
#include <iterator>
#include <array>
#include <algorithm>
#include <map>
#include <vector>
#include "common/env.h"
#include "common/includes.h"
#include "game/yw_internal.h"
#include "game/yw.h"
#include "game/yw_net.h"
#include "nucleus/loaders.h"
#include "gui/font.h"
#include "game/yparobo.h"
#include "game/ypagun.h"
#include "platform/windp.h"
#include "world/analyzer.h"
#include "game/database_session.h"
#include "system/inivals.h"
#include "game/yw_game_ui_internal.h"
#include "game/yw_ui_hud_parts.h"

namespace {
// Per-unit fade state of the enemy indicators, pruned against the current world.
std::map<const NC_STACK_ypabact *, EnemyIndicatorVisibilityState> g_enemyIndicatorVisibilityStates;
NC_STACK_ypaworld *g_enemyIndicatorVisibilityWorld = nullptr;
int32_t g_enemyIndicatorVisibilityLastGameTime = 0;
uint32_t g_enemyIndicatorVisibilityLastPrune = 0;
}

bool yw_ShouldHideControlledUnitWorldUi(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact)
{
    // In cockpit view, hide only the world-space overlay that belongs to the
    // directly controlled player unit. All other units and world UI remain visible.
    return yw && bact && yw->_userUnit && !yw->IsSpectatorControlled() &&
           yw->_userUnit->IsCockpitCameraActive() && bact == yw->_userUnit;
}

int yw_GetWorldUiSectorRadius(float maxDistance)
{
    if (maxDistance <= 0.0f)
        return 1;

    // A target can sit near the far edge of its sector while the viewer sits
    // near the opposite edge of another one, so keep one safety sector beyond
    // the pure distance/sector quotient. This prevents the candidate scan from
    // dropping an overlay before its opacity curve reaches zero.
    return std::max(1, (int)ceil(maxDistance / World::CVSectorLength) + 1);
}

void yw_PrepareEnemyIndicatorVisibilityStates(NC_STACK_ypaworld *yw)
{
    if ( !yw )
        return;

    const uint32_t now = (uint32_t)yw->_timeStamp;
    if ( g_enemyIndicatorVisibilityWorld != yw ||
         yw->_timeStamp < g_enemyIndicatorVisibilityLastGameTime )
    {
        g_enemyIndicatorVisibilityStates.clear();
        g_enemyIndicatorVisibilityWorld = yw;
        g_enemyIndicatorVisibilityLastGameTime = yw->_timeStamp;
        g_enemyIndicatorVisibilityLastPrune = now;
        return;
    }

    g_enemyIndicatorVisibilityLastGameTime = yw->_timeStamp;
    if ( (uint32_t)(now - g_enemyIndicatorVisibilityLastPrune) <
         ENEMY_INDICATOR_VISIBILITY_PRUNE_INTERVAL_MS )
    {
        return;
    }

    for (auto it = g_enemyIndicatorVisibilityStates.begin();
         it != g_enemyIndicatorVisibilityStates.end(); )
    {
        const EnemyIndicatorVisibilityState &state = it->second;
        if ( state.world != yw ||
             (uint32_t)(now - state.lastTouched) >
                 ENEMY_INDICATOR_VISIBILITY_STATE_TTL_MS )
        {
            it = g_enemyIndicatorVisibilityStates.erase(it);
        }
        else
        {
            ++it;
        }
    }

    g_enemyIndicatorVisibilityLastPrune = now;
}

uint8_t yw_GetEnemyIndicatorVisibilityOpacity(NC_STACK_ypaworld *yw,
                                                      NC_STACK_ypabact *bact,
                                                      bool currentlyVisible,
                                                      vec3d *renderPosition)
{
    if ( !yw || !bact || !renderPosition )
        return 0;

    const uint32_t now = (uint32_t)yw->_timeStamp;
    auto stateIt = g_enemyIndicatorVisibilityStates.find(bact);

    if ( stateIt == g_enemyIndicatorVisibilityStates.end() )
    {
        // Never create a state for an enemy the player has not actually seen.
        // This keeps fog-of-war/radar semantics intact and avoids leaking
        // undiscovered units merely because they are within the UI distance.
        if ( !currentlyVisible )
            return 0;

        EnemyIndicatorVisibilityState state;
        state.world = yw;
        state.gid = bact->_gid;
        state.lastTouched = now;
        state.lastVisiblePosition = bact->_position;
        stateIt = g_enemyIndicatorVisibilityStates.emplace(bact, state).first;
    }

    EnemyIndicatorVisibilityState &state = stateIt->second;
    if ( state.world != yw || state.gid != bact->_gid )
    {
        if ( !currentlyVisible )
        {
            g_enemyIndicatorVisibilityStates.erase(stateIt);
            return 0;
        }

        state = EnemyIndicatorVisibilityState();
        state.world = yw;
        state.gid = bact->_gid;
        state.lastVisiblePosition = bact->_position;
    }

    state.lastTouched = now;
    if ( currentlyVisible )
        state.lastVisiblePosition = bact->_position;

    // game.world_ui_max_distance still owns the spatial fade. This short
    // time-domain transition only smooths the discrete radar/sector visibility
    // bit which otherwise removes enemy markers before distance opacity runs.
    const int32_t frameTime = std::max(0, std::min(yw->_frameTime, 100));
    const float opacityStep = ENEMY_INDICATOR_VISIBILITY_FADE_MS > 0
                                ? 255.0f * (float)frameTime /
                                      (float)ENEMY_INDICATOR_VISIBILITY_FADE_MS
                                : 255.0f;

    if ( currentlyVisible )
        state.opacity = std::min(255.0f, state.opacity + opacityStep);
    else
        state.opacity = std::max(0.0f, state.opacity - opacityStep);

    *renderPosition = currentlyVisible ? bact->_position : state.lastVisiblePosition;

    if ( !currentlyVisible && state.opacity <= 0.0f )
    {
        g_enemyIndicatorVisibilityStates.erase(stateIt);
        return 0;
    }

    return (uint8_t)dround(state.opacity);
}

bool yw_IsUfoSpyHudActive(NC_STACK_ypaworld *yw)
{
    return yw &&
           yw->IsUfoSpyUiControlContext() &&
           yw->IsUfoSpyUiEnabled();
}

uint8_t yw_GetUfoSpyWorldOpacity(NC_STACK_ypaworld *yw,
                                        NC_STACK_ypabact *bact)
{
    if ( !yw || !yw->IsUfoSpyUiControlContext() || !bact )
        return 0;

    const uint8_t playerOwner = yw->_userRobo->_owner;
    if ( bact == yw->_userUnit ||
         bact->_owner == World::OWNER_0 ||
         bact->_energy <= 0 ||
         bact->_energy_max <= 0 ||
         bact->_bact_type == BACT_TYPES_MISSLE ||
         bact->_status == BACT_STATUS_CREATE ||
         bact->_status == BACT_STATUS_BEAM ||
         bact->_status == BACT_STATUS_DEAD ||
         (bact->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2 |
                              BACT_STFLAG_CLEAN | BACT_STFLAG_NORENDER)) ||
         bact->ShouldHideFromStrategicUI() ||
         bact->IsInvisibleUnrevealed() ||
         // Spectator Mode sees every faction, including the Black Sect whose
         // interface is normally hidden from the other players.
         (!yw->IsSpectatorControlled() && bact->IsHiddenFor(playerOwner)) )
    {
        return 0;
    }

    const uint8_t worldUiOpacity = yw_GetWorldUiOpacity(yw, bact->_position);
    if ( worldUiOpacity == 0 )
        return 0;

    const float spyRadius = yw->GetUfoSpyUiRadius();
    if ( spyRadius <= 0.0f )
        return 0;

    // Keep Spy markers inside the same real 3D world window used by the
    // renderer. The authored Spy radius remains an independent horizontal
    // sensor distance and is never modified by optical zoom.
    const float renderDistance = (float)yw->getYW_normVisLimit();
    if ( renderDistance > 0.0f )
    {
        const vec3d renderDelta = bact->_position - yw->_viewerPosition;
        if ( renderDelta.dot(renderDelta) >= renderDistance * renderDistance )
            return 0;
    }

    const vec3d &spyOrigin = yw->IsSpectatorControlled() ?
        yw->_viewerPosition : yw->_userUnit->_position;
    const float dx = bact->_position.x - spyOrigin.x;
    const float dz = bact->_position.z - spyOrigin.z;
    const float horizontalDistance = sqrt(dx * dx + dz * dz);
    if ( horizontalDistance >= spyRadius )
        return 0;

    // Reuse the exact world-UI smoothstep curve for the UFO sensor boundary.
    // This gives Resistance and enemy arrows the same fade-in/fade-out instead
    // of allowing enemy markers to pop at the edge of the scanned area.
    const float fadeStart = yw_GetWorldUiFadeStart(spyRadius);
    if ( horizontalDistance <= fadeStart )
        return worldUiOpacity;

    float ratio = (spyRadius - horizontalDistance) / (spyRadius - fadeStart);
    ratio = std::max(0.0f, std::min(1.0f, ratio));
    ratio = ratio * ratio * (3.0f - 2.0f * ratio);
    const uint8_t spyOpacity = (uint8_t)dround(ratio * 255.0f);
    return std::min(worldUiOpacity, spyOpacity);
}

bool yw_ShouldRenderUfoSpyWorldArrow(NC_STACK_ypaworld *yw,
                                             NC_STACK_ypabact *bact)
{
    return yw_GetUfoSpyWorldOpacity(yw, bact) > 0;
}

bool yw_ShouldRenderUfoSpyWorldStatus(NC_STACK_ypaworld *yw,
                                              NC_STACK_ypabact *bact)
{
    return yw_IsUfoSpyHudActive(yw) &&
           yw_GetUfoSpyWorldOpacity(yw, bact) > 0;
}

static bool yw_GetWorldCooldownProgress(NC_STACK_ypabact *bact,
                                        float &progress, bool &waiting)
{
    const auto *gun = dynamic_cast<const NC_STACK_ypagun *>(bact);
    if ( gun && gun->IsSpawner() )
        return bact->GetCarrierSpawnCountdown(progress, waiting);

    if ( !bact->IsArtilleryShellPlatform() )
        return false;

    progress = bact->GetArtilleryShellReadinessRatio();
    waiting = false;
    return true;
}

void yw_RenderUnitLifeBar(NC_STACK_ypaworld *yw, CmdStream *cur, NC_STACK_ypabact *bact)
{
    if ( yw_ShouldHideControlledUnitWorldUi(yw, bact) )
        return;

    // OpenNeoUA invisible: no HP/shield/status bar or fraction triangle over a cloaked unit.
    if ( bact && bact->IsInvisibleUnrevealed() )
        return;

    const uint8_t worldUiOpacity = yw_GetWorldUiOpacity(yw, bact->_position);
    if (worldUiOpacity == 0)
        return;

    // Render fraction triangles above units

    float v6 = bact->_position.x - yw->_viewerPosition.x;
    float v5 = bact->_position.y - yw->_viewerPosition.y;
    float v9 = bact->_position.z - yw->_viewerPosition.z;

    mat3x3 corrected = yw->_viewerRotation;
    GFX::Engine.matrixAspectCorrection(corrected, false);

    float v44 = corrected.m00 * v6 + corrected.m01 * v5 + corrected.m02 * v9;
    float v46 = corrected.m10 * v6 + corrected.m11 * v5 + corrected.m12 * v9;
    float v37 = corrected.m20 * v6 + corrected.m21 * v5 + corrected.m22 * v9;

    if ( v37 > 30.0 && v44 < v37 )
    {
        if ( v44 > -v37 && v46 < v37 && v46 > -v37 )
        {
            int v11 = 0;
            int v33 = 0;
            int v34 = 0;
            int v36 = 0;
            int v30 = 0;

            if ( robo_map.IsOpen() )
            {
                v30 = 1;
                v11 = robo_map.x;
                v33 = v11 + robo_map.w;
                v36 = robo_map.y;
                v34 = v36 + robo_map.h;
            }

            float v45 = v44 * (1.0 / v37);
            float v47 = v46 * (1.0 / v37);
            GFX::Engine.viewZoomCorrection(v45, v47);
            if ( v45 < -1.0f || v45 > 1.0f || v47 < -1.0f || v47 > 1.0f )
                return;

            int v13;

            if ( yw->_screenSize.x >= 512 )
                v13 = 8;
            else
                v13 = 4;

            int v43 = v13 * yw->_guiTiles[50]->map[0].w;

            int v42 = (yw->_screenSize.x / 2) * (v45 + 1.0);
            int v41 = (yw->_screenSize.y / 2) * (v47 + 1.0);

            if ( !v30 || v42 <= v11 || v42 >= v33 || v41 <= v36 || v41 >= v34 )
            {
                v42 -= v43 / 2;
                v41 -= (yw->_guiTiles[50]->h / 2) + (yw->_screenSize.y / 16);

                int barHeight = yw->_guiTiles[50]->h;
                const YWProceduralStatusBarConfig &statusBarConfig = yw_GetProceduralStatusBarConfig();
                const bool hideWorldShield = statusBarConfig.hpEnabled;
                const bool newWorldShieldBar = statusBarConfig.shieldEnabled;
                int shieldTop = v41;
                int lifeTop = hideWorldShield ? shieldTop : shieldTop - barHeight - 1;

                // Optional world Shield bar, always directly under the HP bar.
                // It replaces the classic Shield row only while it is enabled.
                int shieldBarLeft = 0;
                int shieldBarTop = 0;
                int shieldBarWidth = 0;
                int shieldBarHeight = 0;
                if ( newWorldShieldBar )
                    yw_GetWorldShieldBarRect(v42, lifeTop, v43, barHeight, hideWorldShield,
                                             &shieldBarLeft, &shieldBarTop,
                                             &shieldBarWidth, &shieldBarHeight);

                // Bottom edge of the stacked unit UI: HP row plus whichever
                // Shield row/bar is actually drawn. Nothing else may enter it.
                int uiStackBottom = shieldTop + barHeight;
                if ( newWorldShieldBar )
                    uiStackBottom = std::max(uiStackBottom, shieldBarTop + shieldBarHeight);

                // Selection owns the small strip immediately above the vanilla
                // faction arrow. Keep the X fixed there and, only if needed,
                // lift the detailed HP/status stack so it can never overlap it.
                if ( yw_IsActiveSquadronSelectionUnit(yw, bact) )
                {
                    Common::Point selectionPoint(
                        v42 + v43 / 2,
                        shieldTop + barHeight / 2 + yw->_screenSize.y / 16);
                    int selectionCenterY = 0;
                    if ( yw_GetWorldSelectionXAnchor(yw, bact, selectionPoint,
                                                     nullptr, &selectionCenterY) )
                    {
                        const int selectionHalfArm =
                            yw_GetWorldSelectionXHalfArm(yw, bact);
                        const int selectionTop = selectionCenterY -
                                                 selectionHalfArm;
                        const int maxDetailedUiBottom = selectionTop -
                                                        kWorldSelectionXUiGap;
                        const int detailedUiBottom = uiStackBottom;
                        if ( detailedUiBottom > maxDetailedUiBottom )
                        {
                            const int lift = detailedUiBottom - maxDetailedUiBottom;
                            shieldTop -= lift;
                            lifeTop -= lift;
                            shieldBarTop -= lift;
                            uiStackBottom -= lift;
                        }
                    }
                }

                if ( v42 >= 0 )
                {
                    if ( v42 + v43 < yw->_screenSize.x && lifeTop >= 0 )
                    {
                        if ( uiStackBottom < yw->_screenSize.y )
                        {
                            FontUA::set_opacity(cur, worldUiOpacity);
                            yw_RenderUnitSquareBar(yw, cur, v42, lifeTop, v13, bact->_energy, bact->_energy_max, 2, 6, worldUiOpacity);
                            if ( newWorldShieldBar )
                            {
                                // Shield without the Debuff malus, so the bar can show what the Debuff took away.
                                const float shieldNow = bact->GetEffectiveShield();
                                float shieldFull = shieldNow;
                                const float shieldMalus = std::min(bact->_active_debuff.shield_malus, 1.0f);
                                if ( bact->_active_debuff.active && shieldMalus > 0.0f )
                                    shieldFull = shieldMalus < 1.0f ? shieldNow / (1.0f - shieldMalus) : (float)bact->_shield;

                                yw_RenderProceduralShieldBar(shieldBarLeft, shieldBarTop,
                                                             shieldBarWidth, shieldBarHeight,
                                                             (int)shieldNow, 100,
                                                             worldUiOpacity, (int)(shieldFull + 0.5f));
                            }
                            else if ( !hideWorldShield )
                                yw_RenderUnitSquareBar(yw, cur, v42, shieldTop, v13, (int)bact->GetEffectiveShield(), 100, 1, 5, worldUiOpacity);

                            int statusAnchorTop = lifeTop;
                            int artilleryShellCooldownTop = lifeTop - barHeight - 1;
                            if ( statusBarConfig.cooldownEnabled )
                            {
                                float progress = 0.0f;
                                bool waiting = false;
                                if ( yw_GetWorldCooldownProgress(bact, progress, waiting) )
                                {
                                    int barLeft, width, shieldThickness;
                                    yw_GetWorldShieldBarRect(v42, lifeTop, v43, barHeight, hideWorldShield,
                                                             &barLeft, nullptr, &width, &shieldThickness);
                                    int energyTop = lifeTop;
                                    int energyThickness = barHeight;
                                    if ( hideWorldShield )
                                        yw_GetProceduralHpStripRect(lifeTop, barHeight, &energyTop, &energyThickness);
                                    const int thickness = (shieldThickness + energyThickness + 1) / 2;
                                    const int top = energyTop - thickness - 1;
                                    const bool overlapsMap = v30 && barLeft < v33 && barLeft + width > v11 &&
                                                             top < v34 && top + thickness > v36;
                                    if ( top >= 0 && !overlapsMap )
                                    {
                                        yw_RenderProceduralProgressBar(barLeft, top, width, thickness, progress,
                                                                       statusBarConfig.cooldownTint, worldUiOpacity,
                                                                       waiting ? 0.45f : 1.0f);
                                        statusAnchorTop = std::min(lifeTop, top);
                                    }
                                }
                            }
                            else if ( artilleryShellCooldownTop >= 0 &&
                                 yw_RenderArtilleryShellCooldownBar(yw, cur, bact, v42, artilleryShellCooldownTop, v13) )
                            {
                                statusAnchorTop = artilleryShellCooldownTop;
                            }

                            World::TVhclProto *runtimeProto = yw->FindVhclProto(bact->GetRuntimeVehicleID());
                            const uint8_t killMarks = bact->GetSessionKillMarks();
                            const bool showKillMarks = killMarks > 0;
                            constexpr int markGap = 2;
                            constexpr int markHeight = 3;
                            const int killMarkReserve = showKillMarks ? markGap + markHeight + markGap : 0;
                            int killMarkCenterX = v42 + v43 / 2 - yw->_screenSize.x / 2;
                            if ( runtimeProto )
                                StatusIconRenderWorld(yw, bact, runtimeProto,
                                                      v42, statusAnchorTop, v43, barHeight,
                                                      worldUiOpacity, killMarkReserve,
                                                      &killMarkCenterX);

                            if ( showKillMarks )
                            {
                                if ( statusAnchorTop - markGap - markHeight >= 0 )
                                {
                                    const int tipY = statusAnchorTop - markGap - yw->_screenSize.y / 2;
                                    SDL_Color markerColor = yw->GetColor(bact->_owner);
                                    markerColor.a = worldUiOpacity;
                                    SDL_Color shadowColor = yw_GetNeutralSelectionShadowColor();
                                    shadowColor.a = worldUiOpacity;

                                    yw_DrawWorldKillMarks(killMarkCenterX + 1, tipY + 1,
                                                          killMarks, shadowColor);
                                    yw_DrawWorldKillMarks(killMarkCenterX, tipY,
                                                          killMarks, markerColor);
                                }
                            }
                            FontUA::set_opacity(cur, 255);
                        }
                    }
                }
            }
        }
    }
}

bool yw_IsExplicitWorldStatusTarget(NC_STACK_ypaworld *yw,
                                            NC_STACK_ypabact *bact,
                                            const std::vector<NC_STACK_ypabact *> &damageHoverTargets)
{
    if ( !yw || !bact )
        return false;

    if ( (yw->_guiActFlags & 0x20) && yw->_bactOnMouse == bact )
        return true;

    // Spectator Mode does not draw visor or damage bars separately.
    if ( yw->IsSpectatorControlled() )
        return false;

    if ( yw->_guiVisor.field_18 == bact )
        return true;

    return std::find(damageHoverTargets.begin(), damageHoverTargets.end(), bact) !=
           damageHoverTargets.end();
}

bool yw_IsExplicitWorldCursorTarget(
    NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact,
    const std::vector<NC_STACK_ypabact *> &damageHoverTargets)
{
    if ( !yw || !bact )
        return false;

    if ( (yw->_guiActFlags & 0x20) && yw->_bactOnMouse == bact )
        return true;

    // Damage cursors are not drawn separately in Spectator Mode.
    if ( yw->IsSpectatorControlled() )
        return false;

    return std::find(damageHoverTargets.begin(), damageHoverTargets.end(), bact) !=
           damageHoverTargets.end();
}

void yw_RenderUfoSpyWorldStatus(NC_STACK_ypaworld *yw, CmdStream *cur,
                                        NC_STACK_ypabact *bact,
                                        const std::vector<NC_STACK_ypabact *> &damageHoverTargets)
{
    if ( !bact )
        return;

    if ( yw_ShouldRenderUfoSpyWorldStatus(yw, bact) &&
         !yw_IsExplicitWorldStatusTarget(yw, bact, damageHoverTargets) )
    {
        // HP/shield/status is the optional detailed Spy layer toggled by U/MMB.
        // Normal hover/target/damage paths remain authoritative and are never
        // duplicated by this pass.
        yw_RenderUnitLifeBar(yw, cur, bact);
    }

    for ( NC_STACK_ypabact *kid : bact->_kidList )
        yw_RenderUfoSpyWorldStatus(yw, cur, kid, damageHoverTargets);
}

void yw_RenderUfoSpyWorldArrows(
    NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact,
    const std::vector<NC_STACK_ypabact *> &damageHoverTargets)
{
    if ( !bact )
        return;

    // The lightweight faction arrow is always part of the UFO sensor view,
    // even when the detailed HP/status overlay is toggled off. Reuse the exact
    // existing cursor renderer and let yw_GetUfoSpyWorldOpacity() provide the
    // same smooth fade curve for friendly and enemy units.
    if ( yw_ShouldRenderUfoSpyWorldArrow(yw, bact) &&
         !yw_IsExplicitWorldCursorTarget(yw, bact, damageHoverTargets) )
    {
        yw_RenderCursorOverUnitWithOpacity(yw, bact, bact->_position, 255);
    }

    for ( NC_STACK_ypabact *kid : bact->_kidList )
        yw_RenderUfoSpyWorldArrows(yw, kid, damageHoverTargets);
}

void yw_DrawWorldSelectionX(int centerX, int centerY, int halfArm, SDL_Color color)
{
    GFX::Engine.raster_func217(color);
    GFX::Engine.raster_func201(Common::Line(centerX - halfArm,
                                            centerY - halfArm,
                                            centerX + halfArm,
                                            centerY + halfArm));
    GFX::Engine.raster_func201(Common::Line(centerX - halfArm,
                                            centerY + halfArm,
                                            centerX + halfArm,
                                            centerY - halfArm));
}

bool yw_GetWorldSelectionXAnchor(NC_STACK_ypaworld *yw,
                                         NC_STACK_ypabact *bact,
                                         const Common::Point &point,
                                         int *centerXOut,
                                         int *centerYOut)
{
    if ( !yw || !bact || (!centerXOut && !centerYOut) )
        return false;

    // Selection replaces the vanilla faction arrow instead of stacking another
    // symbol above it. Keep the same one-pixel optical X correction already used
    // by the selection marker and the exact vanilla vertical arrow offset.
    const int markerCenterX = point.x - 1;
    const int markerCenterY = point.y - yw->_screenSize.y * 4 / 100;

    const int selectionHalfArm = yw_GetWorldSelectionXHalfArm(yw, bact);

    if ( markerCenterY - selectionHalfArm -
         kWorldSelectionXShadowOffset < 2 )
    {
        return false;
    }

    if ( centerXOut )
        *centerXOut = markerCenterX;
    if ( centerYOut )
        *centerYOut = markerCenterY;
    return true;
}

void yw_DrawWorldKillMarks(int centerX, int tipY, uint8_t marks, SDL_Color color)
{
    if ( marks == 0 )
        return;

    constexpr int halfMarkWidth = 4;
    constexpr int markHeight = 3;
    constexpr int markSpacing = 2;
    constexpr int opticalCenterOffsetX = -1;
    const int markWidth = halfMarkWidth * 2;
    const int totalWidth = marks * markWidth + (marks - 1) * markSpacing;
    const int firstCenterX = centerX + opticalCenterOffsetX -
                             totalWidth / 2 + halfMarkWidth;
    const int baseY = tipY - markHeight;

    GFX::Engine.raster_func217(color);
    for (uint8_t i = 0; i < marks; i++)
    {
        const int markCenterX = firstCenterX + i * (markWidth + markSpacing);
        GFX::Engine.raster_func201(Common::Line(markCenterX, tipY,
                                                markCenterX - halfMarkWidth, baseY));
        GFX::Engine.raster_func201(Common::Line(markCenterX - halfMarkWidth, baseY,
                                                markCenterX + halfMarkWidth, baseY));
        GFX::Engine.raster_func201(Common::Line(markCenterX + halfMarkWidth, baseY,
                                                markCenterX, tipY));
    }
}

bool yw_IsWorldBossMarkerUnit(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact)
{
    if ( !yw || !bact )
        return false;

    return bact->_bact_type == BACT_TYPES_ROBO ||
           (yw->_userRobo && bact->IsParentMyRobo() &&
            bact->_owner == yw->_userRobo->_owner);
}

int yw_GetWorldSelectionXHalfArm(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact)
{
    return yw_IsWorldBossMarkerUnit(yw, bact) ?
           kWorldSelectionXBossHalfArm :
           kWorldSelectionXHalfArm;
}

void yw_RenderOverlayCursors(
    NC_STACK_ypaworld *yw, CmdStream *cur,
    const std::vector<NC_STACK_ypabact *> &damageHoverTargets)
{
    NC_STACK_ypabact *activeCommander = nullptr;

    if ( yw->_activeCmdrRemapIndex >= 0 &&
         (size_t)yw->_activeCmdrRemapIndex < yw->_cmdrsRemap.size() )
    {
        activeCommander = yw->_cmdrsRemap[yw->_activeCmdrRemapIndex];
        if ( activeCommander->_status != BACT_STATUS_CREATE &&
             activeCommander->_status != BACT_STATUS_BEAM &&
             activeCommander->_status != BACT_STATUS_DEAD &&
             !activeCommander->ShouldHideFromStrategicUI() )
        {
            // For the active selection the cursor renderer replaces the normal
            // faction arrow with the X in the exact same marker position.
            if ( !yw_ShouldRenderUfoSpyWorldArrow(yw, activeCommander) )
                yw_RenderCursorOverUnit(yw, activeCommander);
        }

        for ( NC_STACK_ypabact *unit : activeCommander->_kidList )
        {
            if ( unit->_status != BACT_STATUS_CREATE &&
                 unit->_status != BACT_STATUS_BEAM &&
                 unit->_status != BACT_STATUS_DEAD &&
                 !unit->ShouldHideFromStrategicUI() )
            {
                if ( !yw_ShouldRenderUfoSpyWorldArrow(yw, unit) )
                    yw_RenderCursorOverUnit(yw, unit);
            }
        }
    }

    if ( yw->_preferences & World::PREF_ENEMYINDICATOR )
    {
        const int worldUiSectorRadius =
            yw_GetWorldUiSectorRadius(yw_GetWorldUiMaxDistance());
        int v5 = yw->_userUnit->_cellId.x - worldUiSectorRadius;
        int v16 = yw->_userUnit->_cellId.x + worldUiSectorRadius;
        int v17 = yw->_userUnit->_cellId.y - worldUiSectorRadius;
        int v14 = yw->_userUnit->_cellId.y + worldUiSectorRadius;

        if ( v5 < 1 )
            v5 = 1;

        if ( v17 < 1 )
            v17 = 1;

        if ( v16 >= yw->_mapSize.x )
            v16 = yw->_mapSize.x - 1;

        if ( v14 >= yw->_mapSize.y )
            v14 = yw->_mapSize.y - 1;

        yw_PrepareEnemyIndicatorVisibilityStates(yw);

        for (int i = v17; i <= v14; i++ )
        {
            for (int  j = v5; j <= v16; j++ )
            {
                cellArea &v8 = yw->_cells(j, i);
                const bool cellVisible = (robo_map.MapViewMask & v8.view_mask) != 0;

                for ( NC_STACK_ypabact* &bct : v8.unitsList )
                {
                    if ( bct->ShouldHideFromStrategicUI() )
                        continue;

                    if ( activeCommander &&
                         (bct == activeCommander || bct->_parent == activeCommander) )
                        continue;

                    // Host Stations use the same world-space inverted triangle as
                    // ordinary units. Keep missiles and hidden Robo guns excluded.
                    if ( bct->_bact_type == BACT_TYPES_MISSLE ||
                         bct->_status == BACT_STATUS_CREATE ||
                         bct->_status == BACT_STATUS_BEAM ||
                         bct->_status == BACT_STATUS_DEAD )
                    {
                        continue;
                    }

                    if ( bct->_bact_type == BACT_TYPES_GUN )
                    {
                        NC_STACK_ypagun *gun = (NC_STACK_ypagun *)bct;
                        if ( gun->IsRoboGun() )
                            continue;
                    }

                    vec3d renderPosition;
                    const uint8_t visibilityOpacity =
                        yw_GetEnemyIndicatorVisibilityOpacity(yw, bct, cellVisible,
                                                              &renderPosition);
                    if ( visibilityOpacity > 0 &&
                         !yw_ShouldRenderUfoSpyWorldArrow(yw, bct) )
                    {
                        yw_RenderCursorOverUnitWithOpacity(yw, bct, renderPosition,
                                                           visibilityOpacity);
                    }

                    if ( cellVisible && yw->_isNetGame )
                    {
                        if ( bct->_status_flg & BACT_STFLAG_ISVIEW )
                        {
                            if ( yw->_GameShell )
                                sb_0x4d7c08__sub0__sub4__sub0__sub0(yw, cur, bct);
                        }
                    }
                }
            }
        }
    }
}

bool yw_ProjectHUDMissileLockTarget(NC_STACK_ypaworld *yw, NC_STACK_ypabact *target, float *outX, float *outY)
{
    if ( !yw->_userUnit || !target || target->IsDestroyed() || target->_status == BACT_STATUS_DEAD )
        return false;

    if ( yw_GetWorldUiOpacity(yw, target->_position) == 0 )
        return false;

    vec3d targetPos = target->_position - yw->_userUnit->_position;

    mat3x3 corrected = yw->_userUnit->_rotation;
    GFX::Engine.matrixAspectCorrection(corrected, false);

    vec3d hudPos = corrected.Transform(targetPos);
    if ( hudPos.z == 0.0 )
        return false;

    *outX = hudPos.x / hudPos.z;
    *outY = hudPos.y / hudPos.z;
    GFX::Engine.viewZoomCorrection(*outX, *outY);
    return true;
}

void yw_RenderHUDWeaponLockMarker(NC_STACK_ypaworld *yw, sklt_wis *wis, UAskeleton::Data *wpn_wure, UAskeleton::Data *wpn_wure2,
        bool locked, float fromX, float fromY, float toX, float toY, float hudAppearProgress, const World::TVhclProto *vhcl)
{
    float lockProgress[2];
    wis_color_func func;
    SDL_Color primaryColor;
    SDL_Color secondaryColor;

    if ( locked )
    {
        for (int i = 0; i < 2; i++)
        {
            lockProgress[i] = (yw->_timeStamp - wis->field_7A) / 200.0;

            if ( lockProgress[i] > 1.0 )
                lockProgress[i] = 1.0;
        }

        primaryColor = yw->GetColor(27);
        secondaryColor = yw->GetColor(36);

        if ( wis->field_72 )
            func = sub_4E3D98;
        else
            func = nullptr;
    }
    else
    {
        lockProgress[0] = 0;
        lockProgress[1] = 0;

        secondaryColor = yw->GetColor(28);
        primaryColor = yw->GetColor(37);

        if ( wis->field_72 )
            func = sub_4E3B80;
        else
            func = nullptr;
    }

    if ( yw->_userUnit && !yw->_userUnit->IsPlayerPrimaryWeaponElevationAllowed() )
    {
        primaryColor = SDL_Color{255, 0, 0, 255};
        secondaryColor = primaryColor;
    }

    int cl1r = primaryColor.r;
    int cl1g = primaryColor.g;
    int cl1b = primaryColor.b;
    int cl2r = secondaryColor.r;
    int cl2b = secondaryColor.b;
    int cl2g = secondaryColor.g;

    for (int i = 0; i < 2; i++)
    {
        float drawX, drawY;

        if ( locked )
        {
            drawX = (toX - fromX) * lockProgress[i] + fromX;
            drawY = (toY - fromY) * lockProgress[i] + fromY;
        }
        else
        {
            drawX = toX;
            drawY = toY;
        }

        float scaleY = lockProgress[i] * -0.23 + 0.4;
        float scaleX = lockProgress[i] * -0.17 + 0.3;

        if ( hudAppearProgress < 1.4 )
            scaleY = scaleY * hudAppearProgress;

        float angle;

        if ( i & 1 )
        {
            angle = lockProgress[i] * 1.571;
        }
        else if ( lockProgress[i] >= 1.0 )
        {
            angle = (yw->_timeStamp - wis->field_7A) * 0.001 * 6.282;
        }
        else
        {
            angle = lockProgress[i] * -3.141;
        }

        float s = sin(angle);
        float c = cos(angle);

        UAskeleton::Data *sklt;

        if ( i & 1 )
        {
            sklt = wpn_wure;
        }
        else
        {
            sklt = wpn_wure2;
        }

        if ( sklt )
        {
            yw->_hud.cl1_r = cl1r;
            yw->_hud.cl1_g = cl1g;
            yw->_hud.cl1_b = cl1b;
            yw->_hud.cl2_r = cl2r;
            yw->_hud.cl2_g = cl2g;
            yw->_hud.cl2_b = cl2b;

            yw_RenderVector2D(yw, sklt, drawX, drawY, c, -s, s, c, scaleX, scaleY, primaryColor, func, 0, true);
        }
    }
}

void yw_RenderHUDTarget(NC_STACK_ypaworld *yw, sklt_wis *wis)
{
    UAskeleton::Data *mg_wure = nullptr;
    UAskeleton::Data *hud_wure = nullptr;
    UAskeleton::Data *wpn_wure = nullptr;
    UAskeleton::Data *wpn_wure2 = nullptr;

    float v86 = (yw->_timeStamp - wis->field_76 - 350) / 200.0;

    if ( v86 > 0.0 )
    {
        World::TVhclProto *vhcl;

        if ( yw->_userUnit )
        {
            vhcl = yw->FindVhclProto(yw->_userUnit->GetRuntimeVehicleID());
        }
        else
            vhcl = nullptr;

        if ( vhcl && vhcl->hud_wireframe )
            hud_wure = vhcl->hud_wireframe->GetSkelet();
        else
            hud_wure = nullptr;

        if ( vhcl && vhcl->mg_wireframe )
            mg_wure = vhcl->mg_wireframe->GetSkelet();
        else
            mg_wure = wis->sklts_intern[4];

        if ( vhcl && vhcl->wpn_wireframe_1 )
            wpn_wure = vhcl->wpn_wireframe_1->GetSkelet();
        else if ( yw->_guiVisor.field_4 == 2)
            wpn_wure = wis->sklts_intern[5];
        else if ( yw->_guiVisor.field_4 == 3 )
            wpn_wure = wis->sklts_intern[6];
        else if ( yw->_guiVisor.field_4 == 4 )
            wpn_wure = wis->sklts_intern[7];

        if ( vhcl && vhcl->wpn_wireframe_2 )
            wpn_wure2 = vhcl->wpn_wireframe_2->GetSkelet();
        else if ( yw->_guiVisor.field_4 == 2)
            wpn_wure2 = wis->sklts_intern[9];
        else if ( yw->_guiVisor.field_4 == 3 )
            wpn_wure2 = wis->sklts_intern[10];
        else if ( yw->_guiVisor.field_4 == 4 )
            wpn_wure2 = wis->sklts_intern[11];

        if ( yw->_guiVisor.field_18 )
        {
            if ( yw->_guiVisor.field_18 != wis->field_7E )
            {
                wis->field_7E = yw->_guiVisor.field_18;
                wis->field_7A = yw->_timeStamp;
            }
        }
        else
        {
            wis->field_7E = nullptr;
        }

        // Alternative View keeps only the vehicle info wireframe rendered by
        // yw_RenderInfoVehicleWire(). Hide the authored visor/weapon overlays.
        // The classic GEM popup is centered where the reticle is, so every
        // reticle overlay is hidden while it is on screen. The unit panel stays.
        const bool hideReticleOverlays =
            (yw->_userUnit && yw->_userUnit->IsAlternativeViewActive()) ||
            yw->IsGemPopupVisible();

        if ( !hideReticleOverlays && hud_wure )
        {
            SDL_Color v14 = yw->GetColor(34);
            yw_RenderVector2D(yw, hud_wure, 0.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0.99, 0.99, v14, nullptr, nullptr, true);
        }

        if ( !hideReticleOverlays && yw->_guiVisor.field_0 )
        {
            if ( mg_wure )
            {
                SDL_Color v15 = yw->GetColor(26);
                SDL_Color v16 = yw->GetColor(35);

                float a9 = 0.3;

                if ( v86 < 1.4 )
                    a9 = v86 * 0.3;

                wis_color_func func;

                if ( wis->field_72 )
                    func = sub_4E3B80;
                else
                    func = nullptr;

                sklt_wis *v19 = &yw->_hud;

                v19->cl1_r = v16.r;
                v19->cl1_g = v16.g;
                v19->cl1_b = v16.b;
                v19->cl2_r = v15.r;
                v19->cl2_g = v15.g;
                v19->cl2_b = v15.b;

                yw_RenderVector2D(yw, mg_wure, yw->_guiVisor.field_8, yw->_guiVisor.field_C, 1.0, 0.0, 0.0, 1.0, a9, 0.4, v16, func, nullptr, true);
            }
        }

        if ( !hideReticleOverlays && yw->_guiVisor.field_4 )
        {
            bool locked = yw->_guiVisor.field_18 != nullptr;
            const bool lockedTargetVisible = !locked ||
                yw_GetWorldUiOpacity(yw, yw->_guiVisor.field_18->_position) > 0;

            if ( lockedTargetVisible )
            {
                yw_RenderHUDWeaponLockMarker(yw, wis, wpn_wure, wpn_wure2, locked,
                        yw->_guiVisor.field_8, yw->_guiVisor.field_C,
                        yw->_guiVisor.field_10, yw->_guiVisor.field_14, v86, vhcl);
            }

            if ( locked && lockedTargetVisible && yw->_hudMissileMultiLockTargets.size() > 1 )
            {
                bool primaryInMultiLock = false;
                for (NC_STACK_ypabact *target : yw->_hudMissileMultiLockTargets)
                {
                    if ( target == yw->_guiVisor.field_18 )
                    {
                        primaryInMultiLock = true;
                        break;
                    }
                }

                if ( primaryInMultiLock )
                {
                    for (NC_STACK_ypabact *target : yw->_hudMissileMultiLockTargets)
                    {
                        if ( target == yw->_guiVisor.field_18 )
                            continue;

                        float targetX;
                        float targetY;
                        if ( yw_ProjectHUDMissileLockTarget(yw, target, &targetX, &targetY) )
                        {
                            yw_RenderHUDWeaponLockMarker(yw, wis, wpn_wure, wpn_wure2, true,
                                    yw->_guiVisor.field_8, yw->_guiVisor.field_C,
                                    targetX, targetY, v86, vhcl);
                        }
                    }
                }
            }
        }
    }
}

void yw_RenderCursorOverUnitWithOpacity(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact,
                                               const vec3d &renderPosition, uint8_t visibilityOpacity)
{
    const bool activeSquadronSelection =
        yw_IsActiveSquadronSelectionUnit(yw, bact);
    if ( yw_ShouldHideControlledUnitWorldUi(yw, bact) )
        return;

    // OpenNeoUA invisible: never draw the targeting cursor/box over a cloaked stealth unit.
    if ( bact && bact->IsInvisibleUnrevealed() )
        return;

    uint8_t worldUiOpacity = yw_GetWorldUiOpacity(yw, renderPosition);
    worldUiOpacity = (uint8_t)(((uint32_t)worldUiOpacity * visibilityOpacity + 127U) / 255U);
    if (worldUiOpacity == 0)
        return;

    float v6 = renderPosition.x - yw->_viewerPosition.x;
    float v4 = renderPosition.y - yw->_viewerPosition.y;
    float v8 = renderPosition.z - yw->_viewerPosition.z;

    mat3x3 corrected = yw->_viewerRotation;
    GFX::Engine.matrixAspectCorrection(corrected, false);

    float a3  = corrected.m00 * v6 + corrected.m01 * v4 + corrected.m02 * v8;
    float v33 = corrected.m10 * v6 + corrected.m11 * v4 + corrected.m12 * v8;
    float v30 = corrected.m20 * v6 + corrected.m21 * v4 + corrected.m22 * v8;

    if ( v30 > 30.0 && a3 < v30 )
    {
        if ( a3 > -v30 && v33 < v30 && v33 > -v30 )
        {
            SDL_Color v11 = yw->GetColor(bact->_owner);

            // The Black Sect colour is a dark grey that vanishes in dark levels.
            // Brighten it for the Spectator so the arrow stays readable.
            if ( yw->IsSpectatorControlled() && bact->_owner == World::OWNER_BLACK )
            {
                v11.r = (uint8_t)std::min(255, v11.r * 5 / 2);
                v11.g = (uint8_t)std::min(255, v11.g * 5 / 2);
                v11.b = (uint8_t)std::min(255, v11.b * 5 / 2);
            }

            v11.a = worldUiOpacity;
            UAskeleton::Data *v12 = yw->_hud.sklts_intern[13];

            float a3a = a3 / v30;
            float v34 = v33 / v30;
            GFX::Engine.viewZoomCorrection(a3a, v34);
            if ( a3a < -1.0f || a3a > 1.0f || v34 < -1.0f || v34 > 1.0f )
                return;

            if ( activeSquadronSelection )
            {
                Common::Point point;
                if ( yw_ProjectWorldSelectionPoint(yw, renderPosition, &point) )
                {
                    int markerCenterX = 0;
                    int markerCenterY = 0;
                    if ( yw_GetWorldSelectionXAnchor(yw, bact, point,
                                                     &markerCenterX, &markerCenterY) )
                    {
                        const int centerX = markerCenterX - yw->_screenSize.x / 2;
                        const int centerY = markerCenterY - yw->_screenSize.y / 2;

                        SDL_Color markerColor = yw_GetFactionSelectionColor(yw);
                        markerColor.a = worldUiOpacity;
                        SDL_Color shadowColor = yw_GetNeutralSelectionShadowColor();
                        shadowColor.a = worldUiOpacity;

                        const int selectionHalfArm =
                            yw_GetWorldSelectionXHalfArm(yw, bact);
                        yw_DrawWorldSelectionX(centerX + kWorldSelectionXShadowOffset,
                                               centerY + kWorldSelectionXShadowOffset,
                                               selectionHalfArm, shadowColor);
                        yw_DrawWorldSelectionX(centerX, centerY,
                                               selectionHalfArm, markerColor);
                    }
                }
                return;
            }

            if ( v12 )
            {
                float a4 = v34 - 0.08;
                // Keep the vanilla arrow centered on the projected unit.
                const float arrowX = a3a;
                // Squad leaders (their parent is the player's Host Station) and
                // Host Stations keep the larger vanilla arrow treatment.
                const bool isBossMarker = yw_IsWorldBossMarkerUnit(yw, bact);

                if ( isBossMarker )
                {
                    // Large commander arrow plus its smaller inner pass.
                    yw_RenderVector2D(yw, v12, arrowX, a4, 1.0, 0.0, 0.0, 1.0, 0.0125, 0.0165, v11, nullptr, nullptr, true);
                    yw_RenderVector2D(yw, v12, arrowX, a4, 1.0, 0.0, 0.0, 1.0, 0.005, 0.00666, v11, nullptr, nullptr, true);
                }
                else
                {
                    yw_RenderVector2D(yw, v12, arrowX, a4, 1.0, 0.0, 0.0, 1.0, 0.0075, 0.01, v11, nullptr, nullptr, true);
                }
            }
        }
    }
}

void yw_RenderCursorOverUnit(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact)
{
    if ( !bact )
        return;

    yw_RenderCursorOverUnitWithOpacity(yw, bact, bact->_position, 255);
}

void yw_RenderHUDRadare(NC_STACK_ypaworld *yw)
{
    float v12 = robo_map.field_1D8;
    float v15 = robo_map.field_1DC;
    float v14 = robo_map.field_1E0;
    float v13 = robo_map.field_1E4;
    int v7 = robo_map.field_1EC;
    int32_t v8 = robo_map.MapViewMask;
    int v9 = robo_map.field_1EE;
    const float savedLeft = robo_map.field_254;
    const float savedRight = robo_map.field_25C;
    const float savedTop = robo_map.field_258;
    const float savedBottom = robo_map.field_260;

    // Spectator Mode: compact radar window in the bottom-left corner. Edges are
    // fractions of the half screen from its centre (-1 = left/top edge,
    // +1 = right/bottom edge): about 31% of the width and 26% of the height,
    // ending just before the map button of the bottom toolbar. The covered
    // world area is unchanged.
    if ( yw->IsSpectatorControlled() )
    {
        robo_map.field_254 = -0.995f;
        robo_map.field_25C = -0.38f;
        robo_map.field_258 = 0.46f;
        robo_map.field_260 = 0.98f;
    }

    robo_map.field_1EC = 1;
    robo_map.MapViewMask = -1;
    robo_map.field_1E8 |= 0x100;
    robo_map.field_1EE = 3;
    robo_map.field_1D8 = yw->_viewerBact->_position.x;
    robo_map.field_1DC = yw->_viewerBact->_position.z;
    robo_map.field_1E0 = 4800.0 / ((float)(yw->_screenSize.x / 2) * (robo_map.field_25C - robo_map.field_254));
    robo_map.field_1E4 = 4800.0 / ((float)(yw->_screenSize.y / 2) * (robo_map.field_260 - robo_map.field_258));

    float v19 = yw->_viewerRotation.m20;
    float v17 = yw->_viewerRotation.m22;

    float v18, v20;

    float v16 = sqrt( POW2(v17) + POW2(v19));
    if ( v16 <= 0.0 )
    {
        v18 = 1.0;
        v20 = 0.0;
    }
    else
    {
        v20 = v19 / v16;
        v18 = v17 / v16;
    }
    robo_map.field_264 = v18;

    flt_5164F4 = -v20;
    flt_516504 = v20;
    flt_51650C = v18;

    sb_0x4d7c08__sub0__sub4__sub2__sub0(yw);

    // The radar clips its contents; restore the world markers' drawing area.
    if ( yw->IsSpectatorControlled() )
        yw_ResetVirtualUiClipToFullScreen(yw);

    robo_map.field_1EC = v7;
    robo_map.field_1EE = v9;
    robo_map.field_1D8 = v12;
    robo_map.MapViewMask = v8;
    robo_map.field_1DC = v15;
    robo_map.field_1E0 = v14;
    robo_map.field_1E8 &= 0xFFFFFEFF;
    robo_map.field_1E4 = v13;
    robo_map.field_254 = savedLeft;
    robo_map.field_25C = savedRight;
    robo_map.field_258 = savedTop;
    robo_map.field_260 = savedBottom;
}
