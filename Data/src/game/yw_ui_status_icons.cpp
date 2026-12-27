// Unit status icons (regen, drain, damage, radar...) with their blink logic,
// and the procedural HP/shield bars drawn above units and in the cockpit.
#include <cinttypes>
#include <cstring>
#include <cmath>
#include <iterator>
#include <array>
#include <algorithm>
#include <map>
#include <sstream>
#include <vector>
#include "common/env.h"
#include "common/glyph_key.h"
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
#include "system/inivals.h"
#include "game/yw_game_ui_internal.h"

namespace
{
constexpr const char *PlayerControlIcon = "Graphics/StatusIcons/OpenNeoUA/player_control.svg";
// Icon bitmaps and resolved icon paths, cached by configured path.
std::map<std::string, StatusIconCacheEntry> g_statusIconCache;
std::map<std::string, std::string> g_statusIconConfiguredPathCache;
// Per-unit blink state of the icons, pruned against the current world.
std::map<const NC_STACK_ypabact *, StatusIconBlinkState> g_statusIconBlinkStates;
NC_STACK_ypaworld *g_statusIconBlinkWorld = nullptr;
int32_t g_statusIconBlinkLastGameTime = 0;
uint32_t g_statusIconBlinkLastPrune = 0;
}

uint8_t yw_GetConfiguredUiOpacity(Common::Ini::Key &key, int fallback)
{
    return (uint8_t)System::IniConf::GetUiOpacity(key, fallback);
}

uint8_t yw_GetMapOpacity()
{
    return yw_GetConfiguredUiOpacity(System::IniConf::UiMapOpacity,
                                     System::IniConf::UiMapDefaultOpacity);
}

bool StatusIconResourceExists(const std::string &path)
{
    if ( path.empty() )
        return false;

    std::string oldRsrc = Common::Env.SetPrefix("rsrc", "data:");
    const bool exists = uaFileExist("rsrc:" + path);
    Common::Env.SetPrefix("rsrc", oldRsrc);
    return exists;
}

const std::string &StatusIconConfiguredPath(Common::Ini::Key &key)
{
    const std::string configuredValue = key.WasSet ? StrTrim(key.Get<std::string>()) : std::string();
    const std::string cacheKey = key.Name + "|" + (key.WasSet ? configuredValue : std::string("<unset>"));
    auto cached = g_statusIconConfiguredPathCache.find(cacheKey);
    if ( cached != g_statusIconConfiguredPathCache.end() )
        return cached->second;

    std::string resolved;

    // Status icons are opt-in through OpenNeoUA.ini / Nucleus.ini. Missing, empty or
    // invalid paths disable only this icon category without affecting gameplay.
    if ( key.WasSet && !configuredValue.empty() && StatusIconResourceExists(configuredValue) )
        resolved = configuredValue;

    return g_statusIconConfiguredPathCache.emplace(cacheKey, resolved).first->second;
}

const std::string &StatusIconRegenPath()
{
    return StatusIconConfiguredPath(System::IniConf::UiStatusIconRegen);
}

const std::string &StatusIconDrainPath()
{
    return StatusIconConfiguredPath(System::IniConf::UiStatusIconDrain);
}

const std::string &StatusIconDamagedPath()
{
    return StatusIconConfiguredPath(System::IniConf::UiStatusIconDamaged);
}

const std::string &StatusIconSprintPath()
{
    return StatusIconConfiguredPath(System::IniConf::UiStatusIconSprint);
}

const std::string &StatusIconHandbrakePath()
{
    return StatusIconConfiguredPath(System::IniConf::UiStatusIconHandbrake);
}

// File-name prefix of an owner's UI artwork (Graphics/<folder>/<name>_<icon>).
const char *yw_OwnerAssetName(int owner)
{
    static const char *const names[8] = {
        "neutral", "resistance", "sulgogar", "mykonian", "taerkasten", "blacksect", "ghor", "drones"
    };
    return owner >= 0 && owner <= 7 ? names[owner] : names[0];
}

int yw_GetUiOwner(const NC_STACK_ypaworld *yw)
{
    if ( yw && yw->_userRobo && yw->_userRobo->_owner >= 1 &&
         yw->_userRobo->_owner <= 6 )
        return yw->_userRobo->_owner;

    return World::OWNER_RESIST;
}

const std::string &StatusIconPlasmaPath(const NC_STACK_ypaworld *yw)
{
    const int owner = yw_GetUiOwner(yw);
    const std::string cacheKey = "plasma:" + std::to_string(owner);
    auto cached = g_statusIconConfiguredPathCache.find(cacheKey);
    if ( cached != g_statusIconConfiguredPathCache.end() )
        return cached->second;

    std::string path = std::string("Graphics/Plasma/") + yw_OwnerAssetName(owner) + "_plasma.png";
    std::string resolved;
    if ( StatusIconResourceExists(path) )
        resolved = path;

    return g_statusIconConfiguredPathCache.emplace(cacheKey, resolved).first->second;
}

bool StatusIconIsNonRoboGun(NC_STACK_ypabact *bact)
{
    if ( !bact || bact->_bact_type != BACT_TYPES_GUN )
        return false;

    NC_STACK_ypagun *gun = static_cast<NC_STACK_ypagun *>(bact);
    return !gun->IsRoboGun();
}

NC_STACK_ypabact *StatusIconGetRoboGunHostStation(NC_STACK_ypabact *bact)
{
    if ( !bact || bact->_bact_type != BACT_TYPES_GUN ||
         bact->_isUnitGunChild || StatusIconIsNonRoboGun(bact) )
        return nullptr;

    NC_STACK_ypabact *host = bact->_host_station;
    if ( !host || host == bact || host->_bact_type != BACT_TYPES_ROBO ||
         host->getBACT_pWorld() != bact->getBACT_pWorld() )
        return nullptr;

    return host;
}

bool StatusIconCanUseVehicleCapabilityUnit(NC_STACK_ypabact *bact)
{
    return bact &&
           bact->_owner != World::OWNER_0 &&
           bact->_bact_type != BACT_TYPES_MISSLE &&
           bact->_bact_type != BACT_TYPES_ROBO &&
           bact->_bact_type != BACT_TYPES_GUN &&
           bact->_status != BACT_STATUS_DEAD &&
           bact->_status != BACT_STATUS_CREATE &&
           bact->_status != BACT_STATUS_BEAM &&
           !(bact->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2 | BACT_STFLAG_NORENDER));
}

bool StatusIconAdd(StatusIconList &icons, int &count, const std::string &path)
{
    if ( path.empty() )
        return false;

    for (int i = 0; i < count; i++)
    {
        if ( !StriCmp(icons[i], path) )
            return false;
    }

    if ( count >= STATUS_ICON_MAX_COUNT )
        return false;

    icons[count++] = path;
    return true;
}

bool StatusIconListContains(const StatusIconList &icons, int count, const std::string &path)
{
    for (int i = 0; i < count; i++)
    {
        if ( !StriCmp(icons[i], path) )
            return true;
    }

    return false;
}

int StatusIconFindBlinkEntry(const std::vector<StatusIconBlinkEntry> &entries, const std::string &path)
{
    for (size_t i = 0; i < entries.size(); i++)
    {
        if ( !StriCmp(entries[i].path, path) )
            return (int)i;
    }

    return -1;
}

int StatusIconGetBlinkCount()
{
    int count = System::IniConf::UiStatusIconBlinkCount.Get<int32_t>();

    if ( count < 0 )
        return 0;
    if ( count > STATUS_ICON_BLINK_MAX_COUNT )
        return STATUS_ICON_BLINK_MAX_COUNT;

    return count;
}

void StatusIconPrepareBlinkStates(NC_STACK_ypaworld *yw, uint32_t now)
{
    if ( g_statusIconBlinkWorld != yw || yw->_timeStamp < g_statusIconBlinkLastGameTime )
    {
        g_statusIconBlinkStates.clear();
        g_statusIconBlinkWorld = yw;
        g_statusIconBlinkLastGameTime = yw->_timeStamp;
        g_statusIconBlinkLastPrune = now;
        return;
    }

    g_statusIconBlinkLastGameTime = yw->_timeStamp;

    if ( (uint32_t)(now - g_statusIconBlinkLastPrune) < STATUS_ICON_BLINK_PRUNE_INTERVAL_MS )
        return;

    for (auto it = g_statusIconBlinkStates.begin(); it != g_statusIconBlinkStates.end(); )
    {
        const StatusIconBlinkState &state = it->second;
        if ( state.world != yw ||
             (uint32_t)(now - state.lastTouched) > STATUS_ICON_BLINK_STATE_TTL_MS )
            it = g_statusIconBlinkStates.erase(it);
        else
            ++it;
    }

    g_statusIconBlinkLastPrune = now;
}

bool StatusIconBlinkTransitionComplete(const StatusIconBlinkEntry &entry, int blinkCount, uint32_t now)
{
    if ( entry.mode == STATUS_ICON_BLINK_STEADY )
        return false;

    const uint32_t totalDuration = (uint32_t)blinkCount * STATUS_ICON_BLINK_PHASE_MS * 2U;
    return (uint32_t)(now - entry.transitionStart) >= totalDuration;
}

bool StatusIconBlinkPhaseVisible(const StatusIconBlinkEntry &entry, uint32_t now)
{
    if ( entry.mode == STATUS_ICON_BLINK_STEADY )
        return true;

    const uint32_t elapsed = (uint32_t)(now - entry.transitionStart);
    return ((elapsed / STATUS_ICON_BLINK_PHASE_MS) & 1U) == 0U;
}

// `stacks` become a small number on the status icon: Debuff layers (profiles with stacks)
// and the stacks left on Buffs (Buffs sharing one icon add theirs up). Every other icon
// stays as it was.
static void StatusIconApplyBadges(const NC_STACK_ypabact *bact, StatusIconBlinkRenderList &icons, int count)
{
    for (const TActiveDebuffState &debuff : bact->_debuff_list)
    {
        if ( debuff.stack_max <= 0 )
            continue;

        for (int i = 0; i < count; i++)
        {
            if ( !StriCmp(icons[i].path, debuff.icon) )
                icons[i].badge = debuff.stack_count;
        }
    }

    for (int i = 0; i < count; i++)
    {
        int stacks = 0;
        bool hasStacks = false;
        for (const TActiveBuffState &buff : bact->_buff_list)
        {
            if ( buff.deflect_max <= 0 || StriCmp(icons[i].path, buff.config.icon) )
                continue;
            hasStacks = true;
            stacks += buff.config.deflect_charges;
        }
        if ( hasStacks )
            icons[i].badge = stacks;
    }
}

static StatusIconBlinkState &StatusIconTouchBlinkState(NC_STACK_ypaworld *world,
                                                        NC_STACK_ypabact *unit, uint32_t now)
{
    StatusIconBlinkState &state = g_statusIconBlinkStates[unit];
    if ( state.world != world || state.gid != unit->_gid )
    {
        state = StatusIconBlinkState();
        state.world = world;
        state.gid = unit->_gid;
    }
    state.lastTouched = now;
    return state;
}

static void StatusIconUpdateBlinkEntries(std::vector<StatusIconBlinkEntry> &entries,
                                         const StatusIconList &desiredIcons, int desiredCount,
                                         int blinkCount, uint32_t now)
{
    for (StatusIconBlinkEntry &entry : entries)
        entry.desired = false;

    for (int i = 0; i < desiredCount; i++)
    {
        int entryIndex = StatusIconFindBlinkEntry(entries, desiredIcons[i]);
        if ( entryIndex < 0 )
        {
            if ( entries.size() >= (size_t)STATUS_ICON_MAX_COUNT )
            {
                for (auto it = entries.begin(); it != entries.end(); ++it)
                {
                    if ( !StatusIconListContains(desiredIcons, desiredCount, it->path) )
                    {
                        entries.erase(it);
                        break;
                    }
                }
            }

            if ( entries.size() < (size_t)STATUS_ICON_MAX_COUNT )
            {
                StatusIconBlinkEntry entry;
                entry.path = desiredIcons[i];
                entry.mode = STATUS_ICON_BLINK_IN;
                entry.transitionStart = now;
                entry.desired = true;
                entries.push_back(std::move(entry));
                entryIndex = (int)entries.size() - 1;
            }
        }

        if ( entryIndex >= 0 )
        {
            StatusIconBlinkEntry &entry = entries[entryIndex];
            entry.desired = true;

            if ( entry.mode == STATUS_ICON_BLINK_OUT )
            {
                entry.mode = STATUS_ICON_BLINK_IN;
                entry.transitionStart = now;
            }
        }
    }

    for (StatusIconBlinkEntry &entry : entries)
    {
        if ( !entry.desired && entry.mode != STATUS_ICON_BLINK_OUT )
        {
            entry.mode = STATUS_ICON_BLINK_OUT;
            entry.transitionStart = now;
        }

        if ( entry.mode == STATUS_ICON_BLINK_IN &&
             StatusIconBlinkTransitionComplete(entry, blinkCount, now) )
            entry.mode = STATUS_ICON_BLINK_STEADY;
    }

    std::erase_if(entries, [blinkCount, now](const StatusIconBlinkEntry &entry) {
        return entry.mode == STATUS_ICON_BLINK_OUT &&
               StatusIconBlinkTransitionComplete(entry, blinkCount, now);
    });
}

// Dynamic energy flow: while Regen/Drain stays on, its icon keeps blinking and the
// pace tells the strength. blink_count = 0 keeps every icon fixed.
static bool StatusIconEnergyFlowVisible(const NC_STACK_ypabact *unit, const std::string &path,
                                        uint32_t now, bool visible)
{
    const uint32_t phase = EnergyFlow::BlinkPhaseMs((EnergyFlow::Level)unit->_energy_visual_level);
    if ( !phase || StatusIconGetBlinkCount() <= 0 ||
         (StriCmp(path, StatusIconRegenPath()) && StriCmp(path, StatusIconDrainPath())) )
        return visible;

    return ((now / phase) & 1U) == 0U;
}

static int StatusIconRenderEntries(const NC_STACK_ypabact *unit,
                                   const std::vector<StatusIconBlinkEntry> *entries,
                                   const StatusIconList &desiredIcons, int desiredCount,
                                   uint32_t now, StatusIconBlinkRenderList &renderIcons)
{
    int renderCount = 0;
    for (int i = 0; i < desiredCount; i++)
    {
        const int index = entries ? StatusIconFindBlinkEntry(*entries, desiredIcons[i]) : -1;
        const bool visible = index < 0 || StatusIconBlinkPhaseVisible((*entries)[index], now);
        renderIcons[renderCount++] = {desiredIcons[i],
                                      StatusIconEnergyFlowVisible(unit, desiredIcons[i], now, visible), 0};
    }

    if ( entries )
    {
        for (const StatusIconBlinkEntry &entry : *entries)
        {
            if ( renderCount >= STATUS_ICON_MAX_COUNT )
                break;
            if ( entry.mode == STATUS_ICON_BLINK_OUT &&
                 !StatusIconListContains(desiredIcons, desiredCount, entry.path) )
                renderIcons[renderCount++] = {entry.path, StatusIconBlinkPhaseVisible(entry, now), 0};
        }
    }
    StatusIconApplyBadges(unit, renderIcons, renderCount);
    return renderCount;
}

int StatusIconBuildRenderList(const NC_STACK_ypabact &unit, const StatusIconList &desiredIcons,
                                   int desiredCount, uint32_t now, StatusIconBlinkRenderList &renderIcons)
{
    const auto it = g_statusIconBlinkStates.find(&unit);
    const auto *entries = StatusIconGetBlinkCount() > 0 && it != g_statusIconBlinkStates.end() &&
                          it->second.gid == unit._gid ? &it->second.entries : nullptr;
    return StatusIconRenderEntries(&unit, entries, desiredIcons, desiredCount, now, renderIcons);
}

uint8_t ApplyWireframeTintComponent(uint8_t value, float tint)
{
    float scaled = (float)value * tint;

    if ( scaled < 0.0f )
        scaled = 0.0f;
    else if ( scaled > 255.0f )
        scaled = 255.0f;

    return (uint8_t)(scaled + 0.5f);
}

SDL_Color ApplyWireframeTint(SDL_Color color, const World::TVisualTint *tint)
{
    if ( !tint || tint->IsNeutral() )
        return color;

    if ( tint->ColorizesRGB() )
    {
        const uint8_t intensity = std::max(color.r, std::max(color.g, color.b));
        color.r = ApplyWireframeTintComponent(intensity, tint->r);
        color.g = ApplyWireframeTintComponent(intensity, tint->g);
        color.b = ApplyWireframeTintComponent(intensity, tint->b);
    }

    color.a = ApplyWireframeTintComponent(color.a, tint->a);
    return color;
}

int ResolveUnitDisplayVehicleProtoId(NC_STACK_ypaworld *yw, const NC_STACK_ypabact *bact)
{
    if ( !yw || !bact )
        return -1;

    const int protoId = bact->GetRuntimeVehicleID();
    return yw->FindVhclProto(protoId) ? protoId : -1;
}

bool StatusIconIsSvgPath(const std::string &path)
{
    const size_t extPos = path.find_last_of('.');
    if ( extPos == std::string::npos || extPos + 1 >= path.size() )
        return false;

    return !StriCmp(path.substr(extPos + 1), "svg");
}

NC_STACK_bitmap *StatusIconLoad(const std::string &path, int width, int height)
{
    const bool sizedSvg = StatusIconIsSvgPath(path) &&
                          width >= 0 && height >= 0 &&
                          (width > 0 || height > 0);

    std::string cacheKey = path;
    if ( sizedSvg )
    {
        cacheKey += "|svg@";
        cacheKey += std::to_string(width);
        cacheKey += 'x';
        cacheKey += std::to_string(height);
    }

    auto it = g_statusIconCache.find(cacheKey);
    if ( it != g_statusIconCache.end() )
        return it->second.bitmap;

    // OpenNeoUA UI assets live below Data and must not inherit the temporary
    // rsrc prefix of the currently loaded SET. Use the same shared resolver
    // already used by StatusIconResourceExists(), then restore the caller's
    // resource context immediately after loading.
    std::string oldRsrc = Common::Env.SetPrefix("rsrc", "data:");

    IDVList attrs;
    attrs.Add(NC_STACK_rsrc::RSRC_ATT_NAME, path);
    attrs.Add(NC_STACK_bitmap::BMD_ATT_CONVCOLOR, (int32_t)1);

    if ( sizedSvg )
    {
        attrs.Add(NC_STACK_bitmap::BMD_ATT_WIDTH, (int32_t)width);
        attrs.Add(NC_STACK_bitmap::BMD_ATT_HEIGHT, (int32_t)height);

        // NC_STACK_rsrc shares resources by path only. Sized SVG variants must
        // remain private here; the UI cache above provides path+size reuse.
        attrs.Add(NC_STACK_rsrc::RSRC_ATT_TRYSHARED, (int32_t)0);
    }

    StatusIconCacheEntry entry;
    entry.bitmap = Utils::ProxyLoadImage(attrs);

    Common::Env.SetPrefix("rsrc", oldRsrc);

    auto inserted = g_statusIconCache.emplace(cacheKey, entry);
    return inserted.first->second.bitmap;
}

void StatusIconRenderBitmap(NC_STACK_ypaworld *yw, NC_STACK_bitmap *bitmap, int left, int top, int size, uint8_t opacity)
{
    (void)yw;
    if ( !bitmap || !bitmap->GetBitmap() || size <= 0 )
        return;

    ResBitmap *pbitm = bitmap->GetBitmap();
    // Draw directly in pixel coordinates so scrolling maps never accumulate NDC float truncation jitter.
    GFX::Engine.BlitPixelRect(pbitm,
                              Common::Rect(0, 0, pbitm->width, pbitm->height),
                              Common::Rect(left, top, left + size, top + size),
                              opacity);
}

SDL_Color yw_GetUiOwnerTintColor(NC_STACK_ypaworld *yw, int owner)
{
    SDL_Color tint = {255, 255, 255, 255};
    if ( yw && owner > World::OWNER_0 )
        tint = yw->GetColor(owner);

    tint.a = 255;
    return tint;
}

void StatusIconRenderBitmapTinted(NC_STACK_ypaworld *yw, NC_STACK_bitmap *bitmap,
                                  int left, int top, int size,
                                  const SDL_Color *tint,
                                  uint8_t opacity)
{
    if ( !bitmap || !bitmap->GetBitmap() )
        return;

    if ( !tint || !bitmap->GetBitmap()->swTex )
    {
        StatusIconRenderBitmap(yw, bitmap, left, top, size, opacity);
        return;
    }

    SDL_Surface *surface = bitmap->GetBitmap()->swTex;
    Uint8 oldR = 255, oldG = 255, oldB = 255;
    SDL_BlendMode oldBlendMode = SDL_BLENDMODE_NONE;
    SDL_GetSurfaceColorMod(surface, &oldR, &oldG, &oldB);
    SDL_GetSurfaceBlendMode(surface, &oldBlendMode);
    SDL_SetSurfaceColorMod(surface, tint->r, tint->g, tint->b);
    SDL_SetSurfaceBlendMode(surface, SDL_BLENDMODE_BLEND);

    StatusIconRenderBitmap(yw, bitmap, left, top, size, opacity);

    SDL_SetSurfaceColorMod(surface, oldR, oldG, oldB);
    SDL_SetSurfaceBlendMode(surface, oldBlendMode);
}

YwLoadedUiBitmap yw_LoadNeutralOwnerTintSvg(const std::string &path,
                                                    int width,
                                                    int height)
{
    YwLoadedUiBitmap loaded;
    if ( path.empty() || !StatusIconResourceExists(path) )
        return loaded;

    loaded.bitmap = StatusIconLoad(path, width, height);
    if ( loaded.bitmap && loaded.bitmap->GetBitmap() )
        loaded.ownerTint = true;
    else
        loaded.bitmap = nullptr;

    return loaded;
}

// Each live mounted module (unit_gun_*) shows its own type_icon on the carrier when
// that type_icon is an image file. Glyph type_icons have no file and show nothing here.
void StatusIconCollectMountedUnitGunIcons(NC_STACK_ypaworld *yw, const std::vector<World::TRoboGun> &guns, StatusIconList &icons, int &iconCount)
{
    if ( !yw )
        return;

    for (const World::TRoboGun &gun : guns)
    {
        // A module's icon lives only as long as the module: Die() clears gun_obj.
        if ( gun.robo_gun_type <= 0 || !gun.gun_obj ||
             (gun.gun_obj->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2)) ||
             gun.gun_obj->_status == BACT_STATUS_DEAD )
            continue;

        const int protoId = ResolveUnitDisplayVehicleProtoId(yw, gun.gun_obj);
        if ( protoId < 0 )
            continue;

        const std::string &path = GlyphKey::IconPath(yw->_vhclProtos[protoId].type_icon);
        if ( StatusIconResourceExists(path) )
            StatusIconAdd(icons, iconCount, path);
    }
}

int StatusIconCollect(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact, World::TVhclProto *vhcl, StatusIconList &icons)
{
    if ( !bact || !vhcl )
        return 0;

    int iconCount = 0;

    for ( const auto &debuff : bact->_debuff_list )
        StatusIconAdd(icons, iconCount, debuff.icon);

    if ( bact->_damaged_fx_active )
        StatusIconAdd(icons, iconCount, StatusIconDamagedPath());

    for ( const auto &buff : bact->_buff_list )
    {
        if ( bact->IsBuffEntryActive(buff) )
            StatusIconAdd(icons, iconCount, buff.config.icon);
    }

    StatusIconAdd(icons, iconCount, bact->GetProgressiveWeaponOverheatIcon());

    // Tank Sprint may still be finishing its force/pitch ramp-down after the
    // vehicle has already come to a complete stop. At that point the gameplay
    // state remains untouched, but the Sprint icon is no longer desired, so
    // the shared Status Icon system starts its normal blink-out transition.
    const bool stoppedTankSprint = bact->_bact_type == BACT_TYPES_TANK &&
                                   fabs(bact->_fly_dir_length) <= 0.001f;
    if ( yw && yw->IsPlayerSprintActiveFor(bact) && !stoppedTankSprint )
        StatusIconAdd(icons, iconCount, StatusIconSprintPath());

    // The handbrake is a local player input state, not a permanent vehicle
    // capability. Show its icon only while the current player-controlled unit
    // is in a live control state and the explicit handbrake input is held.
    const bool localPlayerHandbrakeActive = yw &&
                                            bact == yw->_userUnit &&
                                            (bact->_oflags & BACT_OFLAG_USERINPT) &&
                                            (bact->_status == BACT_STATUS_NORMAL ||
                                             bact->_status == BACT_STATUS_IDLE) &&
                                            bact->_handbrakeHeld;
    if ( localPlayerHandbrakeActive )
        StatusIconAdd(icons, iconCount, StatusIconHandbrakePath());

    if ( StatusIconCanUseVehicleCapabilityUnit(bact) )
        StatusIconCollectMountedUnitGunIcons(yw, bact->_unitGuns, icons, iconCount);

    // Regen/Drain icons and global unit FX consume the same world-side state.
    // Icon assets, blink phase and HUD visibility do not participate in the
    // decision, so disabling a PNG never disables the gameplay-linked FX.
    const uint8_t energyState = yw ? yw->GetUnitEnergyVisualState(bact) : (uint8_t)UNIT_ENERGY_VISUAL_NONE;
    if ( energyState & UNIT_ENERGY_VISUAL_REGEN )
        StatusIconAdd(icons, iconCount, StatusIconRegenPath());
    if ( energyState & UNIT_ENERGY_VISUAL_DRAIN )
        StatusIconAdd(icons, iconCount, StatusIconDrainPath());

    return iconCount;
}

// Update the world timeline independently of the unit under the pointer.
static void StatusIconSyncWorldEntries(NC_STACK_ypaworld *world, const World::RefBactList &units,
                                       int blinkCount, uint32_t now)
{
    for ( NC_STACK_ypabact *unit : units )
    {
        if ( unit->_bact_type == BACT_TYPES_MISSLE )
            continue;

        if ( unit->_status != BACT_STATUS_DEAD && unit->_owner != World::OWNER_0 )
        {
            StatusIconList desiredIcons;
            auto *proto = world->FindVhclProto(unit->GetRuntimeVehicleID());
            const int count = StatusIconCollect(world, unit, proto, desiredIcons);
            const auto it = g_statusIconBlinkStates.find(unit);
            const bool tracked = it != g_statusIconBlinkStates.end() && !it->second.entries.empty();
            if ( tracked || count > 0 )
            {
                auto &state = StatusIconTouchBlinkState(world, unit, now);
                StatusIconUpdateBlinkEntries(state.entries, desiredIcons, count, blinkCount, now);
                if ( state.entries.empty() )
                    g_statusIconBlinkStates.erase(unit);
            }
        }

        if ( !unit->_kidList.empty() )
            StatusIconSyncWorldEntries(world, unit->_kidList, blinkCount, now);
    }
}

void yw_UpdateWorldStatusIconBlinks(NC_STACK_ypaworld *world)
{
    const uint32_t now = world->_timeStamp;
    StatusIconPrepareBlinkStates(world, now);
    const int blinkCount = StatusIconGetBlinkCount();
    if ( blinkCount > 0 )
        StatusIconSyncWorldEntries(world, world->_unitsList, blinkCount, now);
}

// 3x5 digits, one row per 3 bits (bit 2 = left pixel). Drawn with solid rects so the
// number needs no font stream.
static const uint8_t g_statusIconBadgeDigits[10][5] = {
    {7, 5, 5, 5, 7}, {2, 6, 2, 2, 7}, {7, 1, 7, 4, 7}, {7, 1, 7, 1, 7}, {5, 5, 7, 1, 1},
    {7, 4, 7, 1, 7}, {7, 4, 7, 5, 7}, {7, 1, 1, 1, 1}, {7, 5, 7, 5, 7}, {7, 5, 7, 1, 7}
};

// Number in the bottom-right corner of an icon, dark outline first so it reads on any art.
static void StatusIconRenderBadge(int left, int top, int size, int value, uint8_t opacity)
{
    value = std::max(1, std::min(value, 99));

    int digits[2];
    int count = 0;
    if ( value >= 10 )
        digits[count++] = value / 10;
    digits[count++] = value % 10;

    // Each digit pixel is 1 px on the 16 px icon (3x5 digit): small enough to leave the icon visible;
    // the outline is a single real pixel (a wider one would fill the gaps and blur the digit).
    const int unit = std::max(1, size / 16);
    const int width = count * 3 * unit + (count - 1) * unit;
    const int x0 = left + size - width;
    const int y0 = top + size - 5 * unit;
    const float alpha = opacity / 255.0f;
    const GFX::TColorF shadow(0.0f, 0.0f, 0.0f, alpha);
    const GFX::TColorF fill(1.0f, 1.0f, 0.6f, alpha);

    for (int pass = 0; pass < 2; pass++)
    {
        for (int d = 0; d < count; d++)
        {
            for (int row = 0; row < 5; row++)
            {
                for (int col = 0; col < 3; col++)
                {
                    if ( !(g_statusIconBadgeDigits[digits[d]][row] & (4 >> col)) )
                        continue;

                    const float px = (float)(x0 + (d * 4 + col) * unit);
                    const float py = (float)(y0 + row * unit);
                    if ( pass == 0 )
                        GFX::Engine.DrawVirtualUISolidRect(px - 1, py - 1, px + unit + 1, py + unit + 1, shadow);
                    else
                        GFX::Engine.DrawVirtualUISolidRect(px, py, px + unit, py + unit, fill);
                }
            }
        }
    }
}

// A slot is `size` wide for square icons; wider type_icons (20x16 unit icons) keep
// their native width, so they are blitted 1:1 instead of being resampled into a square.
static int StatusIconSlotWidth(const std::string &path, int size)
{
    NC_STACK_bitmap *bitmap = StatusIconLoad(path, 0, size);
    if ( bitmap && bitmap->GetBitmap() )
    {
        ResBitmap *pbitm = bitmap->GetBitmap();
        if ( pbitm->height == size && pbitm->width > size )
            return pbitm->width;
    }
    return size;
}

int StatusIconBlinkListWidth(const StatusIconBlinkRenderList &icons, int iconCount, int size)
{
    int width = 0;
    for (int i = 0; i < iconCount; i++)
        width += StatusIconSlotWidth(icons[i].path, size) + (i > 0 ? STATUS_ICON_SPACING : 0);
    return width;
}

void StatusIconRenderBlinkList(NC_STACK_ypaworld *yw, const StatusIconBlinkRenderList &icons,
                               int iconCount, int left, int top, int size,
                               uint8_t opacity)
{
    (void)yw;
    for (int i = 0; i < iconCount; i++)
    {
        const int slotW = StatusIconSlotWidth(icons[i].path, size);
        if ( icons[i].visible )
        {
            NC_STACK_bitmap *bitmap = StatusIconLoad(icons[i].path, 0, size);
            if ( bitmap && bitmap->GetBitmap() )
            {
                ResBitmap *pbitm = bitmap->GetBitmap();
                int w, h;
                if ( pbitm->height == size && pbitm->width <= slotW )
                {
                    // Native pixels: no resampling.
                    w = pbitm->width;
                    h = pbitm->height;
                }
                else
                {
                    const int maxSide = std::max<int>(1, std::max(pbitm->width, pbitm->height));
                    w = std::max(1, (int)pbitm->width * size / maxSide);
                    h = std::max(1, (int)pbitm->height * size / maxSide);
                }
                const int x = left + (slotW - w) / 2;
                const int y = top + (size - h) / 2;
                GFX::Engine.BlitPixelRect(pbitm,
                                          Common::Rect(0, 0, pbitm->width, pbitm->height),
                                          Common::Rect(x, y, x + w, y + h),
                                          opacity);
                if ( icons[i].badge > 0 )
                    StatusIconRenderBadge(left + slotW - size, top, size, icons[i].badge, opacity);
            }
        }

        left += slotW + STATUS_ICON_SPACING;
    }
}

void StatusIconRenderWorld(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact, World::TVhclProto *vhcl, int barLeft, int barTop, int barWidth, int barHeight, uint8_t opacity, int bottomReserve, int *markerCenterX)
{
    if ( !bact )
        return;
    if ( markerCenterX )
        *markerCenterX = barLeft + barWidth / 2 - yw->_screenSize.x / 2;

    // A Host Station and its integrated Guns are one gameplay entity for
    // status presentation. Keep the Gun's normal world HP UI, but do not draw
    // a second Buff/Debuff/status row above it. Vehicle unit_gun children track
    // their own HP, buffs, debuffs and weapon overheat.
    if ( bact->_bact_type == BACT_TYPES_GUN &&
         !bact->_isUnitGunChild && !StatusIconIsNonRoboGun(bact) )
    {
        return;
    }

    StatusIconList desiredIcons;
    int desiredCount = StatusIconCollect(yw, bact, vhcl, desiredIcons);

    StatusIconBlinkRenderList icons;
    const int iconCount = StatusIconBuildRenderList(*bact, desiredIcons, desiredCount,
                                                         yw->_timeStamp, icons);

    if ( iconCount <= 0 )
        return;

    int iconBlockWidth = StatusIconBlinkListWidth(icons, iconCount, STATUS_ICON_SIZE);
    int left = barLeft + (barWidth - iconBlockWidth) / 2;
    int top = barTop - bottomReserve - STATUS_ICON_SIZE - STATUS_ICON_SPACING;

    if ( left < 4 )
        left = 4;
    if ( left > yw->_screenSize.x - iconBlockWidth - 4 )
        left = yw->_screenSize.x - iconBlockWidth - 4;
    if ( top < 4 )
        top = 4;
    // The screen-edge clamp must not push icons into the bars.
    if ( top + STATUS_ICON_SIZE > barTop - bottomReserve )
        return;

    if ( markerCenterX )
        *markerCenterX = left + iconBlockWidth / 2 - yw->_screenSize.x / 2;

    StatusIconRenderBlinkList(yw, icons, iconCount, left, top, STATUS_ICON_SIZE, opacity);
}

GFX::TColorF yw_ReadStatusBarTint(Common::Ini::Key &key, const GFX::TColorF &fallback)
{
    const std::vector<std::string> parts = Stok::Split(key.Get<std::string>(), "|, \t");
    if ( parts.size() != 4 )
        return fallback;

    int component[4] = {0, 0, 0, 0};
    try
    {
        for (int i = 0; i < 4; i++)
        {
            size_t used = 0;
            component[i] = std::stoi(parts[i], &used, 10);
            if ( used != parts[i].size() || component[i] < 0 || component[i] > 255 )
                return fallback;
        }
    }
    catch (...)
    {
        return fallback;
    }

    return GFX::TColorF(component[0] / 255.0f, component[1] / 255.0f,
                         component[2] / 255.0f, component[3] / 255.0f);
}

const YWProceduralStatusBarConfig &yw_GetProceduralStatusBarConfig()
{
    static const YWProceduralStatusBarConfig config = []()
    {
        YWProceduralStatusBarConfig out;
        out.hpEnabled = System::IniConf::GfxWorldNewHpBarEnable.Get<bool>();
        out.hpFullTint = yw_ReadStatusBarTint(System::IniConf::GfxWorldNewHpBarFullTint, out.hpFullTint);
        out.hpLowTint = yw_ReadStatusBarTint(System::IniConf::GfxWorldNewHpBarLowTint, out.hpLowTint);
        out.hpEmptyTint = yw_ReadStatusBarTint(System::IniConf::GfxWorldNewHpBarEmptyTint, out.hpEmptyTint);
        out.shieldEnabled = System::IniConf::GfxWorldNewShieldBarEnable.Get<bool>();
        out.shieldTint = yw_ReadStatusBarTint(System::IniConf::GfxWorldNewShieldBarTint, out.shieldTint);
        out.cooldownEnabled = System::IniConf::GfxWorldNewCooldownBarEnable.Get<bool>();
        out.cooldownTint = yw_ReadStatusBarTint(System::IniConf::GfxWorldNewCooldownBarTint, out.cooldownTint);
        return out;
    }();
    return config;
}

GFX::TColorF yw_StatusBarTintLerp(const GFX::TColorF &lowTint,
                                           const GFX::TColorF &fullTint,
                                           float ratio, uint8_t opacity)
{
    ratio = std::max(0.0f, std::min(1.0f, ratio));
    const float opacityMul = opacity / 255.0f;
    return GFX::TColorF(lowTint.r + (fullTint.r - lowTint.r) * ratio,
                         lowTint.g + (fullTint.g - lowTint.g) * ratio,
                         lowTint.b + (fullTint.b - lowTint.b) * ratio,
                         (lowTint.a + (fullTint.a - lowTint.a) * ratio) * opacityMul);
}

// Vertical strip painted by the procedural HP bar inside its tile cell: half
// the cell height, vertically centered. Shared by layout code so the bars that
// stack under the HP row always use the same geometry.
void yw_GetProceduralHpStripRect(int top, int cellHeight, int *outTop, int *outHeight)
{
    const int renderHeight = std::max(1, cellHeight / 2);
    if ( outTop )
        *outTop = top + (cellHeight - renderHeight) / 2;
    if ( outHeight )
        *outHeight = renderHeight;
}

bool yw_RenderProceduralHpBar(int left, int top, int squareCount, int value,
                                      int maxValue, int cellWidth, int cellHeight,
                                      uint8_t opacity,
                                      bool hideFilled, bool hideEmpty)
{
    const YWProceduralStatusBarConfig &config = yw_GetProceduralStatusBarConfig();
    if ( !config.hpEnabled || squareCount <= 0 || maxValue <= 0 ||
         cellWidth <= 0 || cellHeight <= 0 )
        return false;

    value = std::max(0, std::min(value, maxValue));
    const float ratio = (float)value / (float)maxValue;

    const GFX::TColorF &fullTint = config.hpFullTint;
    const GFX::TColorF &lowTint = config.hpLowTint;
    const GFX::TColorF &emptyTint = config.hpEmptyTint;
    const GFX::TColorF activeTint = yw_StatusBarTintLerp(lowTint, fullTint, ratio, opacity);
    GFX::TColorF inactiveTint = emptyTint;
    inactiveTint.a *= opacity / 255.0f;

    // Keep the V2 50% vertical thickness, but render the bar as one continuous
    // filled strip instead of reproducing the old MAPMISC segmented glyphs.
    int renderTop = 0;
    int renderHeight = 0;
    yw_GetProceduralHpStripRect(top, cellHeight, &renderTop, &renderHeight);
    const float barLeft = (float)left;
    const float barRight = (float)(left + squareCount * cellWidth);
    const float barBottom = (float)(renderTop + renderHeight);
    const float activeRight = barLeft + (barRight - barLeft) * ratio;

    if ( !hideEmpty )
        GFX::Engine.DrawVirtualUISolidRect(barLeft, (float)renderTop,
                                           barRight, barBottom, inactiveTint);

    if ( !hideFilled && activeRight > barLeft )
        GFX::Engine.DrawVirtualUISolidRect(barLeft, (float)renderTop,
                                           activeRight, barBottom, activeTint);

    return true;
}

// OpenNeoUA custom: world Shield bar (gfx.world_new_shield_bar_enable).
// Deliberately thinner and shorter than the HP bar so it reads as a secondary
// strip, and centered under it. It replaces the classic world Shield row only
// while it is enabled; the cockpit Shield is not affected.
void yw_GetWorldShieldBarRect(int hpLeft, int hpTop, int hpWidth,
                                     int cellHeight, bool proceduralHp,
                                     int *outLeft, int *outTop,
                                     int *outWidth, int *outHeight)
{
    int hpBottom = hpTop + cellHeight;
    if ( proceduralHp )
    {
        int stripTop = 0;
        int stripHeight = 0;
        yw_GetProceduralHpStripRect(hpTop, cellHeight, &stripTop, &stripHeight);
        hpBottom = stripTop + stripHeight;
    }

    const int barWidth = std::max(1, (hpWidth * 3) / 4);
    const int barHeight = std::max(1, cellHeight / 4);

    if ( outLeft )
        *outLeft = hpLeft + (hpWidth - barWidth) / 2;
    if ( outTop )
        *outTop = hpBottom + 1;
    if ( outWidth )
        *outWidth = barWidth;
    if ( outHeight )
        *outHeight = barHeight;
}

// Single tint fill plus a translucent track of the same color, so the missing
// part stays readable without adding a second color parameter.
void yw_RenderProceduralShieldBar(int left, int top, int width, int height,
                                         int value, int maxValue, uint8_t opacity, int fullValue)
{
    const YWProceduralStatusBarConfig &config = yw_GetProceduralStatusBarConfig();
    if ( !config.shieldEnabled || maxValue <= 0 )
        return;

    yw_RenderProceduralProgressBar(left, top, width, height, float(value) / maxValue,
                                   config.shieldTint, opacity, 1.0f);

    // Shield taken away by a Debuff: a red tail between the current and the normal value, at
    // least 1 px wide so even a small malus is visible. Drawn only on the empty track.
    if ( fullValue > value )
    {
        const float scale = (float)width / (float)maxValue;
        const float lostLeft = (float)left + std::max(0, value) * scale;
        const float lostRight = std::max(lostLeft + 1.0f, (float)left + std::min(fullValue, maxValue) * scale);
        const GFX::TColorF lostTint(1.0f, 0.3f, 0.2f, 0.9f * opacity / 255.0f);
        GFX::Engine.DrawVirtualUISolidRect(lostLeft, (float)top, std::min(lostRight, (float)(left + width)),
                                           (float)(top + height), lostTint);
    }
}

void yw_RenderProceduralProgressBar(int left, int top, int width, int height, float ratio,
                                    const GFX::TColorF &tint, uint8_t opacity, float fillAlpha)
{
    if ( width <= 0 || height <= 0 )
        return;

    ratio = std::max(0.0f, std::min(1.0f, ratio));
    const float opacityMul = opacity / 255.0f;

    // Keep the empty track clearly readable without competing with the fill.
    constexpr float trackAlpha = 0.4f;

    GFX::TColorF trackTint = tint;
    trackTint.a *= trackAlpha * opacityMul;
    GFX::TColorF fillTint = tint;
    fillTint.a *= opacityMul * fillAlpha;

    const float barLeft = (float)left;
    const float barRight = (float)(left + width);
    const float barBottom = (float)(top + height);
    const float fillRight = barLeft + (barRight - barLeft) * ratio;

    GFX::Engine.DrawVirtualUISolidRect(barLeft, (float)top, barRight, barBottom, trackTint);

    if ( fillRight > barLeft )
        GFX::Engine.DrawVirtualUISolidRect(barLeft, (float)top, fillRight, barBottom, fillTint);
}

void yw_RenderUnitSquareBar(NC_STACK_ypaworld *yw, CmdStream *cur, int left, int top, int squareCount, int value, int maxValue, uint8_t filledTile, uint8_t emptyTile, uint8_t opacity)
{
    if ( !yw || !cur || squareCount <= 0 || maxValue <= 0 )
        return;

    if ( value < 0 )
        value = 0;
    else if ( value > maxValue )
        value = maxValue;

    const bool isHpBar = filledTile == 2 && emptyTile == 6;
    // The procedural path covers HP only. The world Shield row is left out when
    // the new world HP bar or the new world Shield bar is active (see
    // yw_RenderUnitLifeBar); the personal cockpit Shield remains on the classic
    // MAPMISC squares through sub_4E4F80().
    if ( isHpBar &&
         yw_RenderProceduralHpBar(left, top, squareCount, value, maxValue,
                                   yw->_guiTiles[50]->map[0].w, yw->_guiTiles[50]->h,
                                   opacity) )
    {
        return;
    }

    FontUA::select_tileset(cur, 50);
    FontUA::set_center_xpos(cur, left - (yw->_screenSize.x / 2) );
    FontUA::set_center_ypos(cur, top - (yw->_screenSize.y / 2) );

    int step = maxValue / squareCount;
    if ( step <= 0 )
        step = 1;

    int threshold = step / 2;

    for (int i = 1; i <= squareCount; i++)
    {
        if ( threshold > value )
            FontUA::store_u8(cur, emptyTile);
        else
            FontUA::store_u8(cur, filledTile);

        threshold += step;
    }
}

bool StatusIconCanRenderCockpitUnit(NC_STACK_ypabact *bact)
{
    if ( !bact ||
         bact->_owner == World::OWNER_0 ||
         bact->_vehicleID < 0 ||
         bact->_bact_type == BACT_TYPES_MISSLE ||
         bact->_bact_type == BACT_TYPES_ROBO ||
         bact->_status == BACT_STATUS_DEAD ||
         bact->_status == BACT_STATUS_CREATE ||
         bact->_status == BACT_STATUS_BEAM ||
         (bact->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2 | BACT_STFLAG_NORENDER)) )
        return false;

    if ( bact->_bact_type == BACT_TYPES_GUN )
    {
        if ( StatusIconIsNonRoboGun(bact) || bact->_isUnitGunChild )
            return bact->_energy_max > 0;

        NC_STACK_ypabact *host = StatusIconGetRoboGunHostStation(bact);
        return host && host->_owner != World::OWNER_0 && host->_energy_max > 0 &&
               host->_status != BACT_STATUS_DEAD &&
               host->_status != BACT_STATUS_CREATE &&
               host->_status != BACT_STATUS_BEAM &&
               !(host->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2 | BACT_STFLAG_NORENDER));
    }

    return bact->_energy_max > 0;
}

namespace
{
// Script names use underscores as separators: the info box shows spaces.
std::string StatusText(std::string text)
{
    std::replace(text.begin(), text.end(), '_', ' ');
    return text;
}

std::string StatusDetailRow(const std::string &key, const std::string &value)
{
    return StatusText(key) + " = " + value;
}

std::vector<std::string> StatusDetails(NC_STACK_ypaworld &world, const NC_STACK_ypabact &unit,
                                       const std::string &path)
{
    std::vector<std::string> rows;
    const auto *font = world._guiTiles[15].get();
    const int width = std::min(world._screenSize.x - 8 - 2 * yw_GetGenesisPanelTextInset(&world),
                               std::max(280, world._screenSize.x / 4));
    if ( !font || width <= 0 )
        return rows;

    auto append = [&](const auto &effect, const char *fallback) {
        if ( effect.description.empty() || StriCmp(effect.icon, path) )
            return;
        rows.push_back(effect.name.empty() ? fallback : StatusText(effect.name));
        std::istringstream words(effect.description);
        std::string row;
        for ( std::string word; words >> word; )
        {
            std::string next = row.empty() ? word : row + " " + word;
            if ( !row.empty() && std::max(font->GetWidth(next), GFX::Engine.MeasureScreenTextWidth(next)) > width )
            {
                rows.push_back(std::move(row));
                row = std::move(word);
            }
            else
                row = std::move(next);
        }
        if ( !row.empty() )
            rows.push_back(std::move(row));
    };
    for ( const auto &entry : unit._buff_list )
        if ( unit.IsBuffEntryActive(entry) )
            append(entry.config, "Buff");
    for ( const auto &debuff : unit._debuff_list )
        append(debuff, "Debuff");
    return rows;
}

void DrawStatusDetails(NC_STACK_ypaworld &world, const std::vector<std::string> &rows,
                       int anchorX, int anchorY)
{
    SDL_Surface *screen = GFX::Engine.Screen();
    auto *font = world._guiTiles[15].get();
    if ( rows.empty() || !GFX::Engine.IsVirtualUIPass() || !screen || !font || font->h <= 0 )
        return;
    constexpr int margin = 4;
    // Genesis plate geometry: thin top/bottom borders outside the text rows,
    // with the side border plus the inside padding within the panel width.
    const int borderH = std::max(1, world._fontBorderH);
    const int padX = yw_GetGenesisPanelTextInset(&world);
    const int fitHeight = world._screenSize.y - 2 * margin - 2 * borderH;
    const int count = fitHeight > 0
        ? std::min<int>(rows.size(), fitHeight / font->h) : 0;
    if ( count <= 0 )
        return;
    int width = 0;
    for ( int i = 0; i < count; ++i )
        width = std::max({width, GFX::Engine.MeasureScreenTextWidth(rows[i]), font->GetWidth(rows[i])});
    width = std::min(width + 2 * padX, world._screenSize.x - 2 * margin);
    if ( width <= 2 * padX )
        return;
    const int height = count * font->h + 2 * borderH;
    const int left = std::clamp(anchorX, margin, world._screenSize.x - width - margin);
    const int top = std::clamp(anchorY, margin, world._screenSize.y - height - margin);
    SDL_Rect savedClip;
    SDL_GetSurfaceClipRect(screen, &savedClip);
    SDL_SetSurfaceClipRect(screen, nullptr);
    // Let the terrain show through the panel without exposing the HUD layers below it.
    SDL_Rect panel{left, top, width, height};
    SDL_FillSurfaceRect(screen, &panel, SDL_MapSurfaceRGBA(screen, 0, 0, 0, 0));

    CmdStream text;
    // Same Genesis plate and list opacity as the list panels; the faction
    // accent pass below tints the tileset like the Genesis list.
    yw_DrawGenesisPanelBackground(&world, &text, left, top + borderH, width, count,
                                  yw_GetGenesisPanelOpacity(System::IniConf::UiGenesisListOpacity));
    FontUA::select_tileset(&text, 15);
    FontUA::set_txtColor(&text, 244, 249, 250);
    for ( int i = 0; i < count; ++i )
    {
        FontUA::set_xpos(&text, left + padX);
        FontUA::set_ypos(&text, top + borderH + i * font->h);
        FontUA::copy_position(&text);
        FontUA::add_txt(&text, width - 2 * padX, 1, rows[i]);
    }
    FontUA::set_end(&text);
    SDL_Color uiAccentColor;
    GFX::Engine.ProcessDrawSeq(text, nullptr, yw_GetFactionUiAccent(&world, &uiAccentColor));
    SDL_SetSurfaceClipRect(screen, &savedClip);
}
}

void yw_RenderCockpitStatusTooltip(NC_STACK_ypaworld &world)
{
    auto &tooltip = world._cockpitStatusTooltip;
    if ( tooltip.rows.empty() )
        return;

    DrawStatusDetails(world, tooltip.rows, tooltip.anchor.x, tooltip.anchor.y);
    tooltip.rows.clear();
}

void StatusIconRenderCockpit(NC_STACK_ypaworld *yw, sklt_wis *wis, NC_STACK_ypabact *bact, World::TVhclProto *vhcl, float hudX, float hudY)
{
    if ( !yw || !wis )
        return;

    float nameY = hudY + wis->field_92 * 12.0;
    int nameCenterX = (yw->_screenSize.x / 2) + (yw->_screenSize.x / 2) * hudX;
    int nameCenterY = (yw->_screenSize.y / 2) + (yw->_screenSize.y / 2) * nameY;
    int belowNameTop = nameCenterY + yw->_fontH + 4;

    if ( !StatusIconCanRenderCockpitUnit(bact) || !vhcl )
        return;

    NC_STACK_ypabact *statusBact = bact;
    World::TVhclProto *statusVhcl = vhcl;

    // First-person control of an integrated Host Station Gun shows the Host
    // Station's status state instead of creating a separate Gun status state.
    NC_STACK_ypabact *host = StatusIconGetRoboGunHostStation(bact);
    if ( host )
    {
        const int hostProtoId = ResolveUnitDisplayVehicleProtoId(yw, host);
        if ( hostProtoId < 0 || (size_t)hostProtoId >= yw->_vhclProtos.size() )
            return;

        statusBact = host;
        statusVhcl = &yw->_vhclProtos[hostProtoId];
    }

    StatusIconList desiredIcons;
    int desiredCount = StatusIconCollect(yw, statusBact, statusVhcl, desiredIcons);
    if ( bact->getBACT_inputting() )
        StatusIconAdd(desiredIcons, desiredCount, PlayerControlIcon);

    StatusIconBlinkRenderList icons;
    int iconCount = StatusIconBuildRenderList(*statusBact, desiredIcons, desiredCount, yw->_timeStamp, icons);
    if ( iconCount <= 0 )
        return;

    int iconBlockWidth = StatusIconBlinkListWidth(icons, iconCount, STATUS_ICON_SIZE);

    int left = nameCenterX - (iconBlockWidth / 2);
    int top = belowNameTop;

    int maxLeft = yw->_screenSize.x - iconBlockWidth - 4;
    if ( left > maxLeft )
        left = maxLeft;
    if ( left < 4 )
        left = 4;
    if ( top < 4 )
        top = 4;
    if ( top > yw->_screenSize.y - STATUS_ICON_SIZE - 4 )
        top = yw->_screenSize.y - STATUS_ICON_SIZE - 4;

    StatusIconRenderBlinkList(yw, icons, iconCount, left, top, STATUS_ICON_SIZE);
    const int tooltipX = left + iconBlockWidth + 6;
    SDL_Window *window = SDL_GetMouseFocus();
    int windowWidth = 0, windowHeight = 0;
    if ( yw->_mouseGrabbed || !window || !SDL_GetWindowSize(window, &windowWidth, &windowHeight) ||
         windowWidth <= 0 || windowHeight <= 0 )
        return;
    float mouseX = 0.0f, mouseY = 0.0f;
    SDL_GetMouseState(&mouseX, &mouseY);
    const Common::Point mouse(static_cast<int>(mouseX * yw->_screenSize.x / windowWidth),
                              static_cast<int>(mouseY * yw->_screenSize.y / windowHeight));
    if ( mouse.y < top || mouse.y >= top + STATUS_ICON_SIZE )
        return;
    for ( int i = 0; i < iconCount; ++i )
    {
        const int width = StatusIconSlotWidth(icons[i].path, STATUS_ICON_SIZE);
        if ( mouse.x >= left && mouse.x < left + width && icons[i].visible )
        {
            auto &tooltip = yw->_cockpitStatusTooltip;
            tooltip.anchor = Common::Point(tooltipX, top);
            if ( !StriCmp(icons[i].path, PlayerControlIcon) )
            {
                auto reduction = [](int bonusPercent) {
                    return bonusPercent > 0 ? "-" + std::to_string(bonusPercent) + "%" : std::string("0%");
                };
                tooltip.rows = {"Player Control",
                                StatusDetailRow("shot_time", reduction(World::PlayerControlShotTimeBonusPercent())),
                                StatusDetailRow("salve_delay", reduction(World::PlayerControlSalveDelayBonusPercent()))};
            }
            else
                tooltip.rows = StatusDetails(*yw, *statusBact, icons[i].path);
            break;
        }
        left += width + STATUS_ICON_SPACING;
    }
}
