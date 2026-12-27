// System::IniConf: every setting read from the INI files (name, default, value).
#ifndef WORLD_INIVALS_H_INCLUDED
#define WORLD_INIVALS_H_INCLUDED

#include "common/ini.h"

namespace System
{
class IniConf
{
public:
    static void Init();
    static bool ReadFromNucleusIni();
    static bool ReadFromIni(const std::string &fname);
    static int GetUiOpacity(Common::Ini::Key &key, int fallback);

    static Common::Ini::Key GfxDither;
    static Common::Ini::Key GfxFilter;
    static Common::Ini::Key GfxAntialias;
    static Common::Ini::Key GfxAlpha;
    static Common::Ini::Key GfxZbufWhenTracy;
    static Common::Ini::Key GfxColorkey;
    static Common::Ini::Key GfxForceEmul;
    static Common::Ini::Key GfxForceSoftCursor;
    static Common::Ini::Key GfxAllModes;
    static Common::Ini::Key GfxMoviePlayer;
    static Common::Ini::Key GfxForceAlphaTex;
    static Common::Ini::Key GfxUseDrawPrimitive;
    static Common::Ini::Key GfxDisableLowres;
    static Common::Ini::Key GfxExportWindowMode;
    static Common::Ini::Key GfxBlending;
    static Common::Ini::Key GfxSolidFont;
    static Common::Ini::Key GfxVsync;
    static Common::Ini::Key GfxMaxFps;
    static Common::Ini::Key GfxWindowed;
    static Common::Ini::Key GfxNewSky;
    static Common::Ini::Key GfxSkyDistance;
    static Common::Ini::Key GfxSkyLength;
    static Common::Ini::Key GfxHorizonFogEnable;
    static Common::Ini::Key GfxHorizonFogStart;
    static Common::Ini::Key GfxHorizonFogLength;
    static Common::Ini::Key GfxHorizonFogStrength;
    static Common::Ini::Key GfxHorizonFogColor;
    static Common::Ini::Key GfxHorizonDarkEnable;
    static Common::Ini::Key GfxHorizonDarkStart;
    static Common::Ini::Key GfxHorizonDarkLength;
    static Common::Ini::Key GfxHorizonDarkStrength;
    static Common::Ini::Key GfxHorizonDarkColor;
    static Common::Ini::Key GfxSkyHeight;
    static Common::Ini::Key GfxSkyRender;
    static Common::Ini::Key GameBuildingVisualGenesis; // Optional animated construction plasma over plain ground; default false.
    static Common::Ini::Key GfxHideMapBorderWalls; // OpenNeoUA: visual-only map boundary wall toggle; default false
    static Common::Ini::Key GfxMapBorderFade;
    static Common::Ini::Key GfxDynamicLights;    // OpenNeoUA: explosion, weapon, rocket and base lights; default false
    static Common::Ini::Key GfxShadowDistance;   // OpenNeoUA: reach of shadows from the camera (0 = off); default 0
    static Common::Ini::Key GfxShadowAngle;      // OpenNeoUA: horizontal shadow angle in degrees (0..360); default 130
    static Common::Ini::Key GfxBloom;            // OpenNeoUA: glow strength of the additive light (0.00..1.00); default 0.00
    static Common::Ini::Key GfxMipmaps;          // OpenNeoUA: mipmaps + anisotropic filtering of world textures; default false
    static Common::Ini::Key GfxAdditionalModes;

    static Common::Ini::Key GfxMode;
    static Common::Ini::Key GfxXRes;
    static Common::Ini::Key GfxYRes;
    static Common::Ini::Key GfxPalette;
    static Common::Ini::Key GfxVisualFilter;       // OpenNeoUA: fullscreen visual filter name (Data/Filters/*.pal), "Standard" = none
    static Common::Ini::Key GfxVisualFilterStrength; // OpenNeoUA: visual filter blend strength 0.0..1.0 (default 0.25)
    static Common::Ini::Key GfxAtmosphereFx;       // OpenNeoUA: optional world-only atmospheric post-process
    static Common::Ini::Key GfxAtmosphereStrength;
    static Common::Ini::Key GfxAtmosphereExposure;
    static Common::Ini::Key GfxAtmosphereContrast;
    static Common::Ini::Key GfxAtmosphereSaturation;
    static Common::Ini::Key GfxAtmosphereVignette;
    static Common::Ini::Key GfxVhsFilterShader;
    static Common::Ini::Key GfxVhsFilterStrength;
    static Common::Ini::Key GfxVideoFilterMode;
    static Common::Ini::Key GfxDisplay;
    static Common::Ini::Key GfxDisplay2;

    static Common::Ini::Key GfxColorEffects;
    static Common::Ini::Key GfxColorEffPower1;
    static Common::Ini::Key GfxColorEffPower2;
    static Common::Ini::Key GfxColorEffPower3;
    static Common::Ini::Key GfxColorEffPower4;
    static Common::Ini::Key GfxColorEffPower5;
    static Common::Ini::Key GfxColorEffPower6;
    static Common::Ini::Key GfxColorEffPower7;
    static Common::Ini::Key GfxColorEff8;
    static Common::Ini::Key GfxColorEff9;
    static Common::Ini::Key GfxColorEff10;
    static Common::Ini::Key GfxColorEff11;
    static Common::Ini::Key GfxColorEff12;
    static Common::Ini::Key GfxColorEff13;
    static Common::Ini::Key GfxColorEff14;
    static Common::Ini::Key GfxColorEff15;
    static Common::Ini::Key GfxColorEff16;

    static Common::Ini::Key InputDebug;
    static Common::Ini::Key InputTimer;
    static Common::Ini::Key InputWimp;
    static Common::Ini::Key InputKeyboard;
    static Common::Ini::Key InputButton0;
    static Common::Ini::Key InputButton1;
    static Common::Ini::Key InputButton2;
    static Common::Ini::Key InputButton3;
    static Common::Ini::Key InputButton4;
    static Common::Ini::Key InputButton5;
    static Common::Ini::Key InputButton6;
    static Common::Ini::Key InputButton7;
    static Common::Ini::Key InputButton8;
    static Common::Ini::Key InputButton9;
    static Common::Ini::Key InputButton10;
    static Common::Ini::Key InputButton11;
    static Common::Ini::Key InputButton12;
    static Common::Ini::Key InputButton13;
    static Common::Ini::Key InputButton14;
    static Common::Ini::Key InputButton15;
    static Common::Ini::Key InputButton16;
    static Common::Ini::Key InputButton17;
    static Common::Ini::Key InputButton18;
    static Common::Ini::Key InputButton19;
    static Common::Ini::Key InputButton20;
    static Common::Ini::Key InputButton21;
    static Common::Ini::Key InputButton22;
    static Common::Ini::Key InputButton23;
    static Common::Ini::Key InputButton24;
    static Common::Ini::Key InputButton25;
    static Common::Ini::Key InputButton26;
    static Common::Ini::Key InputButton27;
    static Common::Ini::Key InputButton28;
    static Common::Ini::Key InputButton29;
    static Common::Ini::Key InputButton30;
    static Common::Ini::Key InputButton31;
    static Common::Ini::Key InputSlider0;
    static Common::Ini::Key InputSlider1;
    static Common::Ini::Key InputSlider2;
    static Common::Ini::Key InputSlider3;
    static Common::Ini::Key InputSlider4;
    static Common::Ini::Key InputSlider5;
    static Common::Ini::Key InputSlider6;
    static Common::Ini::Key InputSlider7;
    static Common::Ini::Key InputSlider8;
    static Common::Ini::Key InputSlider9;
    static Common::Ini::Key InputSlider10;
    static Common::Ini::Key InputSlider11;
    static Common::Ini::Key InputSlider12;
    static Common::Ini::Key InputSlider13;
    static Common::Ini::Key InputSlider14;
    static Common::Ini::Key InputSlider15;
    static Common::Ini::Key InputSlider16;
    static Common::Ini::Key InputSlider17;
    static Common::Ini::Key InputSlider18;
    static Common::Ini::Key InputSlider19;
    static Common::Ini::Key InputSlider20;
    static Common::Ini::Key InputSlider21;
    static Common::Ini::Key InputSlider22;
    static Common::Ini::Key InputSlider23;
    static Common::Ini::Key InputSlider24;
    static Common::Ini::Key InputSlider25;
    static Common::Ini::Key InputSlider26;
    static Common::Ini::Key InputSlider27;
    static Common::Ini::Key InputSlider28;
    static Common::Ini::Key InputSlider29;
    static Common::Ini::Key InputSlider30;
    static Common::Ini::Key InputSlider31;
    static Common::Ini::Key InputHotkey0;
    static Common::Ini::Key InputHotkey1;
    static Common::Ini::Key InputHotkey2;
    static Common::Ini::Key InputHotkey3;
    static Common::Ini::Key InputHotkey4;
    static Common::Ini::Key InputHotkey5;
    static Common::Ini::Key InputHotkey6;
    static Common::Ini::Key InputHotkey7;
    static Common::Ini::Key InputHotkey8;
    static Common::Ini::Key InputHotkey9;
    static Common::Ini::Key InputHotkey10;
    static Common::Ini::Key InputHotkey11;
    static Common::Ini::Key InputHotkey12;
    static Common::Ini::Key InputHotkey13;
    static Common::Ini::Key InputHotkey14;
    static Common::Ini::Key InputHotkey15;
    static Common::Ini::Key InputHotkey16;
    static Common::Ini::Key InputHotkey17;
    static Common::Ini::Key InputHotkey18;
    static Common::Ini::Key InputHotkey19;
    static Common::Ini::Key InputHotkey20;
    static Common::Ini::Key InputHotkey21;
    static Common::Ini::Key InputHotkey22;
    static Common::Ini::Key InputHotkey23;
    static Common::Ini::Key InputHotkey24;
    static Common::Ini::Key InputHotkey25;
    static Common::Ini::Key InputHotkey26;
    static Common::Ini::Key InputHotkey27;
    static Common::Ini::Key InputHotkey28;
    static Common::Ini::Key InputHotkey29;
    static Common::Ini::Key InputHotkey30;
    static Common::Ini::Key InputHotkey31;
    static Common::Ini::Key InputHotkey32;
    static Common::Ini::Key InputHotkey33;
    static Common::Ini::Key InputHotkey34;
    static Common::Ini::Key InputHotkey35;
    static Common::Ini::Key InputHotkey36;
    static Common::Ini::Key InputHotkey37;
    static Common::Ini::Key InputHotkey38;
    static Common::Ini::Key InputHotkey39;
    static Common::Ini::Key InputHotkey40;
    static Common::Ini::Key InputHotkey41;
    static Common::Ini::Key InputHotkey42;
    static Common::Ini::Key InputHotkey43;
    static Common::Ini::Key InputHotkey44;
    static Common::Ini::Key InputHotkey45;
    static Common::Ini::Key InputHotkey46;
    static Common::Ini::Key InputHotkey47;
    static Common::Ini::Key InputHotkey48;

    static Common::Ini::Key AudioChannels;
    static Common::Ini::Key AudioVolume;
    static Common::Ini::Key AudioNumPalfx;
    static Common::Ini::Key AudioRevStereo;

    static Common::Ini::Key TformBackplane;
    static Common::Ini::Key TformFrontplane;
    static Common::Ini::Key TformZoomx;
    static Common::Ini::Key TformZoomy;

    static Common::Ini::Key NetGmode;
    static Common::Ini::Key NetVersionCheck;

    static Common::Ini::Key GameDebug;
    static Common::Ini::Key GameNewDebug;
    static Common::Ini::Key GameCrashDiagnostics;
    static Common::Ini::Key GamePauseOnFocusLoss;
    static Common::Ini::Key GameBriefingTextRender;
    static Common::Ini::Key GameCockpitCamera;
    static bool IsGameNewDebugEnabled();

    static Common::Ini::Key GameNewAI;
    static Common::Ini::Key GameFixedTickTankGroundPoseMult;
    static Common::Ini::Key GameTankVisualSlopeResponse;
    static Common::Ini::Key GamePlayerTankBrakeTime;
    static Common::Ini::Key GamePlayerMaxAltitudeAboveGround;
    static Common::Ini::Key GameAiMaxAltitudeAboveGround;
    static Common::Ini::Key GameDeformationGroundLimit;
    static Common::Ini::Key GameDeformationBuildingLimit;
    static Common::Ini::Key GameDeformationMaxCraters; // game.deformation_max_craters: kept terrain craters, 0 = off, no_limit = unlimited
    static Common::Ini::Key GameAiBomberExtraAltitude;
    static Common::Ini::Key GameSprintForceUp;
    static Common::Ini::Key GameSprintPitchUp;
    static Common::Ini::Key GameSprintRampTime;
    static Common::Ini::Key GameWeaponEnergyCost;
    static Common::Ini::Key GameSprintEnergyCost;
    static Common::Ini::Key GameSprintEnergyDrainIntervalMs;
    static Common::Ini::Key GameTimeLine;
    static Common::Ini::Key GameRoboPlayerAIBehavior;
    static Common::Ini::Key GameRoboMobileMoveEnergyCostMultiplier;
    static Common::Ini::Key GameRoboMobileMainEnergyCostMultiplier;
    static Common::Ini::Key GameRoboMobileBuildEnergyCostMultiplier;
    static Common::Ini::Key GameSpectatorMode;
    static Common::Ini::Key GamePlayAsOtherFactions;
    static Common::Ini::Key GameWeaponVsWeaponCollision;
    static Common::Ini::Key GameSpecialAbilities;
    static Common::Ini::Key GameRoboBuildingCollisionEnergy;
    static Common::Ini::Key GameUnitEnemyCollisionEnergy;
    static Common::Ini::Key GameUnitFriendlyCollisionEnergy;
    static Common::Ini::Key GamePowerStationEnergyMultiplier;
    static Common::Ini::Key GameEnergyFlowDynamic;
    static Common::Ini::Key UiEnergyFlowLevels;
    static Common::Ini::Key GameFallEnergy;
    static Common::Ini::Key GamePushAtDeathMultiplier;
    static Common::Ini::Key GameGunFallTolerance;
    static Common::Ini::Key GameHandBrakePower;
    static Common::Ini::Key GameRecoilKickTime;
    static Common::Ini::Key GameRecoilHoldTime;
    static Common::Ini::Key GameRecoilReturnTime;
    static Common::Ini::Key UiWireframeTintOwner0;
    static Common::Ini::Key UiWireframeTintOwner1;
    static Common::Ini::Key UiWireframeTintOwner2;
    static Common::Ini::Key UiWireframeTintOwner3;
    static Common::Ini::Key UiWireframeTintOwner4;
    static Common::Ini::Key UiWireframeTintOwner5;
    static Common::Ini::Key UiWireframeTintOwner6;
    static Common::Ini::Key UiWireframeTintOwner7;
    static Common::Ini::Key GameHandBrakeSound;
    static Common::Ini::Key GameAmbientSound;
    static Common::Ini::Key GameAmbientSoundVolume;
    static Common::Ini::Key GameGemUnlockSound;
    static Common::Ini::Key GameGemUnlockDuration;
    static Common::Ini::Key GameGemUnlockPopupY;
    static Common::Ini::Key GameRoboDeathTimeScale;
    static Common::Ini::Key GameRoboDeathTimeScaleDuration;
    static Common::Ini::Key GameRoboDeathTimeScaleMaxDistance;
    static Common::Ini::Key GamePlasmaDeathDurationMult;
    static Common::Ini::Key GamePlasmaDeathMagnetRadius;
    static Common::Ini::Key GamePlasmaDeathMagnetSpeed;
    static Common::Ini::Key GamePlasmaCurrencyEnable;
    static Common::Ini::Key GameWorkshopUpgradeCostMultiplier;
    static Common::Ini::Key GamePlasmaCurrencyGain;
    static Common::Ini::Key GameAiPlasmaRecovery;
    static Common::Ini::Key GamePlasmaSndPickupSample;
    static Common::Ini::Key GamePlasmaSndPickupVolume;
    static Common::Ini::Key GamePlasmaSndPickupPitch;
    static Common::Ini::Key GameWorldUiMaxDistance;
    static Common::Ini::Key GameAiTargetAcquisitionRange;
    static Common::Ini::Key GameMgunRange;
    static Common::Ini::Key GameMgunAiFireAlignment;
    static Common::Ini::Key GamePlayerControlShotTimeBonus; // OpenNeoUA: player-control shot_time reduction percentage; default 20%
    static Common::Ini::Key GamePlayerControlSalveDelayBonus; // OpenNeoUA: player-control salve_delay reduction percentage; default 20%
    static Common::Ini::Key GameSmartEffectFalloff;
    static Common::Ini::Key GameSmartFalloffScale;

    // OpenNeoUA: optional procedural HP bar shared by world/HUD. When enabled,
    // world-space Shield is omitted while the personal cockpit Shield keeps the
    // vanilla MAPMISC path. Missing/disabled HP keys keep vanilla HP/Shield.
    static Common::Ini::Key GfxWorldNewHpBarEnable;
    static Common::Ini::Key GfxWorldNewHpBarFullTint;
    static Common::Ini::Key GfxWorldNewHpBarLowTint;
    static Common::Ini::Key GfxWorldNewHpBarEmptyTint;

    // OpenNeoUA: optional procedural world Shield bar drawn under the unit HP
    // bar. When enabled it replaces the classic world Shield row for that frame,
    // in both HP styles; disabled/absent keeps the vanilla Shield row.
    static Common::Ini::Key GfxWorldNewShieldBarEnable;
    static Common::Ini::Key GfxWorldNewShieldBarTint;
    static Common::Ini::Key GfxWorldNewCooldownBarEnable;
    static Common::Ini::Key GfxWorldNewCooldownBarTint;

    // OpenNeoUA: global opt-in visual profiles for units currently under the same
    // regen/drain conditions used by the automatic Status Icons. A missing or
    // incomplete profile is disabled and never changes energy gameplay.
    static Common::Ini::Key GfxRegenFXVP;
    static Common::Ini::Key GfxRegenFX3DS;
    static Common::Ini::Key GfxRegenFXBase;
    static Common::Ini::Key GfxRegenFXScale;
    static Common::Ini::Key GfxRegenFXSpin;
    static Common::Ini::Key GfxRegenFXTint;
    static Common::Ini::Key GfxRegenFXDuration;
    static Common::Ini::Key GfxRegenFXInterval;
    static Common::Ini::Key GfxRegenFXCount;
    static Common::Ini::Key GfxRegenFXRandomMaxOffset;
    static Common::Ini::Key GfxRegenSymbolThickness;
    static Common::Ini::Key GfxRegenSymbolRiseSpeed;
    static Common::Ini::Key GfxRegenSymbolFade;

    static Common::Ini::Key GfxDrainFXVP;
    static Common::Ini::Key GfxDrainFX3DS;
    static Common::Ini::Key GfxDrainFXBase;
    static Common::Ini::Key GfxDrainFXScale;
    static Common::Ini::Key GfxDrainFXSpin;
    static Common::Ini::Key GfxDrainFXTint;
    static Common::Ini::Key GfxDrainFXDuration;
    static Common::Ini::Key GfxDrainFXInterval;
    static Common::Ini::Key GfxDrainFXCount;
    static Common::Ini::Key GfxDrainFXRandomMaxOffset;
    static Common::Ini::Key GfxDrainSymbolThickness;
    static Common::Ini::Key GfxDrainSymbolRiseSpeed;
    static Common::Ini::Key GfxDrainSymbolFade;

    // OpenNeoUA: opt-in global asset paths for automatically rendered status icons.
    // Paths are relative to Data/. Missing, empty or invalid paths disable only
    // that icon category. Blink count zero preserves immediate rendering.
    static Common::Ini::Key UiStatusIconRegen;
    static Common::Ini::Key UiStatusIconDrain;
    static Common::Ini::Key UiStatusIconDamaged;
    static Common::Ini::Key UiStatusIconSprint;
    static Common::Ini::Key UiStatusIconHandbrake;
    static Common::Ini::Key UiStatusIconBlinkCount;

    // OpenNeoUA: render-only tint for Black Sect combat units (owner/faction 5 only).
    static Common::Ini::Key GameBlackSectUnitsTint; // game.black_sect_units_tint (default 140|140|140|255)

    static Common::Ini::Key NetGameExclusiveGem;
    static Common::Ini::Key NetWaitStart;
    static Common::Ini::Key NetKickoff;

    static Common::Ini::Key GfxParticlesLimit; // OpenNeoUA: maximum active particles; default 9000, matching the OpenNeoUA graphics profile
    static Common::Ini::Key GfxGroundDecalLimit;
    static Common::Ini::Key GfxGroundDecalEffectLimit; // gfx.ground_decal_effect_limit: maximum smoking ground decals
    static Common::Ini::Key GfxGroundDecalEffectDrawLimit; // gfx.ground_decal_effect_draw_limit: nearest ones drawn per frame
    static Common::Ini::Key MenuWindowed;

    static Common::Ini::Key UiMenuFont; // OpenNeoUA: ui.menu_font (default Default) - menu/interface TTF face selector
    static Common::Ini::Key UiRetroCursors; // OpenNeoUA: ui.retro_cursors (default no) - alpha mouse cursors from Res/Retro
    static Common::Ini::Key UiRetroInterface; // OpenNeoUA: ui.retro_interface (default yes) - nearest vs smooth virtual UI scaling
    static Common::Ini::Key UiWeaponName; // OpenNeoUA: optional Weapon-name panel; default false preserves vanilla HUD
    static Common::Ini::Key UiWorkshopUpgradeSound; // OpenNeoUA: optional Data-relative WAV played after a successful Workshop upgrade; empty/unloadable = silent
    static Common::Ini::Key UiWorkshopPurchaseSound; // Data-relative WAV after a successful purchase
    static Common::Ini::Key UiWorkshopEquipSound; // OpenNeoUA: optional Data-relative WAV played after equipping a Host Station; empty = the upgrade sound
    static Common::Ini::Key UiMapMarkerIcon; // OpenNeoUA: SVG/PNG of a placed Map Marker, same path rule as marker_path; empty/unloadable = not drawn
    static Common::Ini::Key UiAttackOrderIcon; // OpenNeoUA: SVG/PNG of the attack order marker on enemy targets; empty/unloadable = not drawn
    static Common::Ini::Key UiMoveOrderIcon; // OpenNeoUA: SVG/PNG of the move order feedback; empty/unloadable = not drawn
    static Common::Ini::Key UiRoboMoveOrderIcon; // OpenNeoUA: SVG/PNG of the Host Station relocation marker; empty/unloadable = not drawn
    static Common::Ini::Key UiMapMarkerSound; // OpenNeoUA: optional Data-relative WAV played when a Map Marker is placed; empty/unloadable = silent
    static Common::Ini::Key UiFactionMarkerBorder;
    static constexpr int UiGenesisListDefaultX = 0;
    static constexpr int UiGenesisListDefaultWidth = 180;
    static constexpr int UiGenesisListDefaultHeight = 220;
    static constexpr int UiGenesisListDefaultOpacity = 220;
    static constexpr int UiMapDefaultOpacity = 70;
    static constexpr int UiSquadronManagerDefaultOpacity = 180;
    static Common::Ini::Key UiGenesisListX; // OpenNeoUA: Genesis/Creation list X position; default 0
    static Common::Ini::Key UiGenesisListWidth; // OpenNeoUA: Genesis/Creation list width; default 180
    static Common::Ini::Key UiGenesisListHeight; // OpenNeoUA: Genesis/Creation list maximum height in pixels; default 220
    static Common::Ini::Key UiGenesisListOpacity; // OpenNeoUA: Genesis/Creation list background opacity 0..255; default 220
    static Common::Ini::Key UiGenesisListOrder; // OpenNeoUA: Genesis list order classic/energy; code default classic preserves vanilla
    // Optional per-panel fine tuning: unset/invalid inherits the Genesis value.
    static Common::Ini::Key UiAbilityListX; // OpenNeoUA: Special Ability list X; absent/invalid inherits UiGenesisListX
    static Common::Ini::Key UiAbilityListWidth; // OpenNeoUA: Special Ability list width; absent/invalid/<=0 inherits UiGenesisListWidth
    static Common::Ini::Key UiAbilityListHeight; // OpenNeoUA: Special Ability list height; absent/invalid/<=0 inherits UiGenesisListHeight
    static Common::Ini::Key UiAbilityListOpacity; // OpenNeoUA: Special Ability list opacity 0..255; absent/invalid inherits UiGenesisListOpacity
    static Common::Ini::Key UiAbilityDescriptionOpacity; // OpenNeoUA: ability description opacity 0..255; absent/invalid inherits UiGenesisListOpacity
    static Common::Ini::Key UiGenesisVsInfoOpacity; // OpenNeoUA: Genesis VS info panel opacity 0..255; default 220
    static Common::Ini::Key UiAbilityListOrder; // OpenNeoUA: ability list order classic/energy/alpha; absent/invalid inherits UiGenesisListOrder
    static Common::Ini::Key UiMapOpacity; // OpenNeoUA: in-mission strategic Map background opacity 0..255; default 70
    static Common::Ini::Key UiSquadronManagerOpacity; // OpenNeoUA: in-mission Squadron Manager background opacity 0..255; default 180

private:
    static Common::Ini::PKeyList _varList;
};

}

#endif
