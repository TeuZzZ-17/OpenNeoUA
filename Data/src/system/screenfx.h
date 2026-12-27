// Full-screen world effects of OpenNeoUA (render only, every one off by default):
//  - shadows (gfx.shadow_distance, gfx.shadow_angle): shadows from a shadow map;
//  - bloom (gfx.bloom): glow around the light added by the additive layers;
//  - antialiasing (gfx.antialias): FXAA over the finished world image.
//
// Each pass draws one quad over the screen (vertex stage DecalVertexShaderText()).
// The shadows rebuild the camera-space point of each pixel from a copy of the
// depth buffer, with the same maths of the decal shader (decalshader.h), and
// only ever darken the image. GLSL 450 for SDL_GPU.
#ifndef SYSTEM_SCREENFX_H_INCLUDED
#define SYSTEM_SCREENFX_H_INCLUDED

#include <string>

namespace GFX
{

// Sun shadows (std140, fragment set 3).
struct TSunShadowParams
{
    float Screen[4];      // xy = 1 / screen size, z = strength, w = shadow map size
    float Project[4];
    float Fade[4];        // x = fade start, y = fade length, z = world size of a map texel, w = 1 / (2 * depth range)
    float Sun[4];         // xyz = direction the sunlight travels, camera space; w = ground drop fade length
    float Down[4];        // xyz = world down, camera space; w = ground drop where the fade starts
    float Shadow[16];     // camera space -> shadow map clip space, column-major
    float HorizonX[4];    // view-to-world row, w = sunlight travel per depth unit
    float HorizonZ[4];
};

// Bloom passes (std140, fragment set 3).
struct TBloomParams
{
    float Target[4];      // xy = 1 / target size, z = strength
    float Source[4];      // xy = 1 / source size, zw = blur step in source uv
};

// FXAA (std140, fragment set 3).
struct TAntialiasParams
{
    float Target[4];      // xy = 1 / image size
};

// Depth to camera space. Needs uSceneDepth, uScreen.xy = 1 / screen size and uProject.
inline std::string ScreenDepthHelpersText()
{
    return R"GLSL(
float rawDepth(vec2 frag) { return texture(uSceneDepth, frag * uScreen.xy).r; }

float linearDepth(float raw) { return uProject.w / (raw * 2.0 - 1.0 - uProject.z); }

vec3 viewAt(vec2 frag)
{
    float z = linearDepth(rawDepth(frag));
    vec2 uv = frag * uScreen.xy;
    vec2 ndc = vec2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    return vec3(ndc * z * uProject.xy, z);
}

// Facing the camera; on an edge each axis keeps the neighbour of the same surface.
// Zero when the surface cannot be told.
vec3 surfaceNormal(vec2 frag, vec3 p)
{
    vec3 right = viewAt(frag + vec2(1.0, 0.0)) - p;
    vec3 left = p - viewAt(frag - vec2(1.0, 0.0));
    vec3 down = viewAt(frag + vec2(0.0, 1.0)) - p;
    vec3 up = p - viewAt(frag - vec2(0.0, 1.0));
    vec3 n = cross(abs(right.z) < abs(left.z) ? right : left,
                   abs(down.z) < abs(up.z) ? down : up);
    float nl = length(n);
    if (!(nl > 0.0))
        return vec3(0.0);
    n /= nl;
    return dot(n, p) > 0.0 ? -n : n;
}

// The open sky: nothing drawn, or the depth the sky dome left there.
bool isSky(vec2 frag, float raw)
{
    return raw >= 0.99999 || raw >= texelFetch(uSkyDepth, ivec2(frag), 0).r;
}
)GLSL";
}

// Sun shadows: the point of each pixel is looked up in the shadow map (depth of the
// casters seen from the sun). The world has no sun shading of its own, so a shadow
// only takes away the sunlight a surface gets: it fades out as the surface turns
// away from the sun. Faces turned away keep their normal look, and neighbouring
// facets of the terrain never jump from lit to fully dark.
inline std::string SunShadowFragmentShaderText()
{
    return std::string(R"GLSL(#version 450
layout(set = 2, binding = 0) uniform sampler2D uSceneDepth;
layout(set = 2, binding = 1) uniform sampler2D uSkyDepth;
layout(set = 2, binding = 2) uniform sampler2D uShadowMap;
layout(set = 2, binding = 3) uniform sampler2D uCasterGround;  // ground height under the caster, from the camera
layout(set = 3, binding = 0, std140) uniform SunParams
{
    vec4 uScreen;    // xy = 1 / screen size, z = strength, w = shadow map size
    vec4 uProject;
    vec4 uFade;      // x = fade start, y = fade length, z = map texel in world units, w = 1 / (2 * depth range)
    vec4 uSun;       // xyz = direction the sunlight travels, w = ground drop fade length
    vec4 uDown;      // xyz = world down, w = ground drop where the fade starts
    mat4 uShadow;
    vec4 uHorizonX;
    vec4 uHorizonZ;
};
layout(location = 0) out vec4 fragColor;
)GLSL") + ScreenDepthHelpersText() + R"GLSL(
void main()
{
    vec2 frag = gl_FragCoord.xy;
    float raw = rawDepth(frag);
    if (isSky(frag, raw))
        discard;

    vec3 p = viewAt(frag);
    bool casterFade = uFade.y > 0.0 && dot(uHorizonX.xyz, uHorizonX.xyz) > 0.0;
    float fade = uFade.y > 0.0 && !casterFade
        ? 1.0 - clamp((p.z - uFade.x) / uFade.y, 0.0, 1.0) : 1.0;
    if (p.z <= 0.0 || fade <= 0.0)
        discard;

    vec3 n = surfaceNormal(frag, p);
    if (dot(n, n) <= 0.0)
        discard;

    float facing = dot(n, -uSun.xyz);
    float sunlit = smoothstep(0.0, 0.35, facing);
    if (sunlit <= 0.0)
        discard;

    // No self-shadow stripes (acne): the point moves off its surface along the
    // normal (toward the sun) and toward the light in depth, more where the sun
    // grazes the surface (the filter reads 1.5 texels around it) and far from the
    // camera, where the depth buffer places the point less precisely.
    float texel = uFade.z;
    float slopeSin = sqrt(max(0.0, 1.0 - facing * facing));
    float slopeTan = min(slopeSin / max(facing, 0.05), 5.0);
    vec3 q = p + n * texel * (1.0 + 1.5 * slopeSin);
    vec4 c = uShadow * vec4(q, 1.0);
    float edge = max(abs(c.x), abs(c.y));
    // Nearer the sun than every caster: lit. Past the farthest caster: still
    // compared at the far end, so it stays under what covers it.
    if (edge >= 1.0 || c.z <= -1.0)
        discard;

    float placement = p.z * p.z * 1.5e-7;
    float depth = min((c.z + 1.0) * 0.5, 1.0) -(texel * (1.0 + 1.5 * slopeTan) + placement) * uFade.w;
    float size = uScreen.w;
    vec2 st = vec2(c.x * 0.5 + 0.5, 0.5 - c.y * 0.5) * size - 0.5;
    // 3x3 tent filter: a soft edge one texel wide.
    vec2 centre = floor(st + 0.5);
    vec2 g = st + 0.5 - centre;
    vec3 wx = vec3(1.0 - g.x, 1.0, g.x) * 0.5;
    vec3 wy = vec3(1.0 - g.y, 1.0, g.y) * 0.5;
    ivec2 last = ivec2(int(size) - 1);
    // The ground casts no shadows, so a shadow stays on the level of the ground under
    // its caster: each covering texel fades where this surface lies lower than that
    // ground (past a cliff it would be a strip cut off from the rest).
    float height = dot(uDown.xyz, p);
    vec2 groundXZ = vec2(dot(uHorizonX.xyz, q), dot(uHorizonZ.xyz, q));
    float covered = 0.0;
    for (int y = 0; y < 3; y++)
    {
        for (int x = 0; x < 3; x++)
        {
            ivec2 texelPos = clamp(ivec2(centre) + ivec2(x - 1, y - 1), ivec2(0), last);
            float blocker = texelFetch(uShadowMap, texelPos, 0).r;
            if (depth > blocker)
            {
                float drop = height - texelFetch(uCasterGround, texelPos, 0).r;
                float weight = wx[x] * wy[y] * (1.0 - smoothstep(uDown.w, uDown.w + uSun.w, drop));
                if (casterFade)
                {
                    // Follow the light ray back to the caster, not the offset footprint.
                    float dz = (c.z + 1.0) * 0.5 - blocker;
                    vec2 caster = groundXZ - dz * vec2(uHorizonX.w, uHorizonZ.w);
                    weight *= 1.0 - clamp((length(caster) - uFade.x) / uFade.y, 0.0, 1.0);
                }
                covered += weight;
            }
        }
    }
    // The map ends softly instead of cutting the shadows on a line.
    covered *= 1.0 - smoothstep(0.85, 1.0, edge);

    float alpha = covered * sunlit * uScreen.z * fade;
    if (alpha <= 0.002)
        discard;
    fragColor = vec4(0.0, 0.0, 0.0, alpha);
}
)GLSL";
}

// Bloom 1: the light the additive layers added (image after them minus the copy
// taken before them), at half size.
inline std::string BloomPrefilterFragmentShaderText()
{
    return R"GLSL(#version 450
layout(set = 2, binding = 0) uniform sampler2D uScene;
layout(set = 2, binding = 1) uniform sampler2D uBefore;
layout(set = 3, binding = 0, std140) uniform BloomParams
{
    vec4 uTarget;
    vec4 uSource;
};
layout(location = 0) out vec4 fragColor;

vec3 added(vec2 uv) { return max(texture(uScene, uv).rgb - texture(uBefore, uv).rgb, vec3(0.0)); }

void main()
{
    vec2 uv = gl_FragCoord.xy * uTarget.xy;
    vec2 o = uSource.xy;
    vec3 light = (added(uv + vec2(-o.x, -o.y)) + added(uv + vec2(o.x, -o.y)) +
                  added(uv + vec2(-o.x, o.y)) + added(uv + vec2(o.x, o.y))) * 0.25;
    fragColor = vec4(light, 1.0);
}
)GLSL";
}

// Bloom 2: half size to quarter size.
inline std::string BloomDownFragmentShaderText()
{
    return R"GLSL(#version 450
layout(set = 2, binding = 0) uniform sampler2D uSource;
layout(set = 3, binding = 0, std140) uniform BloomParams
{
    vec4 uTarget;
    vec4 uSourceInfo;
};
layout(location = 0) out vec4 fragColor;

void main()
{
    vec2 uv = gl_FragCoord.xy * uTarget.xy;
    vec2 o = uSourceInfo.xy;
    vec3 light = (texture(uSource, uv + vec2(-o.x, -o.y)).rgb + texture(uSource, uv + vec2(o.x, -o.y)).rgb +
                  texture(uSource, uv + vec2(-o.x, o.y)).rgb + texture(uSource, uv + vec2(o.x, o.y)).rgb) * 0.25;
    fragColor = vec4(light, 1.0);
}
)GLSL";
}

// Bloom 3: 9-tap Gaussian along uSourceInfo.zw (five linear reads).
inline std::string BloomBlurFragmentShaderText()
{
    return R"GLSL(#version 450
layout(set = 2, binding = 0) uniform sampler2D uSource;
layout(set = 3, binding = 0, std140) uniform BloomParams
{
    vec4 uTarget;
    vec4 uSourceInfo;
};
layout(location = 0) out vec4 fragColor;

void main()
{
    vec2 uv = gl_FragCoord.xy * uTarget.xy;
    vec2 d = uSourceInfo.zw;
    vec3 light = texture(uSource, uv).rgb * 0.2270270270;
    light += (texture(uSource, uv + d * 1.3846153846).rgb + texture(uSource, uv - d * 1.3846153846).rgb) * 0.3162162162;
    light += (texture(uSource, uv + d * 3.2307692308).rgb + texture(uSource, uv - d * 3.2307692308).rgb) * 0.0702702703;
    fragColor = vec4(light, 1.0);
}
)GLSL";
}

// Bloom 4: the wide glow plus a little of the tighter one, added to the image.
// Alpha 0: the image keeps its own alpha.
inline std::string BloomComposeFragmentShaderText()
{
    return R"GLSL(#version 450
layout(set = 2, binding = 0) uniform sampler2D uWide;
layout(set = 2, binding = 1) uniform sampler2D uTight;
layout(set = 3, binding = 0, std140) uniform BloomParams
{
    vec4 uTarget;
    vec4 uSourceInfo;
};
layout(location = 0) out vec4 fragColor;

void main()
{
    vec2 uv = gl_FragCoord.xy * uTarget.xy;
    vec3 light = texture(uWide, uv).rgb + texture(uTight, uv).rgb * 0.5;
    fragColor = vec4(light * uTarget.z, 0.0);
}
)GLSL";
}

// FXAA: smooths the stair steps of polygon edges by blending along the edge
// direction found from the brightness of the four diagonal neighbours. Flat areas
// and texture detail below the edge threshold stay untouched.
inline std::string AntialiasFragmentShaderText()
{
    return R"GLSL(#version 450
layout(set = 2, binding = 0) uniform sampler2D uScene;
layout(set = 3, binding = 0, std140) uniform AntialiasParams
{
    vec4 uTarget;    // xy = 1 / image size
};
layout(location = 0) out vec4 fragColor;

const float EDGE_MIN = 1.0 / 24.0;
const float EDGE_SHARE = 1.0 / 8.0;
const float REDUCE_MUL = 1.0 / 8.0;
const float REDUCE_MIN = 1.0 / 128.0;
const float SPAN_MAX = 8.0;

vec3 colorAt(vec2 uv) { return texture(uScene, uv).rgb; }
float lumaOf(vec3 c) { return sqrt(dot(clamp(c, 0.0, 1.0), vec3(0.299, 0.587, 0.114))); }

void main()
{
    vec2 px = uTarget.xy;
    vec2 uv = gl_FragCoord.xy * px;
    vec3 rgbM = colorAt(uv);
    float lumaNW = lumaOf(colorAt(uv + vec2(-0.5, -0.5) * px));
    float lumaNE = lumaOf(colorAt(uv + vec2(0.5, -0.5) * px));
    float lumaSW = lumaOf(colorAt(uv + vec2(-0.5, 0.5) * px));
    float lumaSE = lumaOf(colorAt(uv + vec2(0.5, 0.5) * px));
    float lumaM = lumaOf(rgbM);
    float lumaMin = min(lumaM, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));
    float lumaMax = max(lumaM, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));
    if (lumaMax - lumaMin < max(EDGE_MIN, lumaMax * EDGE_SHARE))
    {
        fragColor = vec4(rgbM, 1.0);
        return;
    }

    vec2 dir = vec2(-((lumaNW + lumaNE) - (lumaSW + lumaSE)), (lumaNW + lumaSW) - (lumaNE + lumaSE));
    float reduce = max((lumaNW + lumaNE + lumaSW + lumaSE) * 0.25 * REDUCE_MUL, REDUCE_MIN);
    float scale = 1.0 / (min(abs(dir.x), abs(dir.y)) + reduce);
    dir = clamp(dir * scale, vec2(-SPAN_MAX), vec2(SPAN_MAX)) * px;

    vec3 rgbA = 0.5 * (colorAt(uv + dir * (1.0 / 3.0 - 0.5)) + colorAt(uv + dir * (2.0 / 3.0 - 0.5)));
    vec3 rgbB = rgbA * 0.5 + 0.25 * (colorAt(uv - dir * 0.5) + colorAt(uv + dir * 0.5));
    float lumaB = lumaOf(rgbB);
    fragColor = vec4((lumaB < lumaMin || lumaB > lumaMax) ? rgbA : rgbB, 1.0);
}
)GLSL";
}

}

#endif // SYSTEM_SCREENFX_H_INCLUDED
