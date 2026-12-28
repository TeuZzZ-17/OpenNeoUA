// Built-in GLSL 450 shaders of the renderer (compiled to SPIR-V at startup).
//
// SDL_GPU resource sets: vertex uniforms set 1, fragment samplers set 2, fragment
// uniforms set 3. Clip z is converted from OpenGL's [-w, w] to [0, w], so depth
// values, the projection matrices and the decal depth maths stay as they were.

#include "gfx.h"

namespace GFX
{

// std140 block of GFXEngine::_stdParams. The vertex stage declares and receives
// only its first two matrices (STD_VS_UNIFORM_BYTES).
#define STD_PARAMS(set) \
"layout(set = " #set ", binding = 0, std140) uniform Parameters\n" \
"{\n" \
"    mat4 MProj;\n" \
"    mat4 MView;\n" \
"    vec4 Fog;              // enable, start, length, strength\n" \
"    vec4 AlphaFog;         // mode (1 radial), start, length, strength\n" \
"    int Textured;\n" \
"    int Flat;\n" \
"    int ATest;\n" \
"    int Colorize;\n" \
"    vec4 ColorMul;\n" \
"    vec4 FogColor;\n" \
"    vec4 AtmosphereColor;\n" \
"    int LightCount;\n" \
"    int BorderBlend;\n" \
"    float BorderRange;\n" \
"    float BorderHeight;\n" \
"    vec4 LightPos[8];      // camera-space position, radius (MAX_POINT_LIGHTS)\n" \
"    vec4 LightColor[8];\n" \
"    vec4 HorizonX;\n" \
"    vec4 HorizonZ;\n" \
"};\n"

// Both passes receive the same camera-space position before projection.
#define CLIP_HORIZON \
"    if (HorizonX.w > 0.0)\n" \
"    {\n" \
"        vec2 horizontal = vec2(dot(HorizonX.xyz, viewPosition), dot(HorizonZ.xyz, viewPosition));\n" \
"        if (dot(horizontal, horizontal) > HorizonX.w) discard;\n" \
"    }\n"

const std::string GFXEngine::_stdPShaderText =
"#version 450\n"
STD_PARAMS(3)
"layout(set = 2, binding = 0) uniform sampler2D uTexture;\n"
"layout(location = 0) in vec4 smoothColor;\n"
"layout(location = 1) flat in vec4 flatColor;\n"
"layout(location = 2) in vec2 texCoords;\n"
"layout(location = 3) in vec3 viewPosition;\n"
"layout(location = 0) out vec4 fragColor;\n"
"float horizonFogFactor(float distanceValue, float startValue, float lengthValue, float strengthValue)\n"
"{\n"
"    if (lengthValue <= 0.0 || strengthValue <= 0.0) return 0.0;\n"
"    float t = clamp((distanceValue - startValue) / lengthValue, 0.0, 1.0);\n"
"    return t * t * (3.0 - 2.0 * t) * strengthValue;\n"
"}\n"
"void main()\n"
"{\n"
"    // Before any discard: derivatives need every pixel of the 2x2 block.\n"
"    vec3 viewDx = dFdx(viewPosition);\n"
"    vec3 viewDy = dFdy(viewPosition);\n"
"    vec4 clr = Flat != 0 ? flatColor : smoothColor;\n"
"    vec4 texel = Textured != 0 ? texture(uTexture, texCoords) : vec4(1.0);\n"
CLIP_HORIZON
"    vec4 sourceColor = texel * clr;\n"
"    if (Colorize != 0)\n"
"    {\n"
"        float intensity = max(sourceColor.r, max(sourceColor.g, sourceColor.b));\n"
"        fragColor = vec4(ColorMul.rgb * intensity, sourceColor.a * ColorMul.a);\n"
"    }\n"
"    else\n"
"        fragColor = sourceColor * ColorMul;\n"
"    if (ATest != 0 && fragColor.a <= 0.0)\n"
"        discard;\n"
"\n"
"    // Point lights add to the baked shading. The vertices carry no normals, so the\n"
"    // face normal comes from the screen derivatives (flat per polygon, like UA).\n"
"    if (LightCount > 0)\n"
"    {\n"
"        vec3 n = cross(viewDx, viewDy);\n"
"        float nl = length(n);\n"
"        n = nl > 0.0 ? n / nl : vec3(0.0, 0.0, -1.0);\n"
"        if (dot(n, viewPosition) > 0.0)\n"
"            n = -n;\n"
"        vec3 light = vec3(0.0);\n"
"        for (int i = 0; i < LightCount; i++)\n"
"        {\n"
"            vec3 toLight = LightPos[i].xyz - viewPosition;\n"
"            float dist = length(toLight);\n"
"            if (dist >= LightPos[i].w)\n"
"                continue;\n"
"            float fall = 1.0 - dist / LightPos[i].w;\n"
"            float facing = dist > 0.001 ? dot(n, toLight / dist) : 1.0;\n"
"            light += LightColor[i].rgb * (fall * fall) * clamp(facing * 0.75 + 0.25, 0.0, 1.0);\n"
"        }\n"
"        vec3 albedo = Textured != 0 ? texel.rgb : clr.rgb;\n"
"        fragColor.rgb += albedo * ColorMul.rgb * light * fragColor.a;\n"
"    }\n"
"\n"
"    if (AlphaFog.x != 0.0)\n"
"    {\n"
"        float fadeDistance = length(viewPosition.xz);\n"
"        float atmosphere = horizonFogFactor(fadeDistance, AlphaFog.y, AlphaFog.z, AlphaFog.w);\n"
"        fragColor.rgb = mix(fragColor.rgb, AtmosphereColor.rgb, atmosphere);\n"
"        if (Fog.x != 0.0)\n"
"        {\n"
"            float darkness = horizonFogFactor(fadeDistance, Fog.y, Fog.z, Fog.w);\n"
"            fragColor.rgb = mix(fragColor.rgb, FogColor.rgb, darkness);\n"
"        }\n"
"    }\n"
"    else if (Fog.x != 0.0)\n"
"    {\n"
"        // Legacy non-horizon depth fade of ordinary RFLAGS_FOG.\n"
"        float legacyFog = 0.0;\n"
"        if (Fog.z > 0.0)\n"
"            legacyFog = clamp((viewPosition.z - Fog.y) / Fog.z, 0.0, 1.0) * Fog.w;\n"
"        fragColor.rgb = mix(fragColor.rgb, FogColor.rgb, legacyFog);\n"
"    }\n"
"    if (BorderBlend != 0)\n"
"    {\n"
"        // RAND local +Y points down. Remove camera pitch and roll from the\n"
"        // range and undo each sector's Y scale for a common soft skyline.\n"
"        vec3 axis = MView[1].xyz;\n"
"        float scaleY = max(length(axis), 0.00001);\n"
"        vec3 down = axis / scaleY;\n"
"        float dist = length(viewPosition - down * dot(viewPosition, down));\n"
"        float height = dot(MView[3].xyz - viewPosition, down) / (scaleY * BorderHeight);\n"
"        float nearWall = 1.0 - smoothstep(0.0, BorderRange, dist);\n"
"        // Half-strength distance fade: a far wall keeps 50% of its light.\n"
"        float fade = (0.5 + 0.5 * nearWall * (0.4 + 0.6 * nearWall)) * (1.0 - smoothstep(0.55, 1.0, height));\n"
"        if (BorderBlend == 1) fragColor.rgb *= fade;\n"
"        else fragColor.a *= fade;\n"
"    }\n"
"}\n";

// Sun shadow casters (depth pass of the shadow map): the colour is the height of
// the ground under the caster (ColorMul.r), cut-out texels dropped like above.
const std::string GFXEngine::_shadowCasterPShaderText =
"#version 450\n"
STD_PARAMS(3)
"layout(set = 2, binding = 0) uniform sampler2D uTexture;\n"
"layout(location = 0) in vec4 smoothColor;\n"
"layout(location = 1) flat in vec4 flatColor;\n"
"layout(location = 2) in vec2 texCoords;\n"
"layout(location = 3) in vec3 viewPosition;\n"
"layout(location = 0) out vec4 fragColor;\n"
"void main()\n"
"{\n"
"    float alpha = (Textured != 0 ? texture(uTexture, texCoords).a : 1.0) *\n"
"                  (Flat != 0 ? flatColor.a : smoothColor.a) * ColorMul.a;\n"
CLIP_HORIZON
"    if (ATest != 0 && alpha <= 0.0)\n"
"        discard;\n"
"    fragColor = vec4(ColorMul.r, 0.0, 0.0, 1.0);\n"
"}\n";

#undef CLIP_HORIZON

const std::string GFXEngine::_stdVShaderText =
"#version 450\n"
"layout(set = 1, binding = 0, std140) uniform Parameters\n"
"{\n"
"    mat4 MProj;\n"
"    mat4 MView;\n"
"};\n"
"layout(location = 0) in vec3 vPos;\n"
"layout(location = 1) in vec4 vColor;\n"
"layout(location = 2) in vec2 vUV;\n"
"layout(location = 0) out vec4 smoothColor;\n"
"layout(location = 1) flat out vec4 flatColor;\n"
"layout(location = 2) out vec2 texCoords;\n"
"layout(location = 3) out vec3 viewPosition;\n"
"void main()\n"
"{\n"
"    vec4 tformed = MView * vec4(vPos, 1.0);\n"
"    gl_Position = MProj * tformed;\n"
"    gl_Position.z = (gl_Position.z + gl_Position.w) * 0.5;\n"
"    viewPosition = tformed.xyz;\n"
"    // Fog is evaluated per pixel; keep the original vertex colour and alpha.\n"
"    flatColor = vColor;\n"
"    smoothColor = vColor;\n"
"    texCoords = vUV;\n"
"}\n";

#undef STD_PARAMS

// Full-screen passes: the quad already is in clip space. texCoords follow the
// OpenGL renderer (0,0 = bottom-left of the screen), see PostShaderPrelude.
const std::string GFXEngine::_postVShaderText =
"#version 450\n"
"layout(location = 0) in vec3 vPos;\n"
"layout(location = 1) in vec4 vColor;\n"
"layout(location = 2) in vec2 vUV;\n"
"layout(location = 0) out vec2 texCoords;\n"
"void main()\n"
"{\n"
"    gl_Position = vec4(vPos.xy, 0.0, 1.0);\n"
"    texCoords = vec2(vPos.x, vPos.y) * 0.5 + 0.5;\n"
"}\n";

// Declarations every Data/res post shader gets in front of its own text
// (GFXEngine::PostParams on the C++ side). A post shader file holds only its
// functions and main(); it writes fragColor.
const std::string GFXEngine::_postPrelude =
"#version 450\n"
"layout(set = 2, binding = 0) uniform sampler2D uTexture;   // image being processed\n"
"layout(set = 2, binding = 1) uniform sampler2D uAux;       // filter LUT, or the VHS image in the blend\n"
"layout(set = 3, binding = 0, std140) uniform PostParams\n"
"{\n"
"    vec3 normclr;            // palette flash: colour kept\n"
"    float filterStrength;    // visual filter LUT blend, 0 = off\n"
"    vec3 invclr;             // palette flash: colour inverted\n"
"    float vhsStrength;\n"
"    ivec2 screenSize;\n"
"    int randval;             // per-frame random number (game time aware)\n"
"    int millisecs;           // game time aware clock\n"
"    float atmosphereStrength;\n"
"    float atmosphereExposure;\n"
"    float atmosphereContrast;\n"
"    float atmosphereSaturation;\n"
"    float atmosphereVignette;\n"
"};\n"
"layout(location = 0) in vec2 texCoords;   // (0,0) = bottom-left of the screen\n"
"layout(location = 0) out vec4 fragColor;\n"
"// Reads a screen-sized image at a texCoords-style position.\n"
"vec4 sampleScreen(sampler2D image, vec2 uv) { return texture(image, vec2(uv.x, 1.0 - uv.y)); }\n"
"#line 1\n";

}
