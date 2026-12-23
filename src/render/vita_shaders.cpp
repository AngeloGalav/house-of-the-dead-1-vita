// vita (docs/vita.md): the GLSL programs of the renderer, the HUD, the overlays and the Gallery as Cg (vita_shaders.h).
// Each is a translation of the GLSL next to it in the game's source; what the Vita leaves out is said where it is.
#include "render/vita_shaders.h"

#include <cstdlib>
#include <cstring>
#include <string>

namespace hotd::vita {

namespace {

// ---- shared pieces ------------------------------------------------------------------------------------------------

// (the Vita's Cg: no integer division / modulo by a variable, no int min / max / clamp: these do them exactly for the
// values here, |a| < 2^22; idiv / imod floor, as the GLSL's ((t % n) + n) % n)
#define CG_HELPERS \
    "int ri(float x) { return int(floor(x + 0.5)); }\n" \
    "int imin(int a, int b) { return a < b ? a : b; }\n" \
    "int imax(int a, int b) { return a > b ? a : b; }\n" \
    "int iclamp(int a, int lo, int hi) { return a < lo ? lo : a > hi ? hi : a; }\n" \
    "int idiv(int a, int b) { return int(floor((float(a) + 0.5) / float(b))); }\n" \
    "int imod(int a, int b) { return a - idiv(a, b) * b; }\n" \
    "float pick4(float4 v, int c) { return c == 0 ? v.x : c == 1 ? v.y : c == 2 ? v.z : v.w; }\n"

// uniform arrays are all float4 here: vitaGL writes an array of float or float3 with a stride (8 or 16 bytes) larger
// than the program's, past its uniform buffer into newlib's heap (render/gl_vita.cpp packs the game's arrays into
// these). A float[32] is a float4[8], read with pick4.

// a quad from the vertex index (gl_VertexID & 1, gl_VertexID >> 1): 0,0 1,0 0,1 1,1
#define CG_QUAD "    int id = ri(aVid);\n    float2 c = float2(float(id & 1), float(id >> 1));\n"

const char* const kVidAttribs[] = {"", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "aVid", nullptr};

// ---- overlay.cpp, hud.cpp's Remake quads: uRect, vUV = (c.x, 1 - c.y) ---------------------------------------------

const char* const kQuadVsNeedles[] = {"uniform vec4 uRect;", "vUV = vec2(c.x, 1.0 - c.y);", nullptr};
const char* kQuadVs = CG_HELPERS
    "void main(float aVid, uniform float4 uRect, out float4 oPos : POSITION, out float2 vUV : TEXCOORD0)\n"
    "{\n" CG_QUAD
    "    vUV = float2(c.x, 1.0 - c.y);\n"
    "    oPos = float4(uRect.xy + c * uRect.zw, 0.0, 1.0);\n"
    "}\n";

// hud.cpp kVs: uRect + uUV
const char* const kHudVsNeedles[] = {"uniform vec4 uRect;", "uniform vec4 uUV;", "mix(uUV.x, uUV.y, c.x)", nullptr};
const char* kHudVs = CG_HELPERS
    "void main(float aVid, uniform float4 uRect, uniform float4 uUV, out float4 oPos : POSITION, out float2 vUV : TEXCOORD0)\n"
    "{\n" CG_QUAD
    "    vUV = float2(lerp(uUV.x, uUV.y, c.x), lerp(uUV.z, uUV.w, c.y));\n"
    "    oPos = float4(uRect.xy + c * uRect.zw, 0.0, 1.0);\n"
    "}\n";

// overlay.cpp kFs: the texture
const char* const kTexFsNeedles[] = {"uniform sampler2D uTex;", "void main() { oColor = texture(uTex, vUV); }", nullptr};
const char* kTexFs =
    "float4 main(float2 vUV : TEXCOORD0, uniform sampler2D uTex) : COLOR { return tex2D(uTex, vUV); }\n";

// overlay.cpp kRingFs: the reload ring
const char* const kRingFsNeedles[] = {"uniform float uFill;", "fwidth(r)", nullptr};
const char* kRingFs =
    "float4 main(float2 vUV : TEXCOORD0, uniform float uFill) : COLOR\n"
    "{\n"
    "    float2 p = vUV * 2.0 - 1.0;\n"
    "    float r = length(p), aa = fwidth(r);\n"
    "    float ring = smoothstep(0.70 - aa, 0.70 + aa, r) * (1.0 - smoothstep(0.94 - aa, 0.94 + aa, r));\n"
    "    float a = atan2(p.x, -p.y);\n"
    "    float f = (a < 0.0 ? a + 6.2831853 : a) / 6.2831853;\n"
    "    return float4(0.86, 0.06, 0.06, ring * (f <= uFill ? 0.95 : 0.22));\n"
    "}\n";

// hud.cpp kFs: the texture, the rainbow tint
const char* const kHudFsNeedles[] = {"uniform vec4 uTint;", "uniform sampler2D uTex;", nullptr};
const char* kHudFs =
    "float4 main(float2 vUV : TEXCOORD0, uniform sampler2D uTex, uniform float4 uTint) : COLOR\n"
    "{\n"
    "    float4 o = tex2D(uTex, vUV);\n"
    "    if (uTint.a > 0.5) o.rgb = max(o.r, max(o.g, o.b)) * uTint.rgb;\n"
    "    return o;\n"
    "}\n";

// hud.cpp kRemakeBgFs: the Remake menu's background picture
const char* const kRemakeBgNeedles[] = {"uniform float uGrey;", "uniform vec3 uMul, uAdd;", nullptr};
const char* kRemakeBgFs = CG_HELPERS
    "float4 main(float2 vUV : TEXCOORD0, float4 wpos : WPOS, uniform sampler2D uTex, uniform float4 uUV,\n"
    "            uniform float uGrey, uniform float3 uMul, uniform float3 uAdd, uniform float uFade, uniform float uAlpha) : COLOR\n"
    "{\n"
    "    float4 t = tex2D(uTex, lerp(uUV.xy, uUV.zw, vUV));\n"
    "    float3 c = uGrey > 1.5 ? float3(20.0, 16.0, 16.0) : (uGrey > 0.5 ? float3(t.r * 204.0) : t.rgb * 255.0);\n"
    "    float l = dot(c, float3(0.3, 0.59, 0.11));\n"
    "    c = (l * 0.8 + c * 0.2) * lerp(0.62, 0.85, uFade) * uMul + uAdd;\n"
    "    float2 v = vUV * 2.0 - 1.0;\n"
    "    float vig = 1.0 - lerp(0.6, 0.3, uFade) * pow(clamp((sqrt(v.x * v.x * 0.8 + v.y * v.y) - 0.35) / 0.85, 0.0, 1.0), 1.4);\n"
    // (the dither: a small ordered pattern instead of the integer hash, the same +-0.5 range)
    "    int2 q = int2(wpos.xy) & 3;\n"
    "    float dz = (float((q.x * 2 + q.y * 3) & 3) + float(((q.x ^ q.y) & 1) * 4)) / 8.0 - 0.4375;\n"
    "    return float4(clamp((c * vig + dz) / 255.0, 0.0, 1.0), uAlpha);\n"
    "}\n";

// hud.cpp kRemakeFgFs
const char* const kRemakeFgNeedles[] = {"uniform float uShadow;", "uniform float uAlpha;", nullptr};
const char* kRemakeFgFs =
    "float4 main(float2 vUV : TEXCOORD0, uniform sampler2D uTex, uniform float uAlpha, uniform float uShadow) : COLOR\n"
    "{\n"
    "    float4 t = tex2D(uTex, vUV);\n"
    "    return lerp(t, float4(0.0, 0.0, 0.0, t.a), uShadow) * uAlpha;\n"
    "}\n";

// gamma.cpp / crt.cpp: the full-screen triangle strip
const char* const kFullVsNeedles[] = {"gl_Position = vec4(c * 2.0 - 1.0, 0.0, 1.0);", nullptr};
const char* kFullVs = CG_HELPERS
    "void main(float aVid, out float4 oPos : POSITION)\n"
    "{\n" CG_QUAD
    "    oPos = float4(c * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";

// gamma.cpp kFs: the picture through the gamma (the source is the size of the target: vglViewport)
const char* const kGammaFsNeedles[] = {"uniform float uInv;", "uniform int uSrgb;", nullptr};
const char* kGammaFs =
    "float4 main(float4 wpos : WPOS, uniform sampler2D uSrc, uniform float uInv, uniform float uSrgb,\n"
    "            uniform float4 vglFrag, uniform float4 vglViewport) : COLOR\n"
    "{\n"
    "    float2 fc = float2(wpos.x, vglFrag.x * wpos.y + vglFrag.y);\n"
    "    float3 c = tex2D(uSrc, (fc - vglViewport.xy) / vglViewport.zw).rgb;\n"
    "    if (uSrgb > 0.5) c = lerp(c * 12.92, 1.055 * pow(c, float3(1.0 / 2.4)) - 0.055, step(float3(0.0031308), c));\n"
    "    return float4(pow(clamp(c, 0.0, 1.0), float3(uInv)), 1.0);\n"
    "}\n";

// gallery.cpp kBackVs / kBackFs
const char* const kGalleryVsNeedles[] = {"uniform vec4 uPos;", "uniform vec4 uUv;", nullptr};
const char* kGalleryVs = CG_HELPERS
    "void main(float aVid, uniform float4 uPos, uniform float4 uUv, out float4 oPos : POSITION, out float2 vUV : TEXCOORD0)\n"
    "{\n" CG_QUAD
    "    vUV = uUv.xy + float2(c.x, 1.0 - c.y) * uUv.zw;\n"
    "    oPos = float4(uPos.xy + c * uPos.zw, 0.0, 1.0);\n"
    "}\n";
const char* const kGalleryFsNeedles[] = {"uniform vec4 uArea;", "uniform vec3 uPanels;", nullptr};
const char* kGalleryFs = CG_HELPERS
    "float3 stage(float2 q, float3 uBase, float4 uShadow, float4 uStage)\n"
    "{\n"
    "    float mh = max(uStage.z, 1.0);\n"
    "    float2 w = float2((q.x - uStage.x) / (mh * 0.95), (q.y - (uStage.y + mh * 0.6)) / (mh * 0.95));\n"
    "    float wall = exp(-dot(w, w) * 1.3);\n"
    "    float3 col = uBase * 0.6 + float3(0.062, 0.056, 0.054) * wall;\n"
    "    float2 f = (q - uStage.xy) / float2(max(uShadow.z, 1.0) * 3.4, max(uShadow.w, 1.0) * 3.4);\n"
    "    col += float3(0.075, 0.068, 0.064) * exp(-dot(f, f) * 1.1);\n"
    "    if (uShadow.z > 0.0) {\n"
    "        float2 s = (q - uShadow.xy) / uShadow.zw;\n"
    "        col *= 1.0 - 0.8 * (1.0 - smoothstep(0.1, 1.0, length(s)));\n"
    "    }\n"
    "    int2 iq = int2(q) & 3;\n"
    "    col += (float((iq.x * 2 + iq.y * 3) & 3) / 4.0 - 0.375) / 255.0;\n"
    "    return max(col, float3(0.0));\n"
    "}\n"
    "float4 main(float2 vUV : TEXCOORD0, float4 wpos : WPOS, uniform float4 uArea, uniform float3 uBase,\n"
    "            uniform float4 uShadow, uniform float uMode, uniform sampler2D uTex, uniform float4 uStage,\n"
    "            uniform float3 uPanels, uniform float4 vglFrag) : COLOR\n"
    "{\n"
    "    float2 fc = float2(wpos.x, vglFrag.x * wpos.y + vglFrag.y);\n"
    "    float2 p = (fc - uArea.xy) / uArea.zw;\n"
    "    int mode = ri(uMode);\n"
    "    if (mode == 2) return tex2D(uTex, vUV);\n"
    "    if (mode == 3) return float4(stage(fc, uBase, uShadow, uStage), 1.0);\n"
    "    if (mode == 4) {\n"
    "        float d = uStage.y - fc.y;\n"
    "        float a = d <= 0.0 ? 1.0 : 1.0 - 0.3 * (1.0 - smoothstep(0.0, uStage.z * 0.45, d));\n"
    "        return float4(stage(fc, uBase, uShadow, uStage), a);\n"
    "    }\n"
    "    if (mode == 5) return float4(stage(fc, uBase, uShadow, uStage), uStage.w);\n"
    "    if (mode == 6) {\n"
    "        float2 q = (p - 0.5) * 2.0;\n"
    "        float a = smoothstep(0.6, 1.5, length(q)) * 0.6;\n"
    "        float x = fc.x, k = uArea.w * 0.1;\n"
    "        if (uPanels.x > 0.0) a = max(a, 0.38 * (1.0 - smoothstep(uPanels.x - k, uPanels.x + k * 1.6, x)));\n"
    "        if (uPanels.y < uArea.x + uArea.z) a = max(a, 0.42 * smoothstep(uPanels.y - k * 1.6, uPanels.y + k, x));\n"
    "        if (uPanels.z > 0.0) a = max(a, 0.55 * (1.0 - smoothstep(uPanels.z - k, uPanels.z + k * 0.5, fc.y)));\n"
    "        return float4(0.0, 0.0, 0.0, a);\n"
    "    }\n"
    "    if (mode == 1) {\n"
    "        float2 q = (p - 0.5) * 2.0;\n"
    "        return float4(0.0, 0.0, 0.0, smoothstep(0.55, 1.45, length(q)) * 0.65);\n"
    "    }\n"
    "    float2 c = p - float2(0.5, 0.56);\n"
    "    c.x *= uArea.z / uArea.w;\n"
    "    float spot = exp(-dot(c, c) * 3.2);\n"
    "    float3 col = uBase * (0.55 + 1.6 * spot) + float3(0.050, 0.046, 0.044) * spot;\n"
    "    if (uShadow.z > 0.0) {\n"
    "        float2 s = (fc - uShadow.xy) / uShadow.zw;\n"
    "        col *= 1.0 - 0.75 * (1.0 - smoothstep(0.15, 1.0, length(s)));\n"
    "    }\n"
    "    return float4(min(col, float3(1.0)), 1.0);\n"
    "}\n";

// ---- renderer.cpp: the world -------------------------------------------------------------------------------------
// The Vita's version of kVertexShader / kFragmentShader. Left out (render/gl_vita.cpp keeps them off): Draw Depth's
// Arcade Sort and key band (uSort, uHybrid: the polygons' sort keys from a texture buffer, gl_FragDepth), texture
// packs (uHasRepl), the debugging ids (uIdMode, uTie). Integer data arrive as floats: the vertex attributes
// unnormalised, the 16-bit palette textures as luminance + alpha bytes (gl_vita.cpp's upload). The texture arrays are
// a 2D atlas (vglAtlas). The "flat" varyings are interpolated: every vertex of a polygon carries the same values, so
// they are rounded back (ri) where they are used.

const char* const kWorldVsNeedles[] = {"uniform usampler2D uPalAnim;", "uniform int uSortItem;", nullptr};
const char* const kWorldAttribs[] = {"aPos", "aUV", "aNrm", "aRect", "aFlagsLayer", "aColor", "aPal", "aLodCoef", "aPlane", nullptr};
const char* kWorldVs = CG_HELPERS
    "int pal16(sampler2D s, int i)\n"
    "{\n"
    "    float4 t = tex2Dlod(s, float4((float(i) + 0.5) / 1024.0, 0.5, 0.0, 0.0));\n"
    "    return ri(t.r * 255.0) + ri(t.a * 255.0) * 256;\n"
    "}\n"
    "void main(float3 aPos, float2 aUV, float3 aNrm, float4 aRect, float2 aFlagsLayer, float4 aColor, float aPal,\n"
    "    float aLodCoef, float aPlane,\n"
    "    uniform sampler2D uPalAnim, uniform sampler2D uSetPal, uniform float uShading, uniform float uGrey,\n"
    "    uniform float4x4 uViewProj, uniform float3 uOffset, uniform float3x3 uRot, uniform float2 uUVScroll,\n"
    "    uniform float uDepthBias, uniform float3 uCamPos, uniform float uFloorY, uniform float uFloorPull,\n"
    "    uniform float uPush, uniform float uFlat, uniform float uBiasScale, uniform float uRainbow,\n"
    "    uniform float3 uBloodRgb, uniform float uRainbowPhase, uniform float4 uRainbowTable[90],\n"
    "    uniform float uRainbowGame, uniform float uRainbowSync, uniform float uPalOver, uniform float uBodyHue,\n"
    "    out float4 oPos : POSITION, out float4 vUvFl : TEXCOORD0, out float4 vRect : TEXCOORD1,\n"
    "    out float4 vColor : TEXCOORD2, out float4 vWorldLod : TEXCOORD3, out float4 vNrmPal : TEXCOORD4,\n"
    "    out float4 vRainW : TEXCOORD5)\n"
    "{\n"
    "    float3 world = mul(aPos, uRot) + uOffset;\n"
    "    float4 pos = mul(float4(world, 1.0), uViewProj);\n"
    "    int fl = ri(aFlagsLayer.x);\n"
    "    float layer = float((fl >> 13) & 3);\n"
    "    pos.z -= (uDepthBias + layer * 1e-5) * uBiasScale * pos.w;\n"
    "    float3 toCam = uCamPos - world;\n"
    "    float dist = length(toCam);\n"
    "    float pull = 0.0;\n"
    "    int floorPull = ri(uFloorPull);\n"
    "    bool m2 = uShading > 0.5;\n"
    "    if (floorPull != 0 && (world.y < uFloorY + 3.0 || floorPull == 3)) {\n"
    "        float w = floorPull == 3 ? 1.0 : clamp((uFloorY + 3.0 - world.y) / 1.5, 0.0, 1.0);\n"
    "        float dip = floorPull == 2 ? 0.3 : 2.2, cap = floorPull == 2 ? 3.0 : 14.0;\n"
    "        pull = min(dip / max(abs(toCam.y) / max(dist, 1e-6), 0.1), cap) * w;\n"
    "    } else if (floorPull == 2 && m2) {\n"
    "        float3 n = mul(aNrm, uRot);\n"
    "        float nl = length(n);\n"
    "        if (nl > 1e-3) pull = min(0.3 / max(abs(dot(toCam, n / nl)) / max(dist, 1e-6), 0.1), 3.0);\n"
    "    }\n"
    "    if (layer > 0.0) pull += layer * 0.05 * length(uRot[0]);\n"
    "    pull -= uPush;\n"
    "    if (pull != 0.0) {\n"
    "        float d = min(pull, dist * 0.5);\n"
    "        float4 q = mul(float4(world + toCam / max(dist, 1e-6) * d, 1.0), uViewProj);\n"
    "        pos.z = (q.z / q.w - (uDepthBias + layer * 1e-5) * uBiasScale) * pos.w;\n"
    "    }\n"
    "    float3 nrm = mul(aNrm, uRot);\n"
    "    if (m2) {\n"
    "        float3 c0 = uRot[0], c1 = uRot[1], c2 = uRot[2];\n"
    "        float sc = length(c0) * length(c1) * length(c2);\n"
    "        float m = max(length(c0), max(length(c1), length(c2)));\n"
    "        if (abs(dot(c0, cross(c1, c2))) <= 1e-3 * m * m * m) {\n"
    "            float3 g = aNrm.x * cross(c1, c2) + aNrm.y * cross(c2, c0) + aNrm.z * cross(c0, c1);\n"
    "            float gl = length(g);\n"
    "            nrm = gl > 1e-5 * pow(sc, 2.0 / 3.0) ? g / gl : float3(0.0);\n"
    "        }\n"
    "    }\n"
    "    int pal = ri(aPal);\n"
    "    float4 col = aColor;\n"
    "    int flat_ = ri(uFlat);\n"
    "    if (flat_ >= 0 && m2) {\n"
    "        pal = flat_;\n"
    "        fl = fl & ~31;\n"
    "    }\n"
    "    int rainbow = ri(uRainbow), sync = ri(uRainbowSync);\n"
    "    if (pal < 1024) {\n"
    "        if (m2) {\n"
    "            int b = pal16(uSetPal, pal);\n"
    "            col.rgb = float3(float(b & 31), float((b >> 5) & 31), float((b >> 10) & 31));\n"
    "            if (uGrey > 0.5 && (pal < 8 || pal >= 24)) {\n"
    "                int g = idiv(ri(col.r) + ri(col.g) + ri(col.b), 3) & 30;\n"
    "                col.rgb = float3(float(g));\n"
    "            }\n"
    "        }\n"
    "        int palIdx = sync >= 0 && rainbow != 0 && rainbow != 3 && pal == 1023 ? sync : pal;\n"
    "        int p = pal16(uPalAnim, palIdx);\n"
    "        int over = ri(uPalOver);\n"
    "        if (over != 0 && pal == 583) p = over;\n"
    "        if ((p & 0x8000) != 0) col.rgb = float3(float(p & 31), float((p >> 5) & 31), float((p >> 10) & 31));\n"
    "    }\n"
    "    float3 rain = float3(1.0);\n"
    "    float rainPal = 0.0;\n"
    "    if (rainbow == 3) rain = uBloodRgb;\n"
    "    else if (rainbow != 0) {\n"
    "        float h = uRainbowPhase + (rainbow == 1 ? dot(uOffset, float3(0.0043, 0.0029, 0.0061)) : 0.0);\n"
    "        if (uBodyHue >= 0.0 && uBodyHue < 1.0) h = uBodyHue;\n"
    "        else if (uBodyHue >= 2.0 && rainbow == 1) h = uRainbowPhase + frac(uBodyHue);\n"
    "        if (uRainbowGame > 0.5) {\n"
    "            float s = frac(h) * 90.0;\n"
    "            int i = imod(int(s), 90);\n"
    "            rain = lerp(uRainbowTable[i].xyz, uRainbowTable[i == 89 ? 0 : i + 1].xyz, s - floor(s));\n"
    "        } else\n"
    "            rain = clamp(abs(frac(h + float3(0.0, 2.0, 1.0) / 3.0) * 6.0 - 3.0) - 1.0, 0.0, 1.0);\n"
    "        if (m2 && pal == 1023 && uGrey < 0.5 && sync < 0) rainPal = 1.0;\n"
    "    }\n"
    "    oPos = pos;\n"
    "    vUvFl = float4(aUV + uUVScroll, float(fl), aFlagsLayer.y);\n"
    "    vRect = aRect;\n"
    "    vColor = col;\n"
    "    vWorldLod = float4(world, aLodCoef);\n"
    "    vNrmPal = float4(nrm, rainPal);\n"
    "    vRainW = float4(rain, pos.w);\n"
    "}\n";

const char* const kWorldFsNeedles[] = {"uniform sampler2DArray uLayers;", "uniform sampler2D uXlat;", nullptr};
const char* kWorldFs = CG_HELPERS
    "#define TEXTURED 1\n#define MIRRORU 2\n#define MIRRORV 4\n#define TRANSLUCENT 8\n#define CHECKER 16\n"
    "#define DOUBLESIDED 32\n#define HALFALPHA 64\n#define INSIDERECT 128\n"
    "int wrapCoord(int t, int size, bool mirror)\n"
    "{\n"
    "    if (mirror) { int p = 2 * size; int m = imod(t, p); return m < size ? m : p - 1 - m; }\n"
    "    return imod(t, size);\n"
    "}\n"
    // a texel of a layer of the atlas, nearest (texelFetch)
    "float4 atlasTexel(sampler2D s, float4 atlas, float4 inv, int x, int y, int layer)\n"
    "{\n"
    "    int cols = imax(ri(atlas.z), 1);\n"
    "    float2 p = float2(float(imod(layer, cols) * ri(atlas.x) + x), float(idiv(layer, cols) * ri(atlas.y) + y)) + 0.5;\n"
    "    return tex2D(s, p * inv.xy);\n"
    "}\n"
    // an arcade shade 0-15 at texel (x, y) of a layer: the loader packs two a byte (x even low, x odd high; the layer
    // half as wide: assets/arcade_loader.cpp)
    "float shadeAt(sampler2D s, float4 atlas, float4 inv, int x, int y, int layer)\n"
    "{\n"
    "    float b = floor(atlasTexel(s, atlas, inv, x >> 1, y, layer).r * 255.0 + 0.5);\n"
    "    float hi = floor(b / 16.0);\n"
    "    return (x & 1) != 0 ? hi : b - hi * 16.0;\n"
    "}\n"
    // a layer's picture at t (0..1 over the layer, repeated), filtered by the texture's own filter (texture())
    "float4 atlasSample(sampler2D s, float4 atlas, float4 inv, float2 t, int layer)\n"
    "{\n"
    "    int cols = imax(ri(atlas.z), 1);\n"
    "    float2 tile = atlas.xy;\n"
    "    float2 base = float2(float(imod(layer, cols)), float(idiv(layer, cols))) * tile;\n"
    "    float2 p = base + clamp(frac(t) * tile, float2(0.5), tile - 0.5);\n"
    "    return tex2D(s, p * inv.xy);\n"
    "}\n"
    // one mip level of Model 2's bilinear filter: x the shade, y the cover (texels that are not the clear colour 15);
    // a function called twice rather than a loop over arrays, which the compiler put in the thread buffer
    "float2 bilinLevel(sampler2D s, float4 atlas, float4 inv, float2 uv, int4 rect, int fl, int LL, int sheet, bool mirU, bool mirV)\n"
    "{\n"
    "    float2 p = uv / float(1 << LL) - 0.5;\n"
    "    if ((fl & INSIDERECT) != 0) p = clamp(p, float2(0.0), float2(rect.z >> LL, rect.w >> LL) - 1.0);\n"
    "    int2 i = int2(floor(p));\n"
    "    float2 f = p - floor(p);\n"
    "    int ox = ((rect.x - 2048) >> LL) & 2047, oy = ((rect.y - 1024) >> LL) & 1023;\n"
    "    int w = rect.z >> LL, h = rect.w >> LL;\n"
    "    int x0 = wrapCoord(i.x, w, mirU), x1 = wrapCoord(i.x + 1, w, mirU);\n"
    "    int y0 = wrapCoord(i.y, h, mirV), y1 = wrapCoord(i.y + 1, h, mirV);\n"
    "    int lay = sheet ^ (LL & 1);\n"
    "    float s00 = shadeAt(s, atlas, inv, ox + x0, oy + y0, lay);\n"
    "    float s10 = shadeAt(s, atlas, inv, ox + x1, oy + y0, lay);\n"
    "    float s01 = shadeAt(s, atlas, inv, ox + x0, oy + y1, lay);\n"
    "    float s11 = shadeAt(s, atlas, inv, ox + x1, oy + y1, lay);\n"
    "    float cov = lerp(lerp(float(s00 != 15.0), float(s10 != 15.0), f.x), lerp(float(s01 != 15.0), float(s11 != 15.0), f.x), f.y);\n"
    "    return float2(lerp(lerp(s00, s10, f.x), lerp(s01, s11, f.x), f.y), cov);\n"
    "}\n"
    "float4 main(float4 vUvFl : TEXCOORD0, float4 vRect : TEXCOORD1, float4 vColor : TEXCOORD2,\n"
    "    float4 vWorldLod : TEXCOORD3, float4 vNrmPal : TEXCOORD4, float4 vRainW : TEXCOORD5, float4 wpos : WPOS,\n"
    "    uniform float uPcTint, uniform float uRainbow, uniform float uBodyHue, uniform int uBloodRows,\n"
    "    uniform float uShading, uniform sampler2D uLayers, uniform sampler2D uLuma, uniform sampler2D uXlat,\n"
    "    uniform float uLighting, uniform float3 uLightDir, uniform float uAmbient, uniform float uFilter,\n"
    "    uniform float uTransp, uniform float3 uCamPos, uniform float uM2Gamma, uniform float uM2Black,\n"
    "    uniform float uM2Known, uniform float3 uM2Light, uniform float4 uM2Diffuse[8], uniform float4 uM2Ambient[8],\n"
    "    uniform float4 uM2SpecScale[8], uniform float4 uM2SpecCtl[8], uniform float3 uCamFwd, uniform float uClampUV,\n"
    "    uniform float uPcCullSign, uniform float uCull, uniform float uMip, uniform float uFade, uniform float uSideOnly,\n"
    "    uniform float2 uSideClip, uniform float uRamp, uniform float4 uRampStops[5], uniform float uGrey,\n"
    "    uniform float4 uSepia[64], uniform float uPrepass, uniform float4 vglAtlas, uniform float4 vglAtlasInv) : COLOR\n"
    "{\n"
    "    float2 uv = vUvFl.xy;\n"
    "    int fl = ri(vUvFl.z), fy = ri(vUvFl.w);\n"
    "    int4 rect = int4(ri(vRect.x), ri(vRect.y), ri(vRect.z), ri(vRect.w));\n"
    "    float3 world = vWorldLod.xyz;\n"
    "    int lodCoef = ri(vWorldLod.w);\n"
    "    float3 nrm = vNrmPal.xyz;\n"
    "    float3 rain = vRainW.rgb;\n"
    "    float z = vRainW.w;\n"
    "    bool mirU = (fl & MIRRORU) != 0, mirV = (fl & MIRRORV) != 0;\n"
    "    if ((fl & CHECKER) != 0 && ((int(wpos.x) + int(wpos.y)) & 1) != 0) discard;\n"
    "    if (uSideOnly > 0.5 && abs(wpos.x - uSideClip.x) < uSideClip.y) discard;\n"
    "    float lf = 1.0;\n"
    "    if (uLighting > 0.5 && dot(nrm, nrm) >= 0.01) lf = uAmbient + (1.0 - uAmbient) * abs(dot(normalize(nrm), uLightDir));\n"
    "    float4 o;\n"
    "    if (uShading > 0.5) {\n"
    "        if (uCull > 0.5 && (fl & DOUBLESIDED) == 0 && dot(nrm, world - uCamPos) < 0.0) discard;\n"
    "        float polyLuma = 255.0 * lf;\n"
    "        if (uM2Known > 0.5 && uLighting > 0.5) {\n"
    "            int pi = (fl >> 8) & 31;\n"
    "            float dotl = dot(nrm, uM2Light), dotp = dot(nrm, world - uCamPos);\n"
    "            float l = dotl * dotp < 0.0 ? 0.0 : abs(dotl);\n"
    "            float spec = 0.0;\n"
    "            int ctl = ri(pick4(uM2SpecCtl[pi >> 2], pi & 3));\n"
    "            if (ctl != 0) {\n"
    "                spec = max(dot(2.0 * dotl * nrm - uM2Light, uCamFwd), 0.0);\n"
    "                if ((ctl >> 1) != 0) spec *= spec;\n"
    "                if ((ctl >> 2) != 0) spec *= spec;\n"
    "                if (((ctl + 1) >> 3) != 0) spec *= spec;\n"
    "                spec *= pick4(uM2SpecScale[pi >> 2], pi & 3);\n"
    "            }\n"
    "            polyLuma = floor(clamp(l * pick4(uM2Diffuse[pi >> 2], pi & 3) + pick4(uM2Ambient[pi >> 2], pi & 3) + spec, 0.0, 255.0));\n"
    "        }\n"
    "        float shade = 15.0;\n"
    "        if ((fl & TEXTURED) != 0) {\n"
    "            bool translucent = (fl & TRANSLUCENT) != 0;\n"
    "            int sheet = fy & 1;\n"
    "            if (uFilter > 0.5) {\n"
    // Model 2's mip level per pixel (MAME draw_scanline_tex), bilinear in it and blended with the next; the Vita
    // leaves out the microtexture and the Clean Edges / Dithered cuts (Smooth's half-cover cut for all)
    "                int maxLevel = imax(ri(log2(float(imin(rect.z, rect.w)))) - 1, 0);\n"
    "                float coef = (lodCoef & 31) < 31 ? 350.725 * pow(0.70710678, float(lodCoef & 15)) : 0.0;\n"
    "                float dist = coef * 4.0 * abs(dot(nrm, world - uCamPos));\n"
    "                float lod = uMip > 0.5 ? (dist > 0.0 ? 2.0 * log2(z) - log2(dist) : 100.0) : 0.0;\n"
    "                int L = iclamp(int(floor(lod)), 0, maxLevel);\n"
    "                float a = 0.0;\n"
    "                float2 s0 = bilinLevel(uLayers, vglAtlas, vglAtlasInv, uv, rect, fl, imin(L, maxLevel), sheet, mirU, mirV);\n"
    "                shade = s0.x;\n"
    "                a = s0.y;\n"
    "                if (lod > 0.0 && L < maxLevel) {\n"
    "                    float2 s1 = bilinLevel(uLayers, vglAtlas, vglAtlasInv, uv, rect, fl, imin(L + 1, maxLevel), sheet, mirU, mirV);\n"
    "                    float fr = frac(lod);\n"
    "                    shade = lerp(s0.x, s1.x, fr);\n"
    "                    a = lerp(s0.y, s1.y, fr);\n"
    "                }\n"
    "                if (translucent && a < 0.5) discard;\n"
    "            } else {\n"
    "                int2 t = int2(floor(uv));\n"
    "                int x = wrapCoord(t.x, rect.z, mirU), y = wrapCoord(t.y, rect.w, mirV);\n"
    "                int ox = (rect.x - 2048) & 2047, oy = (rect.y - 1024) & 1023;\n"
    "                shade = shadeAt(uLayers, vglAtlas, vglAtlasInv, ox + x, oy + y, sheet);\n"
    "                if (translucent && shade == 15.0) discard;\n"
    "            }\n"
    "        }\n"
    "        if (uPrepass > 0.5) return float4(0.0);\n"
    "        int b;\n"
    "        if ((fl & TEXTURED) != 0) {\n"
    "            int idx = ri(vColor.w) * 128 + int(shade * 8.0);\n"
    "            float lum = floor(tex2D(uLuma, (float2(float(idx & 127), float(idx >> 7)) + 0.5) / 128.0).r * 255.0 + 0.5);\n"
    "            b = imin(int(lum * polyLuma / 256.0), 63);\n"
    "        } else {\n"
    "            b = int(polyLuma) >> 2;\n"
    "        }\n"
    "        int3 base = int3(ri(vColor.r), ri(vColor.g), ri(vColor.b));\n"
    "        float bx = (float(b) + 0.5) / 256.0;\n"
    "        o = float4(tex2D(uXlat, float2(bx, (float(base.r) + 0.5) / 96.0)).r,\n"
    "                   tex2D(uXlat, float2(bx, (float(32 + base.g) + 0.5) / 96.0)).r,\n"
    "                   tex2D(uXlat, float2(bx, (float(64 + base.b) + 0.5) / 96.0)).r, 1.0);\n"
    "        int rainbow = ri(uRainbow);\n"
    "        if (vNrmPal.w > 0.5) {\n"
    "            float lo0 = tex2D(uXlat, float2(bx, 0.5 / 96.0)).r, hi0 = tex2D(uXlat, float2(bx, 31.5 / 96.0)).r;\n"
    "            float lo1 = tex2D(uXlat, float2(bx, 32.5 / 96.0)).r, hi1 = tex2D(uXlat, float2(bx, 63.5 / 96.0)).r;\n"
    "            float lo2 = tex2D(uXlat, float2(bx, 64.5 / 96.0)).r, hi2 = tex2D(uXlat, float2(bx, 95.5 / 96.0)).r;\n"
    "            o.rgb = float3(lo0, lo1, lo2) + (float3(hi0, hi1, hi2) - float3(lo0, lo1, lo2)) * rain;\n"
    "        }\n"
    "        int bloodRows = 0;\n"
    "        if ((rainbow == 1 || rainbow == 2) && uBloodRows != 0 && uGrey < 0.5 && uBodyHue < 6.0) {\n"
    "            float top = max(max(rain.r, rain.g), max(rain.b, 1e-3));\n"
    "            float3 t = o.rgb;\n"
    "            for (int c = 0; c < 3; ++c) {\n"
    "                int rw = c == 0 ? base.r : c == 1 ? base.g : base.b;\n"
    "                if (rw < 32 && ((uBloodRows >> rw) & 1) != 0) {\n"
    "                    float x0 = tex2D(uXlat, float2(bx, (float(rw) + 0.5) / 96.0)).r;\n"
    "                    float x1 = tex2D(uXlat, float2(bx, (float(32 + rw) + 0.5) / 96.0)).r;\n"
    "                    float x2 = tex2D(uXlat, float2(bx, (float(64 + rw) + 0.5) / 96.0)).r;\n"
    "                    float lo = min(x0, min(x1, x2)), hi = max(x0, max(x1, x2));\n"
    "                    float rc = c == 0 ? rain.r : c == 1 ? rain.g : rain.b;\n"
    "                    float v = (lo + (hi - lo) * rc / top) * top;\n"
    "                    if (c == 0) t.r = v; else if (c == 1) t.g = v; else t.b = v;\n"
    "                    ++bloodRows;\n"
    "                }\n"
    "            }\n"
    "            o.rgb = t;\n"
    "        }\n"
    "        if (uGrey > 0.5) {\n"
    "            float3 sep = o.rgb;\n"
    "            for (int c = 0; c < 3; ++c) {\n"
    "                int bc = c == 0 ? base.r : c == 1 ? base.g : base.b;\n"
    "                int s = 0;\n"
    "                for (int k = 0; k < 3; ++k) s += ri(tex2D(uXlat, float2(bx, (float(k * 32 + bc) + 0.5) / 96.0)).r * 255.0);\n"
    "                float3 sp = uSepia[iclamp(idiv(s, 3) >> 2, 0, 63)].xyz;\n"
    "                if (c == 0) sep.r = sp.r; else if (c == 1) sep.g = sp.g; else sep.b = sp.b;\n"
    "            }\n"
    "            o.rgb = sep;\n"
    "        }\n"
    "        int gam = ri(uM2Gamma);\n"
    "        if (gam == 1) o.rgb = max((floor(o.rgb * 255.0 + 0.5) - 64.0) / 191.0, 0.0);\n"
    "        else if (gam == 2) o.rgb = max((floor(o.rgb * 255.0 + 0.5) - uM2Black) / (255.0 - uM2Black), 0.0);\n"
    "        if (rainbow != 0 && uBodyHue >= 0.0 && uBodyHue < 4.0 && uGrey < 0.5 && bloodRows < 3) {\n"
    "            float3 c = o.rgb;\n"
    "            float m = max(c.g, c.b);\n"
    "            float s = (c.r - m) / max(c.r, 1e-3);\n"
    "            float w = smoothstep(0.55, 0.75, s) * step(0.06, c.r) * (1.0 - smoothstep(0.15, 0.3, abs(c.g - c.b) / max(c.r, 1e-3)));\n"
    "            o.rgb = lerp(c, float3(m) + (c.r - m) * rain, w);\n"
    "        }\n"
    "        o.rgb *= uFade;\n"
    "    } else {\n"
    "        if (uCull > 0.5 && (fl & DOUBLESIDED) == 0 && uPcCullSign * dot(nrm, world - uCamPos) < 0.0) discard;\n"
    "        if (uClampUV < 0.5 && z > 4000.0) discard;\n"
    "        float4 c;\n"
    "        if ((fl & TEXTURED) != 0) {\n"
    "            float2 sz = float2(rect.zw);\n"
    "            if (uClampUV > 0.5) c = atlasSample(uLayers, vglAtlas, vglAtlasInv, clamp(uv, float2(0.5), sz - 0.5) / sz, fy);\n"
    "            else c = atlasSample(uLayers, vglAtlas, vglAtlasInv, uv / sz, fy);\n"
    "            if (c.a < 0.5) discard;\n"
    "            int rainbow = ri(uRainbow);\n"
    "            if (rainbow != 0 && rainbow != 3 && c.a > 0.95 && c.a < 0.999) c.rgb = lerp(c.rgb, c.rgb * rain, clamp((1.0 - c.a) * 51.0, 0.0, 1.0));\n"
    "            int tint = ri(uPcTint);\n"
    "            if (tint != 0)\n"
    "                c.rgb = float3(float(tint & 31), float((tint >> 5) & 31), float((tint >> 10) & 31)) / 31.0 * max(c.r, max(c.g, c.b));\n"
    "        } else {\n"
    "            c = vColor / 255.0;\n"
    "        }\n"
    "        if (uPrepass > 0.5) return float4(0.0);\n"
    "        if (uGrey > 0.5) {\n"
    "            int L = int(floor((c.r + c.g + c.b) * 255.0 / 3.0 + 0.5));\n"
    "            c.rgb = uSepia[iclamp(L >> 2, 0, 63)].xyz;\n"
    "        }\n"
    "        o = float4(c.rgb, ((fl & HALFALPHA) != 0 ? 127.0 / 255.0 : 1.0) * uFade);\n"
    "    }\n"
    "    int ramp = ri(uRamp);\n"
    "    if (ramp >= 0) {\n"
    "        float t = clamp(0.5 * dot(o.rgb, float3(0.299, 0.587, 0.114)) + 0.5 * max(o.r, max(o.g, o.b)), 0.0, 1.0) * 4.0;\n"
    "        int k = imin(3, int(t));\n"
    "        o.rgb = lerp(uRampStops[k].xyz, uRampStops[k + 1].xyz, t - float(k));\n"
    "    }\n"
    "    return o;\n"
    "}\n";

// The console's default world programs (util/vita_app.cpp: wfs_full.txt for kWorldVs / kWorldFs, wfs_flat.txt for
// kWorldFlatFs). With kWorldFs (~24 KB compiled) the GPU took 300-500 ms a frame for 11 draws, with the polygons' colour
// alone 1 ms: the cost is the fragment program's length. The lean pair works out in the vertex program what is the same
// over a polygon (the light, the flags, the colour table rows, the texture's place in the atlas and its repeat; arcade
// back faces dropped there, every vertex of a polygon has the polygon's normal), so the fragment program has floats and
// three texture reads. It keeps the arcade's nearest shade, the luma and colour tables, the simple light, the gamma and
// the fade; it leaves out the filter, the colour ramp and Rainbow Blood. (2026-12-22: Model 2's light table and specular are in, worked out in the vertex program.)
// Per pixel, for a textured arcade polygon: the texel's place (the repeat or mirror as one period from the vertex
// program), the packed byte of two shades, then uLuma2 (Renderer's GpuSet::luma2, 512 x 128: x the byte x 2 + which
// half, y the luma curve) gives the shade's luma and whether it is the see-through 15, so the shade is never unpacked
// here; then one read of the renderer's colour table (uColTab, 64 x 1040: x the luma times the light, y the palette
// entry), whose texels have the board's curves, the grey look and the gamma in them; the fade is a multiply.
// kWorldVs with these extra uniforms, and this end in place of its outputs (leanWorldVs below)
const char* kWorldLeanVsUniforms =
    "    uniform float uLighting, uniform float3 uLightDir, uniform float uAmbient, uniform float uCull,\n"
    "    uniform float uPcCullSign, uniform float4 uAtlasV, uniform float4 uAtlasInvV,\n"
    "    uniform float uM2Known, uniform float3 uM2Light, uniform float4 uM2Diffuse[8], uniform float4 uM2Ambient[8],\n"
    "    uniform float4 uM2SpecScale[8], uniform float4 uM2SpecCtl[8], uniform float3 uCamFwd,\n"
    "    uniform float uOverRow,\n";
const char* kWorldLeanVsColour =
    "    float tabRow = 0.0;\n"
    "    if (m2) {\n"
    "        tabRow = float(sync >= 0 && rainbow != 0 && rainbow != 3 && pal == 1023 ? sync : pal);\n"
    "        if (uOverRow > 0.5 && pal == 583) tabRow = uOverRow;\n"
    "    } else if (pal < 1024) {\n"
    "        int p = pal16(uPalAnim, pal);\n"
    "        if ((p & 0x8000) != 0) col.rgb = float3(float(p & 31), float((p >> 5) & 31), float((p >> 10) & 31));\n"
    "    }\n";
const char* kWorldLeanVsTail =
    "    oPos = pos;\n"
    "    float nn = dot(nrm, nrm);\n"
    "    float lf = uLighting > 0.5 && nn >= 0.01 ? uAmbient + (1.0 - uAmbient) * abs(dot(nrm, uLightDir)) * rsqrt(nn) : 1.0;\n"
    // which side of the polygon the camera is on, from one point of its plane (arcade: aPlane, its first corner along the
    // normal, assets/arcade_loader.cpp), so its corners get the same answer. From each corner's own place they disagreed now and then (a
    // polygon seen edge-on, by the rounding; one of a generated skin, bent by its moved corners), and a triangle with one
    // corner dropped was stretched to the screen's middle for a frame
    "    float facing = dot(nrm, (m2 ? mul(aNrm * aPlane, uRot) + uOffset : world) - uCamPos);\n"
    "    bool cull = uCull > 0.5 && (fl & 32) == 0 && (m2 ? facing : uPcCullSign * facing) < 0.0;\n"
    "    if (cull && m2) oPos = float4(0.0, 0.0, -2.0, 1.0);\n"
    // Model 2's light table (MAME geo_parse_*, as kWorldFs has it per pixel): every vertex of a polygon has the
    // polygon's normal, so it is the same here. Without it the sky's faces, all 255 in the arcade, were each lit by
    // their direction: the dome showed as a box
    "    float luma = 255.0 * lf;\n"
    "    if (m2 && uM2Known > 0.5 && uLighting > 0.5) {\n"
    "        int pi = (fl >> 8) & 31;\n"
    "        int pq = pi >> 2, pr = pi & 3;\n"
    "        float4 pick = float4(pr == 0 ? 1.0 : 0.0, pr == 1 ? 1.0 : 0.0, pr == 2 ? 1.0 : 0.0, pr == 3 ? 1.0 : 0.0);\n"
    "        float dotl = dot(nrm, uM2Light);\n"
    "        float l = dotl * facing < 0.0 ? 0.0 : abs(dotl);\n"
    "        float spec = 0.0;\n"
    "        int ctl = ri(dot(uM2SpecCtl[pq], pick));\n"
    "        if (ctl != 0) {\n"
    "            spec = max(dot(2.0 * dotl * nrm - uM2Light, uCamFwd), 0.0);\n"
    "            if ((ctl >> 1) != 0) spec *= spec;\n"
    "            if ((ctl >> 2) != 0) spec *= spec;\n"
    "            if (((ctl + 1) >> 3) != 0) spec *= spec;\n"
    "            spec *= dot(uM2SpecScale[pq], pick);\n"
    "        }\n"
    "        luma = floor(clamp(l * dot(uM2Diffuse[pq], pick) + dot(uM2Ambient[pq], pick) + spec, 0.0, 255.0));\n"
    "    }\n"
    "    int4 rect = int4(ri(aRect.x), ri(aRect.y), ri(aRect.z), ri(aRect.w));\n"
    "    float lay = m2 ? float(ri(aFlagsLayer.y) & 1) : aFlagsLayer.y;\n"
    "    float2 sz = float2(rect.zw);\n"
    // the repeat's period: the texture's size, twice that where it is mirrored (the second half read backwards)
    "    float2 period = float2((fl & 2) != 0 ? 2.0 * sz.x : sz.x, (fl & 4) != 0 ? 2.0 * sz.y : sz.y);\n"
    "    float2 sheetOff = float2(float((rect.x - 2048) & 2047), float((rect.y - 1024) & 1023));\n"
    "    float cols = max(floor(uAtlasV.z + 0.5), 1.0);\n"
    "    float ty = floor((lay + 0.5) / cols);\n"
    "    float2 tile = float2((lay - ty * cols) * uAtlasV.x, ty * uAtlasV.y);\n"
    "    bool textured = (fl & 1) != 0;\n"
    "    float b0 = floor(floor(luma) / 4.0);\n"
    // (the light + 0.01: a whole number times the shade's luma must not fall under it by the interpolation's rounding)
    "    vUvFl = float4(aUV + uUVScroll, period);\n"
    "    vRect = float4(1.0 / max(period, float2(1.0)), sz);\n"
    "    vColor = float4((tabRow + 0.5) / 1040.0, 0.0, 0.0, (floor(col.w + 0.5) + 0.5) / 128.0);\n"
    "    vWorldLod = float4(m2 ? (tile + float2(0.0, sheetOff.y) + 0.5) * uAtlasInvV.xy : tile * uAtlasInvV.xy, sheetOff.x,\n"
    "                       textured ? (luma + 0.01) * (255.0 / 16384.0) : (b0 + 0.5) / 64.0);\n"
    "    vNrmPal = float4(textured ? 1.0 : 0.0, (fl & 8) != 0 ? 1.0 : 0.0, (fl & 16) != 0 ? 1.0 : 0.0,\n"
    "                     (fl & 64) != 0 ? 127.0 / 255.0 : 1.0);\n"
    "    vRainW = float4(col.rgb / 255.0, cull && !m2 ? 1.0 : 0.0);\n"
    "}\n";
// (no "row", "column" or other words of the console's Cg as names: "row" stopped one compiling)
// the lean vertex program's outputs: TEXCOORD0 uv, the repeat's period; 1 one over the period, the texture's size;
// 2 the colour table's row and the luma curve's row (x, w), as texture y; 3 the texture's start in the atlas (atlas
// 0..1; arcade: the texel's centre, its sheet's y offset in), the sheet's x offset (texels, before the halving), the
// light x 255 / 16384 (untextured: the colour tables' column); 4 textured, see-through 15, checker, the alpha; 5 the PC colour,
// a PC back face
const char* kWorldLeanFs =
    "float4 main(float4 v0 : TEXCOORD0, float4 v1 : TEXCOORD1, float4 v2 : TEXCOORD2, float4 v3 : TEXCOORD3,\n"
    "    float4 v4 : TEXCOORD4, float4 v5 : TEXCOORD5, float4 wpos : WPOS,\n"
    "    uniform float uShading, uniform sampler2D uLayers, uniform sampler2D uLuma2, uniform sampler2D uColTab,\n"
    "    uniform float uClampUV, uniform float uFade,\n"
    "    uniform float4 vglAtlas, uniform float4 vglAtlasInv) : COLOR\n"
    "{\n"
    "    if (v4.z > 0.5 && frac((floor(wpos.x) + floor(wpos.y)) * 0.5) > 0.25) discard;\n"
    "    float4 o;\n"
    "    if (uShading > 0.5) {\n"
    "        float bx = v3.w;\n"
    "        if (v4.x > 0.5) {\n"
    "            float2 t = floor(v0.xy);\n"
    "            float2 m = t - v0.zw * floor((t + 0.5) * v1.xy);\n"
    "            m = float2(m.x < v1.z ? m.x : v0.z - 1.0 - m.x, m.y < v1.w ? m.y : v0.w - 1.0 - m.y);\n"
    "            float qx = m.x + v3.z;\n"
    "            float hx = floor((qx + 0.5) * 0.5);\n"
    "            float pk = tex2D(uLayers, v3.xy + float2(hx, m.y) * vglAtlasInv.xy).r;\n"
    "            float4 L = tex2D(uLuma2, float2(pk * (510.0 / 512.0) + (qx - 2.0 * hx + 0.5) / 512.0, v2.w));\n"
    "            if (v4.y > 0.5 && L.g > 0.5) discard;\n"
    // (the shade's luma, 0-63, times the light / 256: under 63 always; the table's nearest texel is its floor)
    "            bx = L.r * v3.w;\n"
    "        }\n"
    // (Renderer::colourTable: the base colour's curves at this light, the grey look, the gamma)
    "        o = float4(tex2D(uColTab, float2(bx, v2.x)).rgb * uFade, 1.0);\n"
    "    } else {\n"
    "        if (v5.w > 0.5) discard;\n"
    "        float3 c = v5.rgb;\n"
    "        if (v4.x > 0.5) {\n"
    "            float2 sz = v1.zw;\n"
    "            float2 t = uClampUV > 0.5 ? clamp(v0.xy, float2(0.5), sz - 0.5) / sz : v0.xy / sz;\n"
    "            float4 tc = tex2D(uLayers, v3.xy + clamp(frac(t) * vglAtlas.xy, float2(0.5), vglAtlas.xy - 0.5) * vglAtlasInv.xy);\n"
    "            if (tc.a < 0.5) discard;\n"
    "            c = tc.rgb;\n"
    "        }\n"
    "        o = float4(c, v4.w * uFade);\n"
    "    }\n"
    "    return o;\n"
    "}\n";

// ---- the arcade polygons' own pair (Renderer::drawArc) -------------------------------------------------------------
// What the lean pair above does for a Model 2 polygon, with everything that is the same over a polygon or an object
// taken out: the polygons' parts are in a vertex of their own (Renderer::ArcVertex, made when a model is sent), the
// objects' are worked out on the CPU (uI, Renderer::drawArc), and the shades come from the GPU's own 4-bit palette
// textures (render/gl_vita.cpp boundAsP4), not taken out of their byte here. The GPU's time was the frame's limit on the
// console, and it went with the programs' length.
//   aUV     the texture coordinates in repeats (a mirrored texture: one there and back)
//   aRect   the texture's first texel in the atlas; the repeat (texels)
//   aBits   1 mirrored / 2 not, across and down; the coplanar layer 0-3; double-sided
//   aCol    the light parameter 0-31; the luma curve (128: none, the light alone); 1 textured; 1 see-through 15 + 2 checker
//   uI      see Renderer::drawArc
const char* const kArcVsNeedles[] = {"//vita: arcade vs", nullptr};
const char* const kArcFsNeedles[] = {"//vita: arcade fs", nullptr};
const char* const kPcFsNeedles[] = {"//vita: pc fs", nullptr};
const char* const kPcCutNeedles[] = {"//vita: pc cut fs", nullptr};
const char* const kArcCutNeedles[] = {"//vita: arcade cut fs", nullptr};
const char* const kArcAttribs[] = {"aPos", "aUV", "aNrm", "aRect", "aBits", "aCol", "aPal", "aPlane",
                                   "aKeyA", "aKeyB", "aKeyC", nullptr};
const char* kArcVs =
    "void main(float3 aPos, float2 aUV, float3 aNrm, float4 aRect, float4 aBits, float4 aCol, float aPal, float aPlane,\n"
    "    float4 aKeyA, float4 aKeyB, float4 aKeyC,\n"
    "    uniform float4 uI[20], uniform float4 uM2[32],\n"
    "    out float4 oPos : POSITION, out float4 v0 : TEXCOORD0, out float4 v1 : TEXCOORD1, out float4 v2 : TEXCOORD2)\n"
    "{\n"
    "    float4 p = float4(aPos, 1.0);\n"
    "    float4 pos = float4(dot(uI[0], p), dot(uI[1], p), dot(uI[2], p), dot(uI[3], p));\n"
    "    float3 nrm = float3(dot(uI[7].xyz, aNrm), dot(uI[8].xyz, aNrm), dot(uI[9].xyz, aNrm));\n"
    // (a squashed object, the shadows: the normal's length is not the polygon's)
    "    if (uI[7].w > 0.0) {\n"
    "        float nn = dot(nrm, nrm);\n"
    "        nrm = nn > uI[7].w ? nrm * rsqrt(nn) : float3(0.0, 0.0, 0.0);\n"
    "    }\n"
    "    float3 on = aNrm * aPlane;\n"
    "    float facing = dot(nrm, float3(dot(uI[4].xyz, on), dot(uI[5].xyz, on), dot(uI[6].xyz, on)) + uI[10].xyz);\n"
    // nearer or farther along the line of sight: the coplanar layers, the floor's objects, a push. A point moved
    // toward the eye to k of its way has the depth z + c (1 / k - 1), c the eye's own clip z
    "    float layer = aBits.z;\n"
    "    float dist = max(length(pos.xyw * uI[11].xyz), 0.000001);\n"
    "    float pull = 0.0;\n"
    // (a creature's polygon with a sort key, below: its standing feet 5.5 units at most, see renderer.cpp KEY_BAND_FLAT)
    "    float keyed = uI[18].z > 0.0 ? aKeyB.w : 0.0;\n"
    "    float rule = uI[13].x;\n"
    "    if (rule > 0.5) {\n"
    "        float wy = dot(uI[5], p) + uI[10].w;\n"
    "        float low = uI[13].y + 3.0;\n"
    "        if (wy < low || rule > 2.5) {\n"
    "            float w = rule > 2.5 ? 1.0 : clamp((low - wy) / 1.5, 0.0, 1.0);\n"
    "            pull = min(uI[13].z / max(abs(dot(uI[5], p)) / dist, 0.1), uI[13].w) * w;\n"
    "        } else if (rule > 1.5) {\n"
    "            float nn = dot(nrm, nrm);\n"
    "            if (nn > 0.000001) pull = min(0.3 / max(abs(facing) * rsqrt(nn) / dist, 0.1), 3.0);\n"
    "        }\n"
    "    }\n"
    "    if (keyed > 0.5) pull = rule < 1.5 ? min(pull, 5.5) : pull;\n"
    "    pull += layer * uI[11].w - uI[12].x;\n"
    "    float k = 1.0 - min(pull, dist * 0.5) / dist;\n"
    "    float nearer = (uI[12].z + layer * uI[12].w) * pos.w;\n"
    "    pos.z += uI[12].y * (1.0 / k - 1.0) - nearer;\n"
    // Model 2 sorts whole polygons, each at its nearest or farthest corner, and its creatures are built for it: a limb's
    // end lies inside the next part, and shows through it with a depth a pixel. So a creature's polygons are drawn at
    // those keys as far as the band allows, as renderer.cpp's KEY_BAND_FLAT (the same rule, to be tried on a PC): the key
    // rounded as the board's, equal ones apart by their order, one share of the way that moves no corner past the band
    "    if (keyed > 0.5) {\n"
    "        float3 toW = uI[3].xyz * (aKeyA.w / 524272.0);\n"
    "        float4 cz = float4(0.0, dot(toW, aKeyA.xyz), dot(toW, aKeyB.xyz), dot(toW, aKeyC.xyz)) + pos.w;\n"
    "        float lo = min(min(cz.x, cz.y), min(cz.z, cz.w)), hi = max(max(cz.x, cz.y), max(cz.z, cz.w));\n"
    "        if (lo > 0.001) {\n"
    "            float kz = keyed < 1.5 ? lo : hi;\n"
    "            if (kz >= 4.0) {\n"
    "                float ex = exp2(floor(log2(kz)));\n"
    "                float st = ex / 4096.0;\n"
    "                float tie = (uI[19].w + aKeyC.w / 256.0) / 128.0;\n"
    "                kz = floor((kz - ex) / st + 0.5) * st + ex - 0.5 * st + st * (1.0 - tie) * 0.98;\n"
    "            }\n"
    "            float ik = keyed > 2.5 ? 0.0 : 1.0 / kz;\n"
    "            float f = min(1.0, min(uI[18].z / max(hi * ik - 1.0, 0.000001), uI[18].w / max(1.0 - lo * ik, 0.000001)));\n"
    "            float iw = 1.0 / pos.w;\n"
    "            float depth = 1.0 / (iw + (ik - iw) * f) + pos.w * (k - 1.0);\n"
    "            pos.z = (uI[19].z + uI[12].y / max(depth, 0.001)) * pos.w - nearer;\n"
    "        }\n"
    "    }\n"
    "    if (facing < 0.0 && aBits.w < uI[19].x) pos = float4(0.0, 0.0, -2.0, 1.0);\n"
    "    oPos = pos;\n"
    // Model 2's light table (MAME geo_parse_*); every corner has the polygon's normal
    "    float luma;\n"
    "    if (uI[15].w > 0.5) {\n"
    "        float4 par = uM2[int(aCol.x)];\n"
    "        float dotl = dot(nrm, uI[15].xyz);\n"
    "        float l = dotl * facing < 0.0 ? 0.0 : abs(dotl);\n"
    "        float s = max(2.0 * dotl * dot(nrm, uI[16].xyz) - uI[16].w, 0.0);\n"
    "        s = par.w > 1.5 ? s * s : s;\n"
    "        s = par.w > 3.5 ? s * s : s;\n"
    "        s = par.w > 7.5 ? s * s : s;\n"
    "        luma = floor(clamp(l * par.x + par.y + s * par.z, 0.0, 255.0));\n"
    "    } else {\n"
    "        float nn = dot(nrm, nrm);\n"
    "        luma = nn > 0.01 ? 255.0 * (uI[17].w + (1.0 - uI[17].w) * abs(dot(nrm, uI[17].xyz)) * rsqrt(nn)) : 255.0;\n"
    "    }\n"
    "    float pal = aPal;\n"
    "    float4 col = aCol;\n"
    // (each one's own row when nothing takes its place: with "&& uI[19].y > 0.5" here every polygon of entry 583 was
    // drawn with row 0 on the console, black: Chapter 1's ground, the prologue's room 0xA71, Curien's shins)
    "    if (abs(aPal - 1023.0) < 0.5) pal = uI[14].w;\n"
    "    if (abs(aPal - 583.0) < 0.5) pal = uI[19].y;\n"
    // (the one colour last: an entry above is the polygon's, not that colour's, see arcItem)
    "    if (uI[14].z >= 0.0) { pal = uI[14].z; col = float4(aCol.x, 128.0, 0.0, 0.0); }\n"
    // (the light + 0.01: a whole number times the shade's luma must not fall under it by the interpolation's rounding)
    "    float light = col.z > 0.5 ? (luma + 0.01) * (255.0 / 16384.0) : (floor(luma / 4.0) + 0.5) / 64.0;\n"
    "    v0 = float4(aUV + uI[14].xy / aRect.zw, aRect.xy * uI[18].xy);\n"
    // the repeat read back from its end where it is mirrored; where it is not, that end is past it (less a hair: the
    // rounding must not reach the next texel)
    "    v1 = float4(aRect.zw, aRect.zw * aBits.xy - (aBits.xy - 1.0) / 64.0) * uI[18].xyxy;\n"
    "    v2 = float4((pal + 0.5) / 1040.0, (col.y + 0.5) / 129.0, light, col.w - 0.5);\n"
    "}\n";
// the texel, its luma by the polygon's curve, and the finished colour (Renderer::colourTable) at that light
#define ARC_FS_HEAD \
    "float4 main(float4 v0 : TEXCOORD0, float4 v1 : TEXCOORD1, float4 v2 : TEXCOORD2,"
#define ARC_FS_BODY \
    "    uniform sampler2D uLayers, uniform sampler2D uLumaT, uniform sampler2D uColTab, uniform float uFade) : COLOR\n" \
    "{\n" \
    "    float2 q = frac(v0.xy) * v1.xy;\n" \
    "    float4 t = tex2D(uLayers, v0.zw + min(q, v1.zw - q));\n"
#define ARC_FS_END \
    "    float l = tex2D(uLumaT, float2(t.r, v2.y)).r;\n" \
    "    return float4(tex2D(uColTab, float2(l * v2.z, v2.x)).rgb * uFade, 1.0);\n" \
    "}\n"
const char* kArcFs = ARC_FS_HEAD "\n" ARC_FS_BODY ARC_FS_END;
// (v2.w: -0.5 none, 0.5 the shade 15 see-through, 1.5 the checker, 2.5 both; the palette's alpha is 0 for the shade 15)
const char* kArcCutFs = ARC_FS_HEAD " float4 wpos : WPOS,\n" ARC_FS_BODY
    "    if (v2.w > 1.0) {\n"
    "        if (frac((floor(wpos.x) + floor(wpos.y)) * 0.5) > 0.25) discard;\n"
    "        if (v2.w > 2.0 && t.a < 0.5) discard;\n"
    "    } else {\n"
    "        if (t.a < v2.w) discard;\n"
    "    }\n"
    ARC_FS_END;
// the PC release's polygons, with kArcVs (Renderer::pcVertices): a texel of its page, point-sampled as the 1998 game's; the
// fade is its alpha (Renderer::draw blends the fading ones). The untextured ones' colours are a page of their own
const char* kPcFs =
    "float4 main(float4 v0 : TEXCOORD0, float4 v1 : TEXCOORD1, uniform sampler2D uLayers, uniform float uFade) : COLOR\n"
    "{\n"
    "    return float4(tex2D(uLayers, v0.zw + frac(v0.xy) * v1.xy).rgb, uFade);\n"
    "}\n";
const char* kPcCutFs =
    "float4 main(float4 v0 : TEXCOORD0, float4 v1 : TEXCOORD1, uniform sampler2D uLayers, uniform float uFade) : COLOR\n"
    "{\n"
    "    float4 t = tex2D(uLayers, v0.zw + frac(v0.xy) * v1.xy);\n"
    "    if (t.a < 0.5) discard;\n"
    "    return float4(t.rgb, uFade);\n"
    "}\n";

// wfs_flat.txt: the polygons' colour alone (no texture): what the GPU takes for the world without its fragment work
const char* kWorldFlatFs =
    "float4 main(float4 vColor : TEXCOORD2) : COLOR { return float4(frac(vColor.rgb / 32.0) * 0.8 + 0.1, 1.0); }\n";

// kWorldVs made lean: the extra uniforms before its outputs, kWorldLeanVsTail in place of its outputs' writes (empty if
// kWorldVs changed shape: then the whole pair stays)
std::string leanWorldVs()
{
    std::string vs = kWorldVs;
    const size_t sig = vs.find("    out float4 oPos : POSITION,");
    const size_t tail = vs.find("    oPos = pos;\n");
    if (sig == std::string::npos || tail == std::string::npos || tail < sig) return std::string();
    vs.replace(tail, std::string::npos, kWorldLeanVsTail);
    // the arcade polygons' colours: a row of the renderer's table (uColTab) in place of the palettes' reads
    const size_t p0 = vs.find("    if (pal < 1024) {\n"), p1 = vs.find("    float3 rain = float3(1.0);\n");
    if (p0 == std::string::npos || p1 == std::string::npos || p1 < p0) return std::string();
    vs.replace(p0, p1 - p0, kWorldLeanVsColour);
    vs.insert(sig, kWorldLeanVsUniforms);
    return vs;
}

const CgShader& leanFs()
{
    static const CgShader lean{"world fs (lean)", true, kWorldFsNeedles, kWorldLeanFs, nullptr};
    return lean;
}

} // namespace

const CgShader* opaqueTwin(const CgShader* fs)
{
    if (fs != &leanFs()) return nullptr;
    static const std::string src = [] {
        std::string f = kWorldLeanFs;
        for (size_t at; (at = f.find("discard;")) != std::string::npos;) f.replace(at, 8, ";");
        return f;
    }();
    static const CgShader opaque{"world fs (lean, opaque)", true, kWorldFsNeedles, src.c_str(), nullptr};
    return &opaque;
}

const std::vector<CgShader>& cgShaders()
{
    // the most specific first (a source is matched to the first whose needles are all in it)
    static const std::vector<CgShader> list = {
        {"arcade vs", false, kArcVsNeedles, kArcVs, kArcAttribs},
        {"arcade fs", true, kArcFsNeedles, kArcFs, nullptr},
        {"arcade cut fs", true, kArcCutNeedles, kArcCutFs, nullptr},
        {"pc fs", true, kPcFsNeedles, kPcFs, nullptr},
        {"pc cut fs", true, kPcCutNeedles, kPcCutFs, nullptr},
        {"world vs", false, kWorldVsNeedles, kWorldVs, kWorldAttribs},
        {"world fs", true, kWorldFsNeedles, kWorldFs, nullptr},
        {"hud vs", false, kHudVsNeedles, kHudVs, kVidAttribs},
        {"quad vs", false, kQuadVsNeedles, kQuadVs, kVidAttribs},
        {"gallery vs", false, kGalleryVsNeedles, kGalleryVs, kVidAttribs},
        {"full vs", false, kFullVsNeedles, kFullVs, kVidAttribs},
        {"texture fs", true, kTexFsNeedles, kTexFs, nullptr},
        {"ring fs", true, kRingFsNeedles, kRingFs, nullptr},
        {"hud fs", true, kHudFsNeedles, kHudFs, nullptr},
        {"remake bg fs", true, kRemakeBgNeedles, kRemakeBgFs, nullptr},
        {"remake fg fs", true, kRemakeFgNeedles, kRemakeFgFs, nullptr},
        {"gamma fs", true, kGammaFsNeedles, kGammaFs, nullptr},
        {"gallery fs", true, kGalleryFsNeedles, kGalleryFs, nullptr},
    };
    return list;
}

const CgShader* cgFor(const char* glsl, bool fragment)
{
    if (!glsl) return nullptr;
    for (const CgShader& s : cgShaders()) {
        if (s.fragment != fragment) continue;
        bool all = true;
        for (const char* const* n = s.needles; *n && all; ++n) all = std::strstr(glsl, *n) != nullptr;
        if (!all) continue;
        // the world's programs: the console's choice (util/vita_app.cpp: HOTD_VITA_WFS full / flat, else lean)
        const char* v = std::getenv("HOTD_VITA_WFS");
        const bool full = v && !std::strcmp(v, "full"), flatFs = v && !std::strcmp(v, "flat");
        if (s.cg == kWorldFs && !full) {
            static const CgShader flat{"world fs (flat)", true, kWorldFsNeedles, kWorldFlatFs, nullptr};
            if (v && !std::strcmp(v, "nodiscard")) return opaqueTwin(&leanFs());   // (wfs_nodiscard.txt: a measure)
            return flatFs ? &flat : &leanFs();
        }
        if (s.cg == kWorldVs && !full && !flatFs) {
            static const std::string src = leanWorldVs();
            static const CgShader lean{"world vs (lean)", false, kWorldVsNeedles, src.c_str(), kWorldAttribs};
            return src.empty() ? &s : &lean;
        }
        return &s;
    }
    return nullptr;
}

} // namespace hotd::vita
