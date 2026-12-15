// Translucent-tint meshes (game.black_sect_units_tint alpha, vp_tint alpha) must be drawn after the
// whole opaque world, far to near. The solid list is sorted by texture address, so a translucent unit
// drawn inside it can write depth before the building behind it and hide that building.
#include <algorithm>
#include <cstdio>
#include <vector>
#include "system/gfx.h"
#undef main

using GFX::TRenderNode;

int main()
{
    int checks = 0, failures = 0;
    auto check = [&](bool ok, const char *what)
    {
        ++checks;
        if (!ok)
        {
            ++failures;
            std::printf("FAIL %s\n", what);
        }
    };

    // Only the addresses matter: CompareSolid orders by them.
    char textures[3];
    ResBitmap *unitTex = reinterpret_cast<ResBitmap *>(&textures[0]);
    ResBitmap *groundTex = reinterpret_cast<ResBitmap *>(&textures[1]);
    ResBitmap *buildingTex = reinterpret_cast<ResBitmap *>(&textures[2]);

    GFX::TMesh mesh;
    auto makeNode = [&](ResBitmap *tex, float alpha, float distance, uint32_t flags)
    {
        TRenderNode node(TRenderNode::TYPE_MESH);
        node.Mesh = &mesh;
        node.Tex = tex;
        node.ColorMul = GFX::TColorF(0.55, 0.55, 0.55, alpha);
        node.Distance = distance;
        node.Flags = flags;
        return node;
    };

    TRenderNode unit = makeNode(unitTex, 150.0f / 255.0f, 100.0f, GFX::RFLAGS_TEXTURED);
    TRenderNode farUnit = makeNode(unitTex, 150.0f / 255.0f, 400.0f, GFX::RFLAGS_TEXTURED);
    TRenderNode ground = makeNode(groundTex, 1.0f, 120.0f, GFX::RFLAGS_TEXTURED);
    TRenderNode building = makeNode(buildingTex, 1.0f, 140.0f, GFX::RFLAGS_TEXTURED);
    TRenderNode shadowOnly = makeNode(unitTex, 150.0f / 255.0f, 100.0f, GFX::RFLAGS_TEXTURED | GFX::RFLAGS_SHADOW_ONLY);
    TRenderNode cutOut = makeNode(unitTex, 0.5f, 90.0f, GFX::RFLAGS_TEXTURED | GFX::RFLAGS_ZEROTRACY);
    TRenderNode blendFlag = makeNode(unitTex, 0.5f, 90.0f, GFX::RFLAGS_TEXTURED | GFX::RFLAGS_ALPHABLEND);
    TRenderNode sky = makeNode(unitTex, 0.5f, 90.0f, GFX::RFLAGS_SKY);
    TRenderNode noMesh = makeNode(unitTex, 0.5f, 90.0f, GFX::RFLAGS_TEXTURED);
    noMesh.Mesh = nullptr;

    // Classification.
    check(unit.IsTintTranslucent(), "tint alpha below 1 on a solid material is translucent");
    check(cutOut.IsTintTranslucent(), "tint alpha below 1 on a cut-out material is translucent");
    check(!ground.IsTintTranslucent(), "alpha 1 stays opaque");
    check(!blendFlag.IsTintTranslucent(), "material with its own blend is already a transparent layer");
    check(!sky.IsTintTranslucent(), "sky is never deferred");
    check(!noMesh.IsTintTranslucent(), "node without a mesh is never deferred");

    // The defect: texture order puts the translucent unit before the building behind it.
    std::vector<TRenderNode *> solid = {&building, &unit, &ground};
    std::stable_sort(solid.begin(), solid.end(), TRenderNode::CompareSolid);
    check(solid.front() == &unit, "texture order draws the translucent unit before the world");

    // The fix: translucent nodes leave the opaque lists and come back far to near.
    std::vector<TRenderNode *> deferred;
    solid = {&building, &unit, &ground, &farUnit, &shadowOnly};
    TRenderNode::ExtractTintTranslucent(solid, deferred);

    check(solid.size() == 3, "opaque list keeps the world and the shadow-only caster");
    check(std::find(solid.begin(), solid.end(), &building) != solid.end(), "building stays opaque");
    check(std::find(solid.begin(), solid.end(), &ground) != solid.end(), "ground stays opaque");
    check(std::find(solid.begin(), solid.end(), &shadowOnly) != solid.end(), "shadow-only node is not drawn, so it stays");
    check(deferred.size() == 2, "both translucent units are deferred");
    if (deferred.size() == 2)
    {
        check(deferred[0] == &farUnit, "far unit is drawn first");
        check(deferred[1] == &unit, "near unit is drawn last");
    }

    // A second call appends: solid and cut-out lists feed the same deferred list.
    std::vector<TRenderNode *> cutOutList = {&cutOut, &ground};
    TRenderNode::ExtractTintTranslucent(cutOutList, deferred);
    check(cutOutList.size() == 1 && cutOutList[0] == &ground, "cut-out list loses its translucent node");
    check(deferred.size() == 3, "deferred list collects from both lists");
    if (deferred.size() == 3)
        check(deferred[2] == &cutOut, "nearest node is drawn last across lists");

    std::vector<TRenderNode *> empty, none;
    TRenderNode::ExtractTintTranslucent(empty, none);
    check(empty.empty() && none.empty(), "empty lists stay empty");

    std::printf("tint_translucent_order_test: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
