// Focused probes through the production icon parser, font renderer and plasma rules.
#include <bits/stdc++.h>
// The offscreen fixture supplies a surface to the production renderer singleton.
#define private public
#define protected public
#include "common/glyph_key.h"
#include "common/env.h"
#include "world/parsers.h"
#include "game/yw.h"
#include "game/ypabact.h"
#include "game/ypagun.h"
#include "game/yparobo.h"
#include "game/yw_game_ui_internal.h"
#include "game/ypabact_internal.h"
#include "gui/font.h"
#include "nucleus/bitmap.h"
#include "system/inivals.h"
#include <cstdio>
#include <fstream>
#undef main
#undef private
#undef protected

static int checks = 0, failures = 0;
#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; std::printf("FAIL %s\n", #expr); } } while(false)

struct Actor : NC_STACK_ypabact
{
    void Bind(NC_STACK_ypaworld &world, int gid, double x)
    {
        _world = &world; _gid = gid; _owner = 1; _bact_type = BACT_TYPES_BACT;
        _status = BACT_STATUS_NORMAL; _status_flg = 0; _oflags = 0;
        _energy = 100; _energy_max = 1000; _position = vec3d(x, 0, -300);
        _wrldSize = vec2d(9600, -9600);
        _vp_normal = _vp_dead = _vp_fire = _vp_genesis = _vp_wait = _vp_megadeth = nullptr;
        _cellRef = world._cells.At(0).unitsList.push_back(this);
    }
    void Residue(int owner)
    {
        _owner = owner; _status = BACT_STATUS_DEAD; _status_flg = BACT_STFLAG_DEATH1;
        _position = vec3d(300, 0, -300); _vp_extra[0].pos = _position;
        _vp_extra[0].flags = EVPROTO_FLAG_ACTIVE; _scale_time = 10000;
    }
};


int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    uint32_t key = 0;
    for (int byte = 1; byte < 256; ++byte)
        CHECK(GlyphKey::Parse(std::string(1, (char)byte), key) && key == (uint32_t)byte);
    CHECK(GlyphKey::Parse("∆", key) && key == 0x2206);
    CHECK(GlyphKey::Parse("★", key) && key == 0x2605);
    CHECK(GlyphKey::Parse("🗲", key) && key == 0x1f5f2);
    CHECK(GlyphKey::Parse("U+003B", key) && key == ';');
    CHECK(GlyphKey::Parse("#255", key, true) && key == 255);
    for (const auto &bad : {"U+110000", "U+D800", "U+FFFD", "#-1", "#99999999999999", "\xc0\xaf", "\xed\xa0\x80", "\xf0\x80\x80\x80", "\xef\xbf\xbd"})
        CHECK(!GlyphKey::Parse(bad, key, true));

    // Exercise the untouched legacy numeric syntax over every byte slot.
    const char *probePath = "Data/Fonts/HFonts/__ONUA_ICON_PROBE.FON";
    CHECK(!std::ifstream(probePath).good());
    {
        std::ofstream definitions(probePath, std::ios::binary);
        definitions << "H_FINDER.ILBM 16\n";
        for (int byte = 0; byte < 256; ++byte)
            definitions << "#" << byte << " 1 86 20\n";
        definitions << "★ 1 86 20\nU+1F5F2 1 86 20\n";
    }

    FSMgr::iDir::setBaseDir("");
    Common::Env.SetPrefix("data", "Data");
    Common::Env.SetPrefix("rsrc", "data:fonts");
    extern int RegisterNucleusClasses();
    RegisterNucleusClasses();
    GFX::Engine.StaticInit();

    NC_STACK_ypaworld world;
    world._vhclProtos.resize(256); world._weaponProtos.resize(256); world._buildProtos.resize(256);
    ScriptParser::HandlersList handlers{new World::Parsers::VhclProtoParser(&world),
        new World::Parsers::WeaponProtoParser(&world), new World::Parsers::BuildProtoParser(&world)};
    const Engine::StringList lines = {"\xef\xbb\xbfnew_vehicle 1", "model = tank", "type_icon = ∆", "end",
        "new_weapon 1", "type_icon = U+1F5F2", "end", "new_building 1", "type_icon = ★", "end"};
    CHECK(ScriptParser::Parser::ParseStringList(lines, handlers, ScriptParser::FLAG_NO_SCOPE_SKIP));
    CHECK(world._vhclProtos[1].type_icon == 0x2206);
    CHECK(world._weaponProtos[1].type_icon == 0x1f5f2);
    CHECK(world._buildProtos[1].TypeIcon == 0x2605);
    CHECK(ScriptParser::Parser::ParseStringList({"modify_vehicle 1", "type_icon = U+D800", "end"}, handlers, ScriptParser::FLAG_NO_SCOPE_SKIP));
    CHECK(world._vhclProtos[1].type_icon == 0x2206);
    // A lone '\' is the symbol, not a line continuation: the next line must stay readable.
    CHECK(ScriptParser::Parser::ParseStringList({"modify_vehicle 1", "type_icon = \\", "energy = 777", "end"}, handlers, ScriptParser::FLAG_NO_SCOPE_SKIP));
    CHECK(world._vhclProtos[1].type_icon == '\\' && world._vhclProtos[1].energy == 777);
    world._vhclProtos[1].type_icon = 0x2206;

    // type_icon may name an image file: any case or slash style of one path shares one key
    // in plane 16; one-character values and U+XXXX stay glyph keys.
    const char *rosenkranz = "Graphics/UnitIcons/OpenNeoUA/resistance_rosenkranz.svg";
    CHECK(GlyphKey::LooksLikeIconPath("x.SVG") && GlyphKey::LooksLikeIconPath("a/b.ilbm") &&
          GlyphKey::LooksLikeIconPath("b.iff") && GlyphKey::LooksLikeIconPath("c.png"));
    CHECK(!GlyphKey::LooksLikeIconPath(".") && !GlyphKey::LooksLikeIconPath("A") &&
          !GlyphKey::LooksLikeIconPath("U+00CA") && !GlyphKey::LooksLikeIconPath("tiger.bmp"));
    CHECK(ScriptParser::Parser::ParseStringList({"new_vehicle 2", "model = gun",
        "type_icon = Data\\Graphics\\UnitIcons\\OpenNeoUA\\RESISTANCE_ROSENKRANZ.svg", "end",
        "new_vehicle 3", "model = gun", "type_icon = Graphics/UnitIcons/__missing_icon.svg", "end",
        "new_building 2", "type_icon = data/graphics/unitIcons/openneoua/resistance_rosenkranz.SVG", "end",
        "new_weapon 2", "type_icon = Graphics/UnitIcons/OpenNeoUA/ghorkov_rosenkranz.svg", "end"},
        handlers, ScriptParser::FLAG_NO_SCOPE_SKIP));
    const uint32_t pathKey = world._vhclProtos[2].type_icon;
    const uint32_t missingKey = world._vhclProtos[3].type_icon;
    CHECK(GlyphKey::IsPathKey(pathKey) && world._vhclProtos[2].type_icon_defined);
    CHECK(GlyphKey::SameText(GlyphKey::IconPath(pathKey), rosenkranz));
    CHECK(world._buildProtos[2].TypeIcon == pathKey && world._buildProtos[2].type_icon_defined);
    CHECK(GlyphKey::IsPathKey(world._weaponProtos[2].type_icon) && world._weaponProtos[2].type_icon != pathKey);
    CHECK(GlyphKey::IsPathKey(missingKey) && missingKey != pathKey);
    CHECK(GlyphKey::IconPath('A').empty() && GlyphKey::IconPath(0x10fffd).empty());

    const auto legacyFont = NC_STACK_ypaworld::yw_LoadFont("__ONUA_ICON_PROBE.FON");
    std::remove(probePath);
    CHECK(legacyFont != nullptr);
    if (legacyFont)
    {
        for (int byte = 0; byte < 256; ++byte)
            CHECK(legacyFont->map[byte].x == 1 && legacyFont->map[byte].w == 20);
        CHECK(legacyFont->Glyph(0x2605).w == 20 && legacyFont->Glyph(0x1f5f2).w == 20);
    }
    auto ownedFont = NC_STACK_ypaworld::yw_LoadFont("TYPE_NS.FON");
    TileMap *font = ownedFont.get();
    CHECK(font != nullptr);
    if (font)
    {
        // The custom Leopard icon comes from Graphics/UnitIcons (H_FINDER_OpenNeoUA); all its keys share one cell.
        CHECK(font->extraImg != nullptr && font->Page(0x2206) == font->extraImg->GetSwTex());
        CHECK(font->Glyph(0x2206).w == 20 && font->Glyph(0x2206).x == font->Glyph(0xa3).x && font->Glyph(0x2206).y == font->Glyph(0xa3).y);
        // Vanilla keys that the OpenNeoUA sheet does not redefine still read the original page.
        CHECK(font->Page('A') == font->img->GetSwTex());
        CHECK(font->Glyph(0xf0000).w == font->map[0].w);
        auto &renderer = GFX::Engine;
        renderer.ScreenSurface = SDL_CreateSurface(64, 32, SDL_PIXELFORMAT_ARGB8888);
        renderer.SetTileset(font, 28);
        auto render = [&](uint32_t glyph) {
            SDL_FillSurfaceRect(renderer.Screen(), nullptr, 0);
            CmdStream commands;
            FontUA::select_tileset(&commands, 28);
            FontUA::set_xpos(&commands, 0); FontUA::set_ypos(&commands, 0);
            FontUA::store_glyph(&commands, glyph); FontUA::set_end(&commands);
            renderer.ProcessDrawSeq(commands);
            auto *pixels = (uint8_t *)renderer.Screen()->pixels;
            return std::string((char *)pixels, renderer.Screen()->pitch * renderer.Screen()->h);
        };
        const std::string legacyPixels = render(0xa3);
        CHECK(legacyPixels != std::string(legacyPixels.size(), 0));
        CHECK(render(0x2206) == legacyPixels);
        CmdStream cell;
        FontUA::glyph_cell(font, &cell, 0x2206, 12);
        CHECK(cell.size() > 6 && cell[0] == 0 && cell[1] == 13);
        // A path key draws its file fitted into one 20x16 cell; a missing file draws nothing.
        CHECK(font->Glyph(pathKey).w == 20 && font->Glyph(pathKey).h == font->h);
        CHECK(font->Page(pathKey) != font->img->GetSwTex() && font->Page(pathKey)->w == 20);
        const std::string pathPixels = render(pathKey);
        CHECK(pathPixels != std::string(pathPixels.size(), 0) && pathPixels != legacyPixels);
        CHECK(font->Glyph(missingKey).w == 20);
        const std::string missingPixels = render(missingKey);
        CHECK(missingPixels == std::string(missingPixels.size(), 0));
        renderer.SetTileset(nullptr, 28);
        ownedFont.reset();
    }

    System::IniConf::GamePlasmaCurrencyEnable.Value = true;
    System::IniConf::GamePlasmaCurrencyEnable.WasSet = true;
    System::IniConf::GamePlasmaCurrencyGain.Value = std::string("100%");
    System::IniConf::GamePlasmaCurrencyGain.WasSet = true;
    System::IniConf::GamePlasmaDeathMagnetRadius.Value = std::string("100");
    System::IniConf::GamePlasmaDeathMagnetRadius.WasSet = true;
    System::IniConf::GamePlasmaDeathMagnetSpeed.Value = std::string("1000");
    System::IniConf::GamePlasmaDeathMagnetSpeed.WasSet = true;
    world._mapSize = Common::Point(8, 8); world._cells.Resize(world._mapSize);
    world._playerOwner = 1;
    Actor player, ai, enemy, source;
    player.Bind(world, 1, 350); player._oflags = BACT_OFLAG_USERINPT;
    ai.Bind(world, 2, 310); enemy.Bind(world, 3, 302); enemy._owner = 2;
    source.Bind(world, 4, 300); source.Residue(2); world._userUnit = &player;
    player._vehicleID = 1;
    {
        // Genesis plasma ignores the script tint: Resistance keeps the original cyan, factions use their colour.
        GFX::TColorF tint(1.0f, 0.2f, 0.2f, 1.0f), particleTint(1.0f, 0.2f, 0.2f, 1.0f);
        bool colorize = true, particleColorize = true;
        ypabact_ApplyGenesisPlasmaTint(&player, &tint, &particleTint, &colorize, &particleColorize);
        CHECK(!colorize && !particleColorize);
        CHECK(tint.r == 1.0f && tint.g == 1.0f && tint.b == 1.0f && particleTint.g == 1.0f);
        tint = GFX::TColorF(1.0f, 0.2f, 0.2f, 1.0f);
        ypabact_ApplyGenesisPlasmaTint(&enemy, &tint, &particleTint, &colorize, &particleColorize);
        CHECK(colorize && particleColorize);
    }
    CHECK(yw_GetSquadronManagerUnitIcon(&world, &player, 0) == 0x2206);
    CHECK(ai.CanCreditPlasmaCurrencyFrom(&source));
    CHECK(!ai.CanRecoverPlasmaEnergyFrom(&source));
    CHECK(!enemy.CanCollectPlasmaFrom(&source));
    CHECK(source.FindDeathPlasmaCollector(100) == &ai);
    CHECK(!player.CollectPlasmaFrom(&source));
    source.UpdateDeathPlasmaMagnet(20);
    CHECK(source._scale_time < 0 && ai._energy == 100 && player._energy == 100);
    CHECK(world.GetPlasmaCurrency() > 0);
    const uint64_t credited = world.GetPlasmaCurrency();
    CHECK(!ai.CollectPlasmaFrom(&source) && world.GetPlasmaCurrency() == credited);
    ai._energy = ai._energy_max; source.Residue(2);
    CHECK(ai.CollectPlasmaFrom(&source) && ai._energy == ai._energy_max);
    source.Residue(1);
    CHECK(!ai.CanCollectPlasmaFrom(&source));
    player._energy = player._energy_max;
    CHECK(!player.CanCollectPlasmaFrom(&source));
    player._energy = 100; const uint64_t beforeFriendly = world.GetPlasmaCurrency();
    CHECK(player.CollectPlasmaFrom(&source));
    CHECK(player._energy > 100 && world.GetPlasmaCurrency() == beforeFriendly);
    source.Residue(2); player._position.x = 301; player._energy = player._energy_max;
    CHECK(player.CollectPlasmaFrom(&source) && player._energy == player._energy_max);
    source.Residue(2); player._energy = 100;
    CHECK(player.CollectPlasmaFrom(&source) && player._energy > 100);
    ai._bact_type = BACT_TYPES_MISSLE; source.Residue(2);
    CHECK(!ai.CanCreditPlasmaCurrencyFrom(&source)); ai._bact_type = BACT_TYPES_BACT;
    System::IniConf::GamePlasmaCurrencyEnable.Value = false;
    System::IniConf::GameAiPlasmaRecovery.Value = false;
    ai._energy = 100; world._userRobo = &player;
    CHECK(!ai.CanCreditPlasmaCurrencyFrom(&source) && !ai.CanRecoverPlasmaEnergyFrom(&source));
    System::IniConf::GameAiPlasmaRecovery.Value = true;
    CHECK(!ai.CanCreditPlasmaCurrencyFrom(&source) && ai.CanRecoverPlasmaEnergyFrom(&source));
    System::IniConf::GamePlasmaCurrencyEnable.Value = true;
    CHECK(ai.CanCreditPlasmaCurrencyFrom(&source) && ai.CanRecoverPlasmaEnergyFrom(&source));
    world._isNetGame = true;
    CHECK(!ai.CanCollectPlasmaFrom(&source) && player.CanRecoverPlasmaEnergyFrom(&source));
    System::IniConf::GameAiPlasmaRecovery.Value = false;

    // ramp_up_overheat_icon normalizes Data/ and Data-relative SVG paths, loads via StatusIconLoad, and renders on unit_gun children.
    CHECK(ScriptParser::Parser::ParseStringList({"modify_weapon 1", "ramp_up_overheat_icon = Data/Graphics/StatusIcons/OpenNeoUA/overheat.svg", "end"}, handlers, ScriptParser::FLAG_NO_SCOPE_SKIP));
    CHECK(world._weaponProtos[1].ramp_up_overheat_icon == "Graphics/StatusIcons/OpenNeoUA/overheat.svg");
    CHECK(StatusIconLoad(world._weaponProtos[1].ramp_up_overheat_icon, STATUS_ICON_SIZE, STATUS_ICON_SIZE) != nullptr);
    CHECK(ScriptParser::Parser::ParseStringList({"modify_weapon 1", "ramp_up_overheat_icon = Graphics/StatusIcons/OpenNeoUA/burning.svg", "end"}, handlers, ScriptParser::FLAG_NO_SCOPE_SKIP));
    CHECK(world._weaponProtos[1].ramp_up_overheat_icon == "Graphics/StatusIcons/OpenNeoUA/burning.svg");
    CHECK(StatusIconLoad(world._weaponProtos[1].ramp_up_overheat_icon, STATUS_ICON_SIZE, STATUS_ICON_SIZE) != nullptr);
    CHECK(ScriptParser::Parser::ParseStringList({"modify_weapon 1", "ramp_up_overheat_icon = ../bad.svg", "end"}, handlers, ScriptParser::FLAG_NO_SCOPE_SKIP));
    CHECK(world._weaponProtos[1].ramp_up_overheat_icon.empty());
    CHECK(ScriptParser::Parser::ParseStringList({"modify_weapon 1", "ramp_up_overheat_icon = Data/Graphics/StatusIcons/OpenNeoUA/overheat.svg", "end"}, handlers, ScriptParser::FLAG_NO_SCOPE_SKIP));

    // The weapon HUD includes direct, delayed, blast and cluster-child Debuffs once each.
    World::TWeapProto iconWeapon;
    auto savedChild = world._weaponProtos[1];
    auto savedGrandchild = world._weaponProtos[2];
    auto &iconChild = world._weaponProtos[1];
    iconChild._weaponFlags |= 1;
    iconChild.debuff.valid = true;
    iconChild.debuff.icon = "Graphics/StatusIcons/OpenNeoUA/stun.svg";
    iconWeapon.cluster.enable = true; iconWeapon.cluster.count = 1; iconWeapon.cluster.weapon_id = 1;
    iconWeapon.blast_debuff.valid = true;
    iconWeapon.blast_debuff.icon = "Graphics/StatusIcons/OpenNeoUA/broken_armor.svg";
    iconWeapon.delay_time_debuff.valid = true;
    iconWeapon.delay_time_debuff.icon = "Graphics/StatusIcons/OpenNeoUA/radiation.svg";
    iconWeapon.debuff.valid = true;
    iconWeapon.debuff.icon = "Graphics/StatusIcons/OpenNeoUA/radiation.svg";
    CHECK(yw_GetInfoWeaponEffectIcons(&world, nullptr, &iconWeapon, STATUS_ICON_SIZE, nullptr) == 3);
    iconWeapon.cluster.generations = 2;
    iconChild.cluster.enable = true; iconChild.cluster.count = 1;
    iconChild.cluster.weapon_id = 2; iconChild.cluster.generations = 2;
    world._weaponProtos[2]._weaponFlags |= 1;
    world._weaponProtos[2].debuff.valid = true;
    world._weaponProtos[2].debuff.icon = "Graphics/StatusIcons/OpenNeoUA/Shock.svg";
    CHECK(yw_GetInfoWeaponEffectIcons(&world, nullptr, &iconWeapon, STATUS_ICON_SIZE, nullptr) == 4);
    iconChild.cluster.generations = 1;
    CHECK(yw_GetInfoWeaponEffectIcons(&world, nullptr, &iconWeapon, STATUS_ICON_SIZE, nullptr) == 3);
    iconWeapon.cluster.enable = false;
    CHECK(yw_GetInfoWeaponEffectIcons(&world, nullptr, &iconWeapon, STATUS_ICON_SIZE, nullptr) == 2);
    world._weaponProtos[1] = savedChild;
    world._weaponProtos[2] = savedGrandchild;

    NC_STACK_ypagun unitGun, hostGun;
    NC_STACK_yparobo roboHost;
    roboHost._world = &world; roboHost._owner = 1; roboHost._vehicleID = 1;
    roboHost._bact_type = BACT_TYPES_ROBO; roboHost._status = BACT_STATUS_NORMAL;
    roboHost._status_flg = 0; roboHost._energy_max = 1000;
    unitGun._world = &world; unitGun._owner = 1; unitGun._vehicleID = 1;
    unitGun._bact_type = BACT_TYPES_GUN; unitGun._status = BACT_STATUS_NORMAL;
    unitGun._energy = 900; unitGun._energy_max = 1000;
    unitGun.setGUN_roboGun(1); unitGun._isUnitGunChild = true; unitGun._host_station = nullptr;
    unitGun._progressive_weapon_id = 1; unitGun._progressive_weapon_overheat_active = true;
    hostGun._world = &world; hostGun._owner = 1; hostGun._vehicleID = 1;
    hostGun._bact_type = BACT_TYPES_GUN; hostGun._status = BACT_STATUS_NORMAL;
    hostGun._energy_max = 1000; hostGun.setGUN_roboGun(1);
    hostGun._isUnitGunChild = false; hostGun._host_station = &roboHost;
    StatusIconList gunIcons;
    CHECK(StatusIconGetRoboGunHostStation(&unitGun) == nullptr);
    CHECK(StatusIconGetRoboGunHostStation(&hostGun) == &roboHost);
    CHECK(StatusIconCanRenderCockpitUnit(&unitGun));
    CHECK(StatusIconCollect(&world, &unitGun, &world._vhclProtos[1], gunIcons) == 1);
    CHECK(gunIcons[0] == "Graphics/StatusIcons/OpenNeoUA/overheat.svg");

    // Mounted modules: each live unit gun shows the type_icon file of its own vehicle proto on
    // the carrier. Glyph type_icons, missing files, dead modules and nothing else add icons.
    {
        NC_STACK_ypabact tank;
        tank._world = &world;
        tank._owner = 4;
        tank._vehicleID = 1;
        tank._bact_type = BACT_TYPES_TANK;
        tank._status = BACT_STATUS_NORMAL;
        tank._status_flg = 0;
        tank._energy = 1000;
        tank._energy_max = 1000;
        tank._radar = 9;

        NC_STACK_ypagun pathTurret, glyphTurret, missingTurret;
        for (NC_STACK_ypagun *turret : {&pathTurret, &glyphTurret, &missingTurret})
        {
            turret->_world = &world;
            turret->_owner = 4;
            turret->_bact_type = BACT_TYPES_GUN;
            turret->_status = BACT_STATUS_NORMAL;
            turret->_status_flg = 0;
        }
        pathTurret._vehicleID = 2;
        glyphTurret._vehicleID = 1;
        missingTurret._vehicleID = 3;
        for (NC_STACK_ypagun *turret : {&pathTurret, &glyphTurret, &missingTurret})
        {
            World::TRoboGun slot;
            slot.robo_gun_type = (uint8_t)turret->_vehicleID;
            slot.gun_obj = turret;
            tank._unitGuns.push_back(slot);
        }

        StatusIconList capIcons;
        CHECK(StatusIconCollect(&world, &tank, &world._vhclProtos[1], capIcons) == 1);
        CHECK(GlyphKey::SameText(capIcons[0], GlyphKey::IconPath(pathKey)));
        CHECK(StatusIconLoad(capIcons[0], 0, STATUS_ICON_SIZE) != nullptr);

        // Two modules with one icon show it once; a dying module takes its icon away.
        World::TRoboGun twin = tank._unitGuns[0];
        tank._unitGuns.push_back(twin);
        CHECK(StatusIconCollect(&world, &tank, &world._vhclProtos[1], capIcons) == 1);
        pathTurret._status_flg = BACT_STFLAG_DEATH1;
        CHECK(StatusIconCollect(&world, &tank, &world._vhclProtos[1], capIcons) == 0);
        pathTurret._status_flg = 0;
        tank._unitGuns[0].gun_obj = nullptr;
        tank._unitGuns.pop_back();
        CHECK(StatusIconCollect(&world, &tank, &world._vhclProtos[1], capIcons) == 0);

        // Owner artwork lives in one folder per kind, named <faction>_<icon>.
        CHECK(std::string(yw_OwnerAssetName(0)) == "neutral" && std::string(yw_OwnerAssetName(1)) == "resistance" &&
              std::string(yw_OwnerAssetName(6)) == "ghorkov" && std::string(yw_OwnerAssetName(7)) == "drones" &&
              std::string(yw_OwnerAssetName(99)) == "neutral");
        CHECK(StatusIconResourceExists("Graphics/Squad/Buttons/ghorkov_compact.svg"));
        CHECK(StatusIconResourceExists("Graphics/Plasma/resistance_plasma.png"));
    }

    world._userRobo = world._userUnit = nullptr;
    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    return failures ? 1 : 0;
}
