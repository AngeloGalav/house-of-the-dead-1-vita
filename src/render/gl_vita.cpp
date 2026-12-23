// vita (docs/vita.md): the game's OpenGL on the PS Vita's vitaGL, below render/gl.h's function pointers.
//
// SDL3 on the Vita has no OpenGL. The game's SDL_GL_* calls are linked to the __wrap_ functions here (CMakeLists.txt:
// -Wl,--wrap=...): the context is vitaGL's own (vglInitExtended), SDL_GL_GetProcAddress returns vitaGL's functions,
// and these replacements where the game uses what vitaGL lacks:
//   shaders      the GLSL text is swapped for its Cg (render/vita_shaders.cpp), compiled with vitaShaRK and kept on
//                the card (ux0:data/hotd-rewrithe/shaders/<hash>.gxp); attributes bound by name before the link
//   gl_VertexID  a float attribute at location 15 (aVid) from a buffer of 0, 1, 2 ... set at every draw
//   gl_FragCoord the Cg's WPOS turned into GL's (vglFrag: GXM counts rows from the top)
//   arrays       a TEXTURE_2D_ARRAY is a 2D atlas of its layers (vglAtlas / vglAtlasInv at the draw)
//   integers     R16UI textures as luminance + alpha bytes, other integer / half-float formats as RGBA8;
//                glVertexAttribIPointer as unnormalised glVertexAttribPointer
// Every program the game makes goes through here, so a missing Cg says so in the log (and draws nothing).
#include "render/vita_shaders.h"
#include "util/vita_perf.h"

#include <SDL3/SDL.h>
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/io/stat.h>
#include <vitaGL.h>
#include <vitashark.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <malloc.h>
#include <cstdio>
#include <cstdlib>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace {

constexpr const char* kShaderCache = "ux0:data/hotd-rewrithe/shaders";
constexpr GLuint kVidAttrib = 15;
constexpr GLenum kTexture2DArray = 0x8C1A, kR16UI = 0x8234, kRGBA16UI = 0x8D76, kRGBA16F = 0x881A, kRGBA32F = 0x8814;
constexpr GLenum kRedInteger = 0x8D94, kRgbaInteger = 0x8D99, kHalfFloat = 0x140B;

bool gInit = false;
int gSwapInterval = 1;

// ---- shaders ------------------------------------------------------------------------------------------------------

struct Shader {
    GLenum type = 0;
    std::string glsl;
    const hotd::vita::CgShader* cg = nullptr;
    bool compiled = false;
    std::string log;
    std::vector<uint8_t> gxp;   // the compiled program (its uniforms' sizes: see vGetUniformLocation)
};
std::map<GLuint, Shader> gShaders;

struct Program {
    std::vector<GLuint> shaders;
    bool linked = false;
    bool vid = false;
    GLint frag = -1, atlas = -1, atlasInv = -1, viewport = -1, atlasV = -1, atlasInvV = -1;
    uint32_t gen = 0;                       // which link (vitaGL's uniforms are made again at each)
    GLuint twin = 0;                        // the lean world program's twin without discards (opaqueTwin), 0 none
    std::array<std::array<float, 4>, 6> own{};   // this layer's uniforms as last sent (beforeDraw)
    std::array<bool, 6> ownSent{};
    std::map<std::string, GLint> handles;   // uniform name -> the location handed to the game
    std::vector<std::vector<uint8_t>> gxp;  // its programs as linked (the game deletes its shaders after the link)
};
std::map<GLuint, Program> gPrograms;
GLuint gCurrent = 0;   // the game's program
GLuint gBound = 0;     // vitaGL's (the world's twin while it draws)
hotd::vita::WorldDraw gWorldDraw = hotd::vita::kWorldOther;   // hotd::vita::worldDraw
// SELECT + L on the console cycles it (to compare in the same place): 0 the twin for the opaque runs, 1 never (every
// world draw with discards), 2 for every arcade draw (a measure: see-through texels drawn)
int gTwinMode = 0;
bool gSteady30 = false;   // SELECT + R: at most a picture every two refreshes (30 fps), to compare with the free rate
uint32_t gLinks = 0;

// the uniform locations the game gets: small numbers of our own. vitaGL's are pointers to its uniform records, which a
// relink or a delete frees; a location the game kept, or one of another program than the bound one, would then write
// into freed memory (Vita3K: a crash in glUniform1i, and vitaGL's allocator broken). Each glUniform* finds the bound
// program's live location by the name instead.
struct Loc {
    GLuint prog;
    uint32_t gen;
    std::string name;
    GLint vgl;
    int comps = 0, elems = 1;   // as the Cg declares it (a matrix: its rows as elements); comps 0: not known
    mutable GLint tvgl = 0;     // the program's twin's location of the name (Program::twin), for tgen
    mutable uint32_t tgen = 0;
};
std::vector<Loc> gLocs;   // location - 1 -> its record

uint64_t fnv64(const char* s, uint64_t h = 0xcbf29ce484222325ull)
{
    for (; *s; ++s) h = (h ^ uint8_t(*s)) * 0x100000001b3ull;
    return h;
}

bool readFile(const std::string& path, std::vector<uint8_t>& out)
{
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    out.resize(n > 0 ? size_t(n) : 0);
    const bool ok = n > 0 && std::fread(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    return ok;
}

void vShaderSource(GLuint shader, GLsizei count, const GLchar* const* strings, const GLint* lengths)
{
    Shader& s = gShaders[shader];
    s.glsl.clear();
    for (GLsizei i = 0; i < count; ++i)
        s.glsl.append(strings[i], lengths && lengths[i] >= 0 ? size_t(lengths[i]) : std::strlen(strings[i]));
}

GLuint vCreateShader(GLenum type)
{
    const GLuint sh = glCreateShader(type);
    gShaders[sh] = Shader{type};
    return sh;
}

void vDeleteShader(GLuint shader)
{
    gShaders.erase(shader);
    glDeleteShader(shader);
}

void compileCg(GLuint shader, Shader& s);
void vCompileShader(GLuint shader)
{
    Shader& s = gShaders[shader];
    const bool frag = s.type == GL_FRAGMENT_SHADER;
    s.compiled = false;
    // the per-pixel depth programs (Draw Depth's key band, Arcade Sort's gl_FragDepth): not on the Vita (no Cg); the
    // renderer then keeps the band per vertex
    if (s.glsl.find("#define KEY_BAND_FRAG") != std::string::npos || s.glsl.find("#define SORT_FRAGDEPTH") != std::string::npos) {
        s.log = "vita: the per-pixel depth programs are left out";
        return;
    }
    s.cg = hotd::vita::cgFor(s.glsl.c_str(), frag);
    if (!s.cg) {
        s.log = "vita: no Cg program for this shader (render/vita_shaders.cpp)";
        SDL_Log("vita: no Cg for a %s shader; its start:\n%.300s", frag ? "fragment" : "vertex", s.glsl.c_str());
        return;
    }
    compileCg(shader, s);
}

// s.cg compiled (or read from the card's cache) into vitaGL's shader
void compileCg(GLuint shader, Shader& s)
{
    const bool frag = s.type == GL_FRAGMENT_SHADER;
    // the cache key: the Cg text, the stage and the options (bump the last number when the options change)
    const uint64_t hash = fnv64(s.cg->cg) ^ (frag ? 0x4653ull : 0x5653ull) ^ 0x2000000000000ull;
    char path[128];
    std::snprintf(path, sizeof path, "%s/%016llx.gxp", kShaderCache, (unsigned long long)hash);
    std::vector<uint8_t> bin;
    if (readFile(path, bin)) {
        vglShaderGxpBinary(1, &shader, bin.data(), GLsizei(bin.size()));
        s.gxp = std::move(bin);
        s.compiled = true;
        SDL_Log("vita: Cg %s from the cache (%u bytes)", s.cg->name, unsigned(s.gxp.size()));
        return;
    }
    const Uint64 t0 = SDL_GetTicks();
    uint32_t size = uint32_t(std::strlen(s.cg->cg));
    // fast maths everywhere, fast integers in the fragment programs (as the vitaGL ports in sh2-vita's
    // useful_resources); not the vertex programs' (16-bit palette words, bit fields) nor half precision (the world's
    // texel numbers run past 2048, half floats' last exact integer)
    SceGxmProgram* gxp = shark_compile_shader_extended(s.cg->cg, &size, frag ? SHARK_FRAGMENT_SHADER : SHARK_VERTEX_SHADER,
                                                       SHARK_OPT_FAST, 1, 0, frag ? 1 : 0);
    if (!gxp) {
        const SceShaccCgCompileOutput* out = shark_get_internal_compile_output();
        s.log = std::string("vita: Cg ") + s.cg->name + " did not compile:";
        for (int i = 0; out && i < out->diagnosticCount; ++i) {
            const SceShaccCgDiagnosticMessage* m = &out->diagnostics[i];
            char line[512];
            std::snprintf(line, sizeof line, "\n  %u:%u: %s", m->location ? unsigned(m->location->lineNumber) : 0,
                          m->location ? unsigned(m->location->columnNumber) : 0, m->message ? m->message : "");
            s.log += line;
        }
        SDL_Log("%s", s.log.c_str());
        shark_clear_output();
        return;
    }
    vglShaderGxpBinary(1, &shader, gxp, GLsizei(size));   // (vitaGL copies it)
    s.gxp.assign(reinterpret_cast<const uint8_t*>(gxp), reinterpret_cast<const uint8_t*>(gxp) + size);
    sceIoMkdir(kShaderCache, 0777);
    if (FILE* f = std::fopen(path, "wb")) {
        std::fwrite(gxp, 1, size, f);
        std::fclose(f);
    }
    shark_clear_output();
    s.compiled = true;
    SDL_Log("vita: Cg %s compiled (%u bytes, %llu ms)", s.cg->name, size, (unsigned long long)(SDL_GetTicks() - t0));
}

void vGetShaderiv(GLuint shader, GLenum pname, GLint* params)
{
    auto it = gShaders.find(shader);
    if (it == gShaders.end()) { *params = 0; return; }
    if (pname == GL_COMPILE_STATUS) *params = it->second.compiled ? GL_TRUE : GL_FALSE;
    else if (pname == GL_INFO_LOG_LENGTH) *params = GLint(it->second.log.size() + 1);
    else if (pname == GL_SHADER_TYPE) *params = GLint(it->second.type);
    else *params = 0;
}

void vGetShaderInfoLog(GLuint shader, GLsizei size, GLsizei* length, GLchar* log)
{
    const std::string s = gShaders.count(shader) ? gShaders[shader].log : std::string();
    const GLsizei n = size > 0 ? GLsizei(std::min<size_t>(s.size(), size_t(size - 1))) : 0;
    if (size > 0) { std::memcpy(log, s.data(), size_t(n)); log[n] = 0; }
    if (length) *length = n;
}

GLuint vCreateProgram()
{
    const GLuint p = glCreateProgram();
    gPrograms[p] = Program{};
    return p;
}

void vDeleteProgram(GLuint p)
{
    if (auto it = gPrograms.find(p); it != gPrograms.end() && it->second.twin) {
        const GLuint t = it->second.twin;
        gPrograms.erase(t);
        glDeleteProgram(t);
        if (gBound == t) gBound = 0;
    }
    gPrograms.erase(p);
    if (gCurrent == p) gCurrent = 0;
    glDeleteProgram(p);
}

void vAttachShader(GLuint p, GLuint shader)
{
    gPrograms[p].shaders.push_back(shader);
    glAttachShader(p, shader);
}

void vLinkProgram(GLuint p)
{
    Program& pr = gPrograms[p];
    pr.linked = false;
    bool vs = false, fs = false;
    for (GLuint sh : pr.shaders) {
        auto it = gShaders.find(sh);
        if (it == gShaders.end() || !it->second.compiled) return;   // (vitaGL's link reads the programs unchecked)
        (it->second.type == GL_VERTEX_SHADER ? vs : fs) = true;
        if (it->second.type == GL_VERTEX_SHADER && it->second.cg && it->second.cg->attribs) {
            const char* const* a = it->second.cg->attribs;
            for (GLuint i = 0; a[i]; ++i) {
                if (!*a[i]) continue;
                glBindAttribLocation(p, i, a[i]);
                if (i == kVidAttrib) pr.vid = true;
            }
        }
    }
    if (!vs || !fs) return;
    glLinkProgram(p);
    pr.linked = true;
    pr.gxp.clear();
    for (GLuint sh : pr.shaders) pr.gxp.push_back(gShaders[sh].gxp);
    pr.gen = ++gLinks;
    pr.ownSent = {};
    pr.frag = glGetUniformLocation(p, "vglFrag");
    pr.atlas = glGetUniformLocation(p, "vglAtlas");
    pr.atlasInv = glGetUniformLocation(p, "vglAtlasInv");
    pr.viewport = glGetUniformLocation(p, "vglViewport");
    pr.atlasV = glGetUniformLocation(p, "uAtlasV");
    pr.atlasInvV = glGetUniformLocation(p, "uAtlasInvV");
    // the lean world program: its twin without discards, the same vertex program (vitaGL counts a shader's programs)
    if (pr.twin) { gPrograms.erase(pr.twin); glDeleteProgram(pr.twin); pr.twin = 0; }
    GLuint vsh = 0;
    const hotd::vita::CgShader* opaque = nullptr;
    for (GLuint sh : pr.shaders) {
        const Shader& x = gShaders[sh];
        if (x.type == GL_VERTEX_SHADER) vsh = sh;
        else if (x.cg) opaque = hotd::vita::opaqueTwin(x.cg);
    }
    if (!opaque || !vsh) return;
    const GLuint fsh = vCreateShader(GL_FRAGMENT_SHADER);   // (kept: the twin's alone)
    Shader& tfs = gShaders[fsh];
    tfs.cg = opaque;
    compileCg(fsh, tfs);
    if (!tfs.compiled) return;
    const GLuint t = vCreateProgram();
    Program& tw = gPrograms[t];
    Program& pp = gPrograms[p];
    tw.shaders = {vsh, fsh};
    glAttachShader(t, vsh);
    glAttachShader(t, fsh);
    if (const hotd::vita::CgShader* vcg = gShaders[vsh].cg; vcg && vcg->attribs)
        for (GLuint i = 0; vcg->attribs[i]; ++i)
            if (*vcg->attribs[i]) glBindAttribLocation(t, i, vcg->attribs[i]);
    glLinkProgram(t);
    tw.linked = true;
    tw.gxp = {gShaders[vsh].gxp, tfs.gxp};
    tw.gen = ++gLinks;
    tw.frag = glGetUniformLocation(t, "vglFrag");
    tw.atlas = glGetUniformLocation(t, "vglAtlas");
    tw.atlasInv = glGetUniformLocation(t, "vglAtlasInv");
    tw.viewport = glGetUniformLocation(t, "vglViewport");
    tw.atlasV = glGetUniformLocation(t, "uAtlasV");
    tw.atlasInvV = glGetUniformLocation(t, "uAtlasInvV");
    pp.twin = t;
    SDL_Log("vita: the world program %u has a twin without discards (%u)", p, t);
}

void vGetProgramiv(GLuint p, GLenum pname, GLint* params)
{
    auto it = gPrograms.find(p);
    if (pname == GL_LINK_STATUS) { *params = it != gPrograms.end() && it->second.linked ? GL_TRUE : GL_FALSE; return; }
    if (pname == GL_INFO_LOG_LENGTH) { *params = 1; return; }
    glGetProgramiv(p, pname, params);
}

void vGetProgramInfoLog(GLuint, GLsizei size, GLsizei* length, GLchar* log)
{
    if (size > 0) log[0] = 0;
    if (length) *length = 0;
}

// a program not linked here (a shader without Cg, the per-pixel depth programs): no uniforms (vitaGL would hand out
// locations into nothing, and glUniform* then reads a null parameter)
#ifdef HOTD_VITA_GLDEBUG
void snapRecord(GLint handle);
#endif
GLint vGetUniformLocation(GLuint p, const GLchar* name)
{
    auto it = gPrograms.find(p);
    if (it == gPrograms.end() || !it->second.linked || !name) return -1;
    Program& pr = it->second;
    auto h = pr.handles.find(name);
    if (h != pr.handles.end()) return h->second;
    const GLint loc = glGetUniformLocation(p, name);
    if (loc == 0 || loc == -1) return -1;
    Loc l{p, pr.gen, name, loc};
    // its size in the Cg: vitaGL writes what a glUniform* call gives without looking (a larger call writes past it,
    // into the uniforms after it or vitaGL's heap)
    for (const std::vector<uint8_t>& bin : pr.gxp) {
        if (bin.empty()) continue;
        const auto* gp = reinterpret_cast<const SceGxmProgram*>(bin.data());
        if (const SceGxmProgramParameter* prm = sceGxmProgramFindParameterByName(gp, name)) {
            l.comps = int(sceGxmProgramParameterGetComponentCount(prm));
            l.elems = std::max(1, int(sceGxmProgramParameterGetArraySize(prm)));
            break;
        }
    }
    gLocs.push_back(l);
    const GLint handle = GLint(gLocs.size());
    pr.handles[name] = handle;
#ifdef HOTD_VITA_GLDEBUG
    snapRecord(handle);
#endif
    return handle;
}

// the bound program's vitaGL location for a location the game has (0: none, skip the call); *out its record
GLint liveLoc(GLint handle, const Loc** out = nullptr)
{
    if (handle <= 0 || size_t(handle) > gLocs.size() || gCurrent == 0) return 0;
    Loc& l = gLocs[size_t(handle) - 1];
    auto it = gPrograms.find(gCurrent);
    if (it == gPrograms.end() || !it->second.linked) return 0;
    Program& pr = it->second;
    if (l.prog != gCurrent) {   // (another program's location: the bound one's uniform of that name)
        static std::map<std::string, int> told;
        if (told[l.name]++ == 0) SDL_Log("vita: uniform %s set with another program's location", l.name.c_str());
        const GLint mine = vGetUniformLocation(gCurrent, l.name.c_str());
        return mine > 0 && gLocs[size_t(mine) - 1].prog == gCurrent ? liveLoc(mine, out) : 0;
    }
    if (l.gen != pr.gen) {   // linked again (or a new program with a deleted one's number): look it up again
        l.vgl = glGetUniformLocation(gCurrent, l.name.c_str());
        l.gen = pr.gen;
    }
    if (out) *out = &l;
    return l.vgl == -1 ? 0 : l.vgl;
}

// the twin's vitaGL location for a record of the bound program (0: no twin, or not in it): a glUniform* writes into
// its program's record whichever program is bound, so each call goes to both
GLint twinLoc(const Loc& l)
{
    auto it = gPrograms.find(l.prog);
    if (it == gPrograms.end() || !it->second.twin) return 0;
    if (l.tgen != it->second.gen) {
        l.tvgl = glGetUniformLocation(it->second.twin, l.name.c_str());
        l.tgen = it->second.gen;
    }
    return l.tvgl == -1 ? 0 : l.tvgl;
}

#ifdef HOTD_VITA_GLDEBUG
// the gldebug build: vitaGL's uniform records (in newlib's heap) checked at every call into this layer; the first
// that changed says between which two calls the heap was written over
struct Snap {
    GLint vgl;
    uint32_t w[4];
};
std::map<GLint, Snap> gSnaps;   // handle -> its record as first seen
const char* gPrevCall = "";
void checkRecords(const char* here)
{
    static bool told = false;
    for (auto& [h, sn] : gSnaps) {
        const Loc& l = gLocs[size_t(h) - 1];
        if (l.vgl != sn.vgl) { sn.vgl = l.vgl; std::memcpy(sn.w, reinterpret_cast<const void*>(intptr_t(-l.vgl)), 16); continue; }
        const uint32_t* now = reinterpret_cast<const uint32_t*>(intptr_t(-l.vgl));
        if (std::memcmp(now, sn.w, 12) != 0 && !told) {   // (ptr, fptr, vptr: not the sampler unit)
            told = true;
            sceClibPrintf("vita: uniform record of %s (program %u) written over between %s and %s: %08x %08x %08x %08x -> "
                          "%08x %08x %08x %08x\n", l.name.c_str(), l.prog, gPrevCall, here, sn.w[0], sn.w[1], sn.w[2],
                          sn.w[3], now[0], now[1], now[2], now[3]);
        }
    }
    gPrevCall = here;
}
void snapRecord(GLint handle)
{
    const Loc& l = gLocs[size_t(handle) - 1];
    if (gSnaps.count(handle) || l.vgl == -1 || l.vgl == 0) return;
    Snap sn{l.vgl, {}};
    std::memcpy(sn.w, reinterpret_cast<const void*>(intptr_t(-l.vgl)), 16);
    gSnaps[handle] = sn;
}
#define DBGCHECK(n) checkRecords(n)
#else
#define DBGCHECK(n) (void)0
#endif

// floats into a uniform at its Cg size: comps x n given, written as the uniform's own comps x elems (cut or zeroed)
void putFloats(GLint v, const Loc& l, const GLfloat* x, int comps, GLsizei n)
{
    if (l.comps == 0) {   // (not found in the programs: as given)
        static std::map<std::string, int> told;
        if (told[l.name]++ == 0) SDL_Log("vita: uniform %s: its size not found in the Cg", l.name.c_str());
        switch (comps) {
        case 1: glUniform1fv(v, n, x); break;
        case 2: glUniform2fv(v, n, x); break;
        case 3: glUniform3fv(v, n, x); break;
        default: glUniform4fv(v, n, x); break;
        }
        return;
    }
    const int c = std::clamp(l.comps, 1, 4);
    const GLsizei m = std::min<GLsizei>(n, l.elems);
    const bool packed = comps == 1 && c == 4 && (n > 1 || l.elems > 1);
    if (!packed && (comps != c || n > l.elems)) {
        static std::map<std::string, int> told;
        if (told[l.name]++ == 0)
            SDL_Log("vita: uniform %s set as %d x %d floats, the Cg has %d x %d: cut to its size", l.name.c_str(), int(n),
                    comps, l.elems, c);
    }
    if (m <= 0) return;
    const GLfloat* src = x;
    std::vector<GLfloat> tmp;
    if (comps == 1 && c == 4 && (n > 1 || l.elems > 1)) {   // a float array as a float4 one (render/vita_shaders.cpp)
        const GLsizei q = std::min<GLsizei>((n + 3) / 4, l.elems);
        tmp.assign(size_t(q) * 4, 0.0f);
        std::memcpy(tmp.data(), x, sizeof(GLfloat) * std::min<size_t>(size_t(n), tmp.size()));
        glUniform4fv(v, q, tmp.data());
        return;
    }
    if (comps != c) {
        tmp.assign(size_t(m) * c, 0.0f);
        for (GLsizei i = 0; i < m; ++i)
            for (int k = 0; k < std::min(c, comps); ++k) tmp[size_t(i) * c + k] = x[size_t(i) * comps + k];
        src = tmp.data();
    }
    switch (c) {
    case 1: glUniform1fv(v, m, src); break;
    case 2: glUniform2fv(v, m, src); break;
    case 3: glUniform3fv(v, m, src); break;
    default: glUniform4fv(v, m, src); break;
    }
}

#define LIVE(loc) const GLint v = liveLoc(loc); if (v == 0) return
void vUniform1i(GLint loc, GLint x)
{
    DBGCHECK("vUniform1i");
    LIVE(loc);
#ifdef HOTD_VITA_GLDEBUG
    sceClibPrintf("vita: Uniform1i %s = %d (program %u, handle %d, vitaGL %d)\n", gLocs[size_t(loc) - 1].name.c_str(), x,
                  gCurrent, loc, v);
#endif
    glUniform1i(v, x);
    const Loc* l = nullptr;
    liveLoc(loc, &l);
    if (l)
        if (const GLint t = twinLoc(*l)) glUniform1i(t, x);
}
#define LIVEL(loc) const Loc* l = nullptr; const GLint v = liveLoc(loc, &l); if (v == 0 || !l) return; const GLint tv = twinLoc(*l)
#define PUT(x, comps, n) putFloats(v, *l, x, comps, n); if (tv) putFloats(tv, *l, x, comps, n)
void vUniform1f(GLint loc, GLfloat x) { DBGCHECK("vUniform1f"); LIVEL(loc); PUT(&x, 1, 1); }
void vUniform2f(GLint loc, GLfloat x, GLfloat y) { DBGCHECK("vUniform2f"); LIVEL(loc); const GLfloat a[] = {x, y}; PUT(a, 2, 1); }
void vUniform3f(GLint loc, GLfloat x, GLfloat y, GLfloat z) { DBGCHECK("vUniform3f"); LIVEL(loc); const GLfloat a[] = {x, y, z}; PUT(a, 3, 1); }
void vUniform4f(GLint loc, GLfloat x, GLfloat y, GLfloat z, GLfloat w)
{
    DBGCHECK("vUniform4f");
    LIVEL(loc);
    const GLfloat a[] = {x, y, z, w};
    PUT(a, 4, 1);
}
void vUniform1fv(GLint loc, GLsizei n, const GLfloat* x) { DBGCHECK("vUniform1fv"); LIVEL(loc); PUT(x, 1, n); }
void vUniform3fv(GLint loc, GLsizei n, const GLfloat* x) { DBGCHECK("vUniform3fv"); LIVEL(loc); PUT(x, 3, n); }
#undef PUT
// a matrix: only into a Cg matrix of its size (rows of its width), as many as the Cg has
bool matrixFits(const Loc& l, int dim, GLsizei& n)
{
    if (l.comps == 0) return true;
    // (GXM gives a matrix as rows of its width, or as one parameter of all its floats)
    const int rows = l.comps == dim * dim ? l.elems * dim : l.comps == dim ? l.elems : 0;
    const GLsizei fit = std::min<GLsizei>(n, rows / dim);
    if (rows == 0 || fit != n) {
        static std::map<std::string, int> told;
        if (told[l.name]++ == 0)
            SDL_Log("vita: uniform %s set as %d %dx%d matrices, the Cg has %d rows of %d", l.name.c_str(), int(n), dim,
                    dim, l.elems, l.comps);
        if (rows == 0) return false;
    }
    n = fit;
    return n > 0;
}
void vUniformMatrix3fv(GLint loc, GLsizei n, GLboolean t, const GLfloat* x)
{
    DBGCHECK("vUniformMatrix3fv");
    LIVEL(loc);
    if (matrixFits(*l, 3, n)) { glUniformMatrix3fv(v, n, t, x); if (tv) glUniformMatrix3fv(tv, n, t, x); }
}
void vUniformMatrix4fv(GLint loc, GLsizei n, GLboolean t, const GLfloat* x)
{
    DBGCHECK("vUniformMatrix4fv");
    LIVEL(loc);
    if (matrixFits(*l, 4, n)) { glUniformMatrix4fv(v, n, t, x); if (tv) glUniformMatrix4fv(tv, n, t, x); }
}
#undef LIVEL
#undef LIVE

GLboolean vIsProgram(GLuint p) { return gPrograms.count(p) ? GL_TRUE : GL_FALSE; }

void vUseProgram(GLuint p)
{
    DBGCHECK("vUseProgram");
    gCurrent = p;
    if (gBound != p) glUseProgram(p);
    gBound = p;
}

// ---- state the draws need -----------------------------------------------------------------------------------------

GLuint gFbo = 0;
GLint gViewport[4] = {0, 0, 960, 544};
// the game's picture at a lower resolution (hotd::vita::viewSize, util/vita_app.cpp): framebuffer 0 is gScene's,
// stretched onto the screen at the swap (presentScene)
GLuint gSceneFbo = 0, gSceneTex = 0, gSceneDepth = 0, gBlitProg = 0;
GLint gBlitRect = -1, gBlitTex = -1;
std::map<GLuint, GLint> gFboHeight;   // the framebuffer -> its colour texture's height
GLuint gArrayBuffer = 0;
GLuint gUnit = 0;

struct Atlas {
    GLsizei w = 0, h = 0, layers = 0, cols = 1, aw = 0, ah = 0;
};
std::map<GLuint, Atlas> gAtlases;    // texture -> its layout (a TEXTURE_2D_ARRAY's atlas)
GLuint gArrayOn[32] = {};            // the unit's bound array texture
std::map<GLuint, GLsizei> gTexHeight;
GLuint gTex2D[32] = {};

// ---- the GPU's own time, and the picture's size that follows it ---------------------------------------------------
// Every GXM scene gets two notifications (vitaGL's one, for occlusion queries, is not used: render/gl_backend.cpp stubs
// them): its vertex work done, its pixels done. A thread waits for them in order and keeps the times, so the GPU's time is
// known without stopping it. The game's picture (framebuffer 0) is then drawn into a part of its texture, kStep / kFull
// of its width and height, as large as fits a refresh; presentScene stretches that part. ux0:data/hotd-rewrithe/
// dynres.txt turns it on: without it the picture is always whole (the user would rather have the pixels)
constexpr int kFull = 16, kLeast = 11;   // (736 x 416 to 506 x 286: 46 x 26 a step)
int gStep = kFull;
uint64_t gStepSum = 0;
bool gDynamic = false;
int gNeedFull = 0;           // frames to stay whole: a program that reads its pixel's place drew (vglFrag)
struct SceneMark { uint32_t n = 0; uint64_t at = 0; bool present = false; };
constexpr uint32_t kMarks = 32;
SceneMark gMarks[kMarks];
SceUID gMarkSema = -1;
bool gPresentScene = false;  // the scene that ends next is the stretch onto the screen
std::atomic<uint64_t> gGpuVtxSum{0}, gGpuPixSum{0};   // (the log's)
std::atomic<uint32_t> gGpuFrames{0};
std::atomic<uint32_t> gGpuLast{0}, gGpuLastNo{0};     // the last frame's pixel time (us), and its number

volatile unsigned int* markAt(uint32_t n, int which) { return sceGxmGetNotificationRegion() + 256 + (n % kMarks) * 2 + which; }

int markThread(SceSize, void*)
{
    uint64_t lastV = 0, lastP = 0, vtx = 0, pix = 0;
    for (uint32_t n = 1;; ++n) {
        sceKernelWaitSema(gMarkSema, 1, nullptr);
        const SceneMark m = gMarks[n % kMarks];
        SceGxmNotification v{markAt(n, 0), n}, p{markAt(n, 1), n};
        sceGxmNotificationWait(&v);
        const uint64_t tv = sceKernelGetProcessTimeWide();
        sceGxmNotificationWait(&p);
        const uint64_t tp = sceKernelGetProcessTimeWide();
        if (!m.present) {
            vtx += tv - std::min(tv, std::max(m.at, lastV));
            pix += tp - std::min(tp, std::max(tv, lastP));
        } else {   // (the stretch waits for a free screen buffer: its time says nothing)
            gGpuVtxSum += vtx, gGpuPixSum += pix, ++gGpuFrames;
            gGpuLast = uint32_t(pix);
            ++gGpuLastNo;
            vtx = pix = 0;
        }
        lastV = tv, lastP = tp;
    }
    return 0;
}

void startMarks()
{
    gMarkSema = sceKernelCreateSema("hotd gpu marks", 0, 0, int(kMarks), nullptr);
    if (gMarkSema < 0) return;
    const SceUID th = sceKernelCreateThread("hotd gpu marks", markThread, 0x50, 16 * 1024, 0, SCE_KERNEL_CPU_MASK_USER_2, nullptr);
    if (th < 0 || sceKernelStartThread(th, 0, nullptr) < 0) {
        const SceUID s = gMarkSema;
        gMarkSema = -1;
        sceKernelDeleteSema(s);
        SDL_Log("vita: no thread for the GPU's times: the picture's size stays");
        gDynamic = false;
    }
}

// the size for the next frame, from the GPU's last times (its pixels go with the area; ~1 ms goes with nothing)
void pickStep()
{
    static uint32_t seen = 0;
    static int wait = 0, calm = 0;
    if (gNeedFull > 0) --gNeedFull;
    if (!gDynamic || !gSceneFbo || gNeedFull > 0) {
        gStep = kFull, calm = 0;
        return;
    }
    const uint32_t no = gGpuLastNo;
    if (no == seen) return;
    seen = no;
    if (wait > 0) { --wait; return; }   // (the frames still under way have the size before)
    const float ms = float(gGpuLast) / 1000.0f;
    auto at = [&](int k) { return 1.0f + std::max(ms - 1.0f, 0.0f) * float(k * k) / float(gStep * gStep); };
    if (ms > 14.8f && gStep > kLeast) {
        int k = gStep - 1;
        while (k > kLeast && at(k) > 14.0f) --k;
        gStep = k, wait = 4, calm = 0;
    } else if (gStep < kFull && at(gStep + 1) < 13.4f) {
        if (++calm >= 40) ++gStep, wait = 4, calm = 0;
    } else {
        calm = 0;
    }
}

int scaled(int v) { return gStep == kFull ? v : (v * gStep + kFull / 2) / kFull; }
bool toScene() { return gFbo == 0 && gSceneFbo != 0; }
GLint gScissor[4] = {0, 0, 960, 544};
void applyViewport()
{
    if (toScene()) glViewport(scaled(gViewport[0]), scaled(gViewport[1]), scaled(gViewport[2]), scaled(gViewport[3]));
    else glViewport(gViewport[0], gViewport[1], gViewport[2], gViewport[3]);
}
void applyScissor()
{
    if (toScene()) {
        const int x0 = scaled(gScissor[0]), y0 = scaled(gScissor[1]);
        glScissor(x0, y0, scaled(gScissor[0] + gScissor[2]) - x0, scaled(gScissor[1] + gScissor[3]) - y0);
    } else {
        glScissor(gScissor[0], gScissor[1], gScissor[2], gScissor[3]);
    }
}
void vScissor(GLint x, GLint y, GLsizei w, GLsizei h)
{
    gScissor[0] = x, gScissor[1] = y, gScissor[2] = w, gScissor[3] = h;
    applyScissor();
}

void vBindFramebuffer(GLenum target, GLuint fbo)
{
    DBGCHECK("vBindFramebuffer");
    const bool other = (gFbo == 0) != (fbo == 0) && gStep != kFull;
    gFbo = fbo;
    glBindFramebuffer(target, fbo ? fbo : gSceneFbo);
    if (other) applyViewport(), applyScissor();
}

void vFramebufferTexture2D(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level)
{
    DBGCHECK("vFramebufferTexture2D");
    if (attachment == GL_COLOR_ATTACHMENT0 && gTexHeight.count(texture)) gFboHeight[gFbo] = gTexHeight[texture];
    glFramebufferTexture2D(target, attachment, textarget, texture, level);
}

void vViewport(GLint x, GLint y, GLsizei w, GLsizei h)
{
    DBGCHECK("vViewport");
    gViewport[0] = x, gViewport[1] = y, gViewport[2] = w, gViewport[3] = h;
    applyViewport();
}

// ---- the graphics memory in use, by kind (the perf log) -----------------------------------------------------------
std::map<GLuint, uint32_t> gTexBytes, gBufBytes;
uint64_t gTexTotal = 0, gBufTotal = 0;
void liveBytes(std::map<GLuint, uint32_t>& m, uint64_t& total, GLuint id, uint32_t bytes)
{
    uint32_t& b = m[id];
    total += bytes;
    total -= b;
    b = bytes;
}
void vBufferData(GLenum target, GLsizeiptr n, const void* data, GLenum usage)
{
    if (target == GL_ARRAY_BUFFER && gArrayBuffer) liveBytes(gBufBytes, gBufTotal, gArrayBuffer, uint32_t(n));
    // (vitaGL says nothing of memory it did not get, and the copy into the buffer then ends the program: the last line tells)
    if (n >= (4 << 20))
        SDL_Log("vita: a buffer of %u KB; vitaGL free: %u KB (RAM %u KB, VRAM %u KB)", unsigned(n >> 10), unsigned(vglMemFree(VGL_MEM_ALL) >> 10),
                unsigned(vglMemFree(VGL_MEM_RAM) >> 10), unsigned(vglMemFree(VGL_MEM_VRAM) >> 10));
    glBufferData(target, n, data, usage);
}
void vDeleteBuffers(GLsizei n, const GLuint* b)
{
    for (GLsizei i = 0; i < n; ++i)
        if (auto it = gBufBytes.find(b[i]); it != gBufBytes.end()) gBufTotal -= it->second, gBufBytes.erase(it);
    glDeleteBuffers(n, b);
}

void vBindBuffer(GLenum target, GLuint b)
{
    DBGCHECK("vBindBuffer");
    if (target == GL_ARRAY_BUFFER) gArrayBuffer = b;
    glBindBuffer(target, b);
}

void vActiveTexture(GLenum unit)
{
    DBGCHECK("vActiveTexture");
    gUnit = std::min<GLuint>(unit - GL_TEXTURE0, 31);
    glActiveTexture(unit);
}

void vBindTexture(GLenum target, GLuint tex)
{
    DBGCHECK("vBindTexture");
    if (target == kTexture2DArray) {
        gArrayOn[gUnit] = tex;
        glBindTexture(GL_TEXTURE_2D, tex);
        return;
    }
    if (target == GL_TEXTURE_2D) gArrayOn[gUnit] = 0, gTex2D[gUnit] = tex;
    glBindTexture(target, tex);
}

GLuint boundTex() { return gArrayOn[gUnit] ? gArrayOn[gUnit] : gTex2D[gUnit]; }

void vTexParameteri(GLenum target, GLenum pname, GLint param)
{
    DBGCHECK("vTexParameteri");
    if (target == kTexture2DArray) {
        target = GL_TEXTURE_2D;
        // (an atlas has no mip levels of its own: a layer's smaller levels would mix with its neighbours')
        if (pname == GL_TEXTURE_MIN_FILTER && param != GL_NEAREST && param != GL_LINEAR) param = GL_LINEAR;
    }
    glTexParameteri(target, pname, param);
}

void vGenerateMipmap(GLenum target)
{
    DBGCHECK("vGenerateMipmap");
    if (target == kTexture2DArray) return;   // (see vTexParameteri)
    glGenerateMipmap(target);
}

// the GL format of an upload as vitaGL takes it; data converted into conv when needed
void convertUpload(GLint& internal, GLenum& format, GLenum& type, GLsizei w, GLsizei h, const void*& data,
                   std::vector<uint8_t>& conv)
{
    const size_t n = size_t(w) * size_t(h);
    if (internal == GLint(kR16UI) || format == kRedInteger) {   // 16-bit palettes: low byte, high byte
        conv.assign(n * 2, 0);
        if (data)
            for (size_t i = 0; i < n; ++i) {
                const uint16_t v = static_cast<const uint16_t*>(data)[i];
                conv[i * 2] = uint8_t(v), conv[i * 2 + 1] = uint8_t(v >> 8);
            }
        internal = GL_LUMINANCE_ALPHA, format = GL_LUMINANCE_ALPHA, type = GL_UNSIGNED_BYTE;
        data = conv.data();
    } else if (internal == GLint(kRGBA16UI) || format == kRgbaInteger) {   // (texture packs' map: off on the Vita)
        conv.assign(n * 4, 0);
        internal = GL_RGBA, format = GL_RGBA, type = GL_UNSIGNED_BYTE;
        data = conv.data();
    } else if (internal == GLint(kRGBA16F) || type == kHalfFloat) {   // (the CRT's lines: off on the Vita)
        conv.assign(n * 4, 0);
        internal = GL_RGBA, format = GL_RGBA, type = GL_UNSIGNED_BYTE;
        data = conv.data();
    } else if (internal == GLint(kRGBA32F) || type == GL_FLOAT) {
        // (Arcade Sort's keys, the ES layer's texture buffers as RGBA float textures: unused on the Vita, and vitaGL has
        // no float uploads: its glTexSubImage2D then calls a null conversion)
        conv.assign(n * 4, 0);
        internal = GL_RGBA, format = GL_RGBA, type = GL_UNSIGNED_BYTE;
        data = conv.data();
    }
    if (internal == GL_RGBA8) internal = GL_RGBA;
    // one-channel bytes as luminance (the shaders read .r, the same): vitaGL's glTexSubImage2D has no writer for its
    // GL_RED textures (a null call)
    if (internal == GL_R8 || internal == GL_RED) internal = GL_LUMINANCE;
    if (format == GL_RED && type == GL_UNSIGNED_BYTE) format = GL_LUMINANCE;
}

// every format / type an upload reaches vitaGL with, once (the log: vitaGL calls a null conversion on one it lacks)
void noteUpload(const char* what, GLint internal, GLenum format, GLenum type)
{
    static std::map<std::string, int> seen;
    char k[96];
    std::snprintf(k, sizeof k, "%s internal 0x%X format 0x%X type 0x%X", what, unsigned(internal), unsigned(format), unsigned(type));
    if (seen[k]++ == 0) SDL_Log("vita: upload %s", k);
}

// a texture of 1 MB or more: its size and vitaGL's free memory after (hotd.log; vitaGL's pools are what is left of
// the RAM after newlib's heap, plus the VRAM)
// vita perf: once a second in hotd.log (the swap): frames, the frame's time and the part waiting in the swap, draws,
// vertices and texture bytes uploaded
uint64_t gUploadBytes = 0, gVerts = 0;
unsigned gDraws = 0, gOpaqueDraws = 0;   // (gOpaqueDraws: the world's twin's, without discards)
// the second's largest upload, to name it in the perf line
struct BigUp { const char* what = ""; int w = 0, h = 0; uint64_t bytes = 0; unsigned n = 0; };
BigUp gBigUp;
void noteBigUp(const char* what, int w, int h, uint64_t bytes)
{
    if (bytes > gBigUp.bytes) gBigUp = BigUp{what, w, h, bytes, 0};
    if (bytes == gBigUp.bytes) ++gBigUp.n;
}
uint64_t gSlotUs[hotd::vitaperf::kSlots] = {};
std::atomic<uint32_t> gCounts[hotd::vitaperf::kCounters];
std::atomic<uint64_t> gSndMixUs{0}, gSndBoardUs{0}, gSndWaitUs{0}, gSndFrames{0}, gSndCalls{0}, gSndWorstUs{0};

uint32_t texBytes(GLsizei w, GLsizei h, GLint internal)
{
    return uint32_t(w) * uint32_t(h) * (internal == GL_RGBA ? 4u : internal == GL_LUMINANCE_ALPHA ? 2u : internal == GL_RGB ? 3u : 1u);
}

void bigTexture(const char* what, GLsizei w, GLsizei h, GLint internal)
{
    const int bpp = internal == GL_RGBA ? 4 : internal == GL_LUMINANCE_ALPHA ? 2 : internal == GL_RGB ? 3 : 1;
    const size_t bytes = size_t(w) * size_t(h) * size_t(bpp);
    gUploadBytes += bytes;
    noteBigUp(what, int(w), int(h), bytes);
    static int told = 0;
    if (bytes < (1u << 20) || ++told > 40) return;   // (the first ones: the menu's layers come back every frame)
    SDL_Log("vita: %s %d x %d (%u KB); vitaGL free: %u KB (RAM %u KB, VRAM %u KB)", what, int(w), int(h),
            unsigned(bytes >> 10), unsigned(vglMemFree(VGL_MEM_ALL) >> 10), unsigned(vglMemFree(VGL_MEM_RAM) >> 10),
            unsigned(vglMemFree(VGL_MEM_VRAM) >> 10));
}

void vTexImage2D(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h, GLint border, GLenum format,
                             GLenum type, const void* data)
{
    DBGCHECK("vTexImage2D");
    std::vector<uint8_t> conv;
    convertUpload(internal, format, type, w, h, data, conv);
    if (level == 0) gTexHeight[boundTex()] = h;
    noteUpload("TexImage2D", internal, format, type);
    bigTexture("TexImage2D", w, h, internal);
    if (level == 0) liveBytes(gTexBytes, gTexTotal, boundTex(), texBytes(w, h, internal));
    glTexImage2D(target, level, internal, w, h, border, format, type, data);
}

void vTexSubImage2D(GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type,
                                const void* data)
{
    DBGCHECK("vTexSubImage2D");
    gUploadBytes += uint64_t(w) * uint64_t(h) * 4;
    noteBigUp("TexSubImage2D", int(w), int(h), uint64_t(w) * uint64_t(h) * 4);
    std::vector<uint8_t> conv;
    GLint internal = 0;
    convertUpload(internal, format, type, w, h, data, conv);
    noteUpload("TexSubImage2D", 0, format, type);
    glTexSubImage2D(target, level, x, y, w, h, format, type, data);
}

// a TEXTURE_2D_ARRAY: its layers side by side in rows of a 2D texture no wider or taller than 4096
void vTexImage3D(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h, GLsizei d, GLint border,
                             GLenum format, GLenum type, const void* data)
{
    DBGCHECK("vTexImage3D");
    if (target != kTexture2DArray || level != 0) return;
    const GLuint tex = boundTex();
    Atlas a;
    a.w = w, a.h = h, a.layers = std::max<GLsizei>(d, 1);
    a.cols = std::max<GLsizei>(1, std::min<GLsizei>(a.layers, 4096 / std::max<GLsizei>(w, 1)));
    a.aw = a.cols * w;
    a.ah = ((a.layers + a.cols - 1) / a.cols) * h;
    if (a.aw > 4096 || a.ah > 4096)
        SDL_Log("vita: texture array %d x %d x %d is %d x %d as an atlas (over 4096: cut)", w, h, d, a.aw, a.ah),
            a.ah = std::min<GLsizei>(a.ah, 4096);
    gAtlases[tex] = a;
    gTexHeight[tex] = a.ah;
    std::vector<uint8_t> conv;
    const void* none = nullptr;
    convertUpload(internal, format, type, 0, 0, none, conv);
    bigTexture("TexImage3D (atlas)", a.aw, a.ah, internal);
    liveBytes(gTexBytes, gTexTotal, tex, texBytes(a.aw, a.ah, internal));
    glTexImage2D(GL_TEXTURE_2D, 0, internal, a.aw, a.ah, border, format, type, nullptr);
    (void)data;   // (the game uploads every layer with glTexSubImage3D)
}

void vTexSubImage3D(GLenum target, GLint level, GLint x, GLint y, GLint z, GLsizei w, GLsizei h, GLsizei d,
                                GLenum format, GLenum type, const void* data)
{
    DBGCHECK("vTexSubImage3D");
    gUploadBytes += uint64_t(w) * uint64_t(h) * uint64_t(d) * 4;
    if (target != kTexture2DArray || level != 0 || !data) return;
    auto it = gAtlases.find(boundTex());
    if (it == gAtlases.end()) return;
    const Atlas& a = it->second;
    std::vector<uint8_t> conv;
    GLint internal = 0;
    convertUpload(internal, format, type, w, h, data, conv);
    const size_t bpp = format == GL_RGBA ? 4 : format == GL_LUMINANCE_ALPHA ? 2 : format == GL_RGB ? 3 : 1;
    noteUpload("TexSubImage3D", 0, format, type);
    for (GLsizei k = 0; k < d; ++k) {
        const GLsizei layer = z + k;
        const GLint ax = (layer % a.cols) * a.w + x, ay = (layer / a.cols) * a.h + y;
        if (ay + h > a.ah) continue;
        glTexSubImage2D(GL_TEXTURE_2D, 0, ax, ay, w, h, format, type,
                        static_cast<const uint8_t*>(data) + size_t(k) * w * h * bpp);
    }
}

void vDeleteTextures(GLsizei n, const GLuint* t)
{
    DBGCHECK("vDeleteTextures");
    for (GLsizei i = 0; i < n; ++i) gAtlases.erase(t[i]), gTexHeight.erase(t[i]);
    for (GLsizei i = 0; i < n; ++i)
        if (auto it = gTexBytes.find(t[i]); it != gTexBytes.end()) gTexTotal -= it->second, gTexBytes.erase(it);
    glDeleteTextures(n, t);
}

void vVertexAttribIPointer(GLuint index, GLint size, GLenum type, GLsizei stride, const void* offset)
{
    DBGCHECK("vVertexAttribIPointer");
    glVertexAttribPointer(index, size, type, GL_FALSE, stride, offset);
}

GLboolean vIsVertexArray(GLuint a) { return a ? GL_TRUE : GL_FALSE; }
GLuint gVao = 0;   // (vitaGL answers no GL_VERTEX_ARRAY_BINDING: presentScene puts it back)
void vBindVertexArray(GLuint a)
{
    gVao = a;
    glBindVertexArray(a);
}
GLboolean vIsTexture(GLuint t) { return t ? GL_TRUE : GL_FALSE; }

// ---- draws --------------------------------------------------------------------------------------------------------

GLuint gVidBuf = 0;
GLsizei gVidCount = 0;

void beforeDraw(GLuint prog, GLint first, GLsizei count)
{
    auto it = gPrograms.find(prog);
    if (it == gPrograms.end()) return;
    Program& p = it->second;
    if (p.vid) {
        const GLsizei need = first + count;
        if (!gVidBuf || need > gVidCount) {
            const GLsizei n = std::max<GLsizei>(need, 4096);
            std::vector<float> ids(static_cast<size_t>(n));
            for (GLsizei i = 0; i < n; ++i) ids[size_t(i)] = float(i);
            if (!gVidBuf) glGenBuffers(1, &gVidBuf);
            glBindBuffer(GL_ARRAY_BUFFER, gVidBuf);
            glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(n * sizeof(float)), ids.data(), GL_STATIC_DRAW);
            gVidCount = n;
        }
        glBindBuffer(GL_ARRAY_BUFFER, gVidBuf);
        glVertexAttribPointer(kVidAttrib, 1, GL_FLOAT, GL_FALSE, 0, nullptr);
        glEnableVertexAttribArray(kVidAttrib);
        glBindBuffer(GL_ARRAY_BUFFER, gArrayBuffer);
    }
    // (sent only when they changed: any uniform set makes vitaGL send the program's whole uniform block again)
    auto put4 = [&p](int slot, GLint loc, float x, float y, float z, float w) {
        const std::array<float, 4> v{x, y, z, w};
        if (p.ownSent[size_t(slot)] && p.own[size_t(slot)] == v) return;
        p.own[size_t(slot)] = v, p.ownSent[size_t(slot)] = true;
        glUniform4f(loc, x, y, z, w);
    };
    if (p.frag != -1 && p.frag != 0) {
        if (toScene()) gNeedFull = 30;   // (a program that reads its pixel's place: the picture whole)
        // GL's gl_FragCoord.y from GXM's row: the screen counts from its top; vitaGL draws a framebuffer object
        // turned over (GL's row 0 is its first row), so there WPOS is GL's already
        const float hgt = gFbo ? float(gFboHeight.count(gFbo) ? gFboHeight[gFbo] : 544) : gSceneFbo ? float(hotd::vita::viewH()) : 544.0f;
        if (gFbo || gSceneFbo) put4(0, p.frag, 1.0f, 0.0f, hgt, 0.0f);
        else put4(0, p.frag, -1.0f, hgt, hgt, 0.0f);
    }
    if (p.viewport != -1 && p.viewport != 0)
        put4(1, p.viewport, float(gViewport[0]), float(gViewport[1]), float(gViewport[2]), float(gViewport[3]));
    if (p.atlas != -1 && p.atlas != 0) {
        auto a = gAtlases.find(gArrayOn[0]);
        if (a != gAtlases.end()) {
            put4(2, p.atlas, float(a->second.w), float(a->second.h), float(a->second.cols), 0.0f);
            put4(3, p.atlasInv, 1.0f / float(a->second.aw), 1.0f / float(a->second.ah), 0.0f, 0.0f);
            if (p.atlasV != -1 && p.atlasV != 0)
                put4(4, p.atlasV, float(a->second.w), float(a->second.h), float(a->second.cols), 0.0f);
            if (p.atlasInvV != -1 && p.atlasInvV != 0)
                put4(5, p.atlasInvV, 1.0f / float(a->second.aw), 1.0f / float(a->second.ah), 0.0f, 0.0f);
        }
    }
}

void vDrawArrays(GLenum mode, GLint first, GLsizei count)
{
    DBGCHECK("vDrawArrays");
    ++gDraws, gVerts += uint64_t(count);
    // the world's runs without see-through texels: its twin (opaqueTwin), with the same uniforms
    GLuint use = gCurrent;
    if ((gTwinMode == 0 && gWorldDraw == hotd::vita::kWorldArcadeOpaque) || (gTwinMode == 2 && gWorldDraw != hotd::vita::kWorldOther))
        if (auto it = gPrograms.find(gCurrent); it != gPrograms.end() && it->second.twin) use = it->second.twin, ++gOpaqueDraws;
    if (use != gBound) {
        glUseProgram(use);
        gBound = use;
    }
    beforeDraw(use, first, count);
    DBGCHECK("vDrawArrays: its uniforms set");
    if (gWorldDraw == hotd::vita::kWorldArcadeOpaque && use == gCurrent) ++gOpaqueDraws;   // (Renderer::arc_)
    glDrawArrays(mode, first, count);
    DBGCHECK("vDrawArrays: drawn");
}

// GPU timers: none (the ES layer's stand-ins are used; these keep vitaGL's names out of it)
void vGetQueryObjectui64v(GLuint, GLenum, uint64_t* params) { DBGCHECK("vGetQueryObjectui64v"); *params = 0; }

struct Proc {
    const char* name;
    void* fn;
};
#define P(n, f) {n, reinterpret_cast<void*>(f)}
const Proc kProcs[] = {
    P("glShaderSource", vShaderSource), P("glCreateShader", vCreateShader), P("glDeleteShader", vDeleteShader),
    P("glCompileShader", vCompileShader), P("glGetShaderiv", vGetShaderiv), P("glGetShaderInfoLog", vGetShaderInfoLog),
    P("glCreateProgram", vCreateProgram), P("glDeleteProgram", vDeleteProgram), P("glAttachShader", vAttachShader),
    P("glLinkProgram", vLinkProgram), P("glGetProgramiv", vGetProgramiv), P("glGetProgramInfoLog", vGetProgramInfoLog),
    P("glIsProgram", vIsProgram), P("glGetUniformLocation", vGetUniformLocation), P("glUseProgram", vUseProgram), P("glBindFramebuffer", vBindFramebuffer),
    P("glFramebufferTexture2D", vFramebufferTexture2D), P("glViewport", vViewport), P("glScissor", vScissor), P("glBufferData", vBufferData), P("glDeleteBuffers", vDeleteBuffers), P("glBindBuffer", vBindBuffer),
    P("glActiveTexture", vActiveTexture), P("glBindTexture", vBindTexture), P("glTexParameteri", vTexParameteri),
    P("glGenerateMipmap", vGenerateMipmap), P("glTexImage2D", vTexImage2D), P("glTexSubImage2D", vTexSubImage2D),
    P("glTexImage3D", vTexImage3D), P("glTexSubImage3D", vTexSubImage3D), P("glDeleteTextures", vDeleteTextures),
    P("glVertexAttribIPointer", vVertexAttribIPointer), P("glIsVertexArray", vIsVertexArray), P("glBindVertexArray", vBindVertexArray), P("glIsTexture", vIsTexture),
    P("glDrawArrays", vDrawArrays), P("glGetQueryObjectui64v", vGetQueryObjectui64v),
    P("glUniform1i", vUniform1i), P("glUniform1f", vUniform1f), P("glUniform2f", vUniform2f), P("glUniform3f", vUniform3f),
    P("glUniform4f", vUniform4f), P("glUniform1fv", vUniform1fv), P("glUniform3fv", vUniform3fv),
    P("glUniformMatrix3fv", vUniformMatrix3fv), P("glUniformMatrix4fv", vUniformMatrix4fv),
};
#undef P

// the lower resolution's framebuffer and the program that stretches it (the overlay's quad and texture programs)
void initScene()
{
    const int w = hotd::vita::viewW(), h = hotd::vita::viewH();
    if (w >= 960 && h >= 544) return;
    glGenTextures(1, &gSceneTex);
    glBindTexture(GL_TEXTURE_2D, gSceneTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenRenderbuffers(1, &gSceneDepth);
    glBindRenderbuffer(GL_RENDERBUFFER, gSceneDepth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
    glGenFramebuffers(1, &gSceneFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, gSceneFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gSceneTex, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, gSceneDepth);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, gSceneDepth);
    const GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    // (the GLSL sources only pick the Cg programs: vita_shaders.cpp kQuadVs / kTexFs)
    static const char* vs = "uniform vec4 uRect;\nvUV = vec2(c.x, 1.0 - c.y);\n";
    static const char* fs = "uniform sampler2D uTex;\nvoid main() { oColor = texture(uTex, vUV); }\n";
    const GLuint v = vCreateShader(GL_VERTEX_SHADER), f = vCreateShader(GL_FRAGMENT_SHADER);
    vShaderSource(v, 1, &vs, nullptr);
    vShaderSource(f, 1, &fs, nullptr);
    vCompileShader(v);
    vCompileShader(f);
    gBlitProg = vCreateProgram();
    vAttachShader(gBlitProg, v);
    vAttachShader(gBlitProg, f);
    vLinkProgram(gBlitProg);
    gBlitRect = glGetUniformLocation(gBlitProg, "uRect");
    gBlitTex = glGetUniformLocation(gBlitProg, "uTex");
    if (st != GL_FRAMEBUFFER_COMPLETE || !gPrograms[gBlitProg].linked) {
        SDL_Log("vita: the %d x %d picture could not be set up (framebuffer 0x%x, program %s): 960 x 544", w, h,
                unsigned(st), gPrograms[gBlitProg].linked ? "ok" : "not linked");
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &gSceneFbo);
        gSceneFbo = 0;
        hotd::vita::setViewSize(960, 544);
        return;
    }
    SDL_Log("vita: the game's picture drawn at %d x %d, stretched to 960 x 544", w, h);
}

// the lower resolution's picture onto the screen (the game's GL state put back after)
void presentScene()
{
    GLint prog = 0, unit = 0, tex = 0, vao = 0, buf = 0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &unit);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
    vao = GLint(gVao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &buf);
    (void)prog;
    const GLenum caps[] = {GL_DEPTH_TEST, GL_BLEND, GL_CULL_FACE, GL_SCISSOR_TEST, GL_STENCIL_TEST};
    GLboolean on[5];
    for (int i = 0; i < 5; ++i) on[i] = glIsEnabled(caps[i]), glDisable(caps[i]);
    GLboolean mask[4];
    glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    const GLuint cur = gCurrent;
    const GLint vp[4] = {gViewport[0], gViewport[1], gViewport[2], gViewport[3]};
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, 960, 544);
    glBindVertexArray(0);
    vUseProgram(gBlitProg);
    glBindTexture(GL_TEXTURE_2D, gSceneTex);
    glUniform1i(gBlitTex, 0);
    // (the top row first: the texture's GL rows bottom up. The part drawn, from the texture's lower left corner, over the
    // whole screen: the rest of the texture falls outside; half a texel less, the filter would mix in what lies past it)
    const float W = float(hotd::vita::viewW()), H = float(hotd::vita::viewH());
    const float sx = gStep == kFull ? 1.0f : (float(scaled(int(W))) - 0.5f) / W;
    const float sy = gStep == kFull ? 1.0f : (float(scaled(int(H))) - 0.5f) / H;
    glUniform4f(gBlitRect, -1.0f, -1.0f + 2.0f / sy, 2.0f / sx, -2.0f / sy);
    const GLuint fbo = gFbo;
    gFbo = 1;   // (vglFrag: not the screen's; the programs here have none)
    vDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gFbo = fbo;
    gPresentScene = true;
    vglSwapBuffers(GL_FALSE);
    gPresentScene = false;
    pickStep();
    glBindFramebuffer(GL_FRAMEBUFFER, gFbo ? gFbo : gSceneFbo);
    (void)vp;
    applyViewport();
    applyScissor();
    vUseProgram(cur);
    glBindTexture(GL_TEXTURE_2D, GLuint(tex));
    glActiveTexture(GLenum(unit));
    glBindVertexArray(GLuint(vao));
    glBindBuffer(GL_ARRAY_BUFFER, GLuint(buf));
    glColorMask(mask[0], mask[1], mask[2], mask[3]);
    for (int i = 0; i < 5; ++i)
        if (on[i]) glEnable(caps[i]);
}

void initVitaGL()
{
    if (gInit) return;
    gInit = true;
    SceIoStat st;
    if (sceIoGetstat("ur0:data/libshacccg.suprx", &st) < 0)
        SDL_Log("vita: ur0:data/libshacccg.suprx is MISSING: no shader can be compiled, nothing will draw "
                "(extract it with ShaRKBR33D)");
    // larger GXM rings than vitaGL's defaults (VDM 128 KB, vertex 2 MB, fragment 512 KB, USSE 16 KB): a frame of many
    // draws and passes (sh2-vita measured it). ux0:data/hotd-rewrithe/gxmrings0.txt keeps the defaults (a test switch)
    if (sceIoGetstat("ux0:data/hotd-rewrithe/gxmrings0.txt", &st) < 0) {
        vglSetVDMBufferSize(1024 * 1024);
        vglSetVertexBufferSize(4 * 1024 * 1024);
        vglSetFragmentBufferSize(1024 * 1024);
        vglSetUSSEBufferSize(2048 * 1024);
        vglSetupRenderTargetScenesNum(1, 4);
        // the values of a vertex array's unused attributes: 64 KB for each array by default, and a chapter has ~900 of them
        // (Renderer::uploadModel's): ~60 MB of the graphics memory went to them
        vglSetVertexAttribPoolSize(256 * 1024, 1024);
    } else {
        SDL_Log("vita: vitaGL's default GXM rings (gxmrings0.txt)");
    }
    // triple buffering (openmw's port): the CPU starts the next frame while the GPU draws the last; the console's perf
    // line showed a frame as the CPU's time plus the GPU's. ux0:data/hotd-rewrithe/double.txt: double buffering
    const bool triple = sceIoGetstat("ux0:data/hotd-rewrithe/double.txt", &st) < 0;
    vglUseTripleBuffering(triple ? GL_TRUE : GL_FALSE);
    const unsigned before = unsigned(mallinfo().uordblks >> 20);
    vglInitExtended(0, 960, 544, 16 * 1024 * 1024, SCE_GXM_MULTISAMPLE_NONE);
    SDL_Log("vita: heap in use %u MB before vitaGL, %u MB after", before, unsigned(mallinfo().uordblks >> 20));
    vglSetSemanticBindingMode(VGL_MODE_SHADER_PAIR);   // (Cg with its semantics written out)
    vglWaitVblankStart(GL_TRUE);
    SDL_Log("vita: vitaGL started (960 x 544, %s buffering)", triple ? "triple" : "double");
    initScene();
    startMarks();
    if (sceIoGetstat("ux0:data/hotd-rewrithe/dynres.txt", &st) >= 0) {
        gDynamic = true;
        SDL_Log("vita: the picture's size follows the GPU's time (dynres.txt)");
    }
}

} // namespace

void* hotd::vita::boundTexels() { return vglGetTexDataPointer(GL_TEXTURE_2D); }

bool hotd::vita::boundAsP4()
{
    auto a = gAtlases.find(boundTex());
    void* data = vglGetTexDataPointer(GL_TEXTURE_2D);
    SceGxmTexture* t = vglGetGxmTexture(GL_TEXTURE_2D);
    if (a == gAtlases.end() || !data || !t) return false;
    static uint32_t* palette = nullptr;   // (kept: one for every set)
    if (!palette) {
        palette = static_cast<uint32_t*>(vglMemalign(SCE_GXM_PALETTE_ALIGNMENT, 16 * 4));
        if (!palette) return false;
        for (uint32_t i = 0; i < 16; ++i) palette[i] = (16 * i + 8) * 0x010101u | (i == 15 ? 0u : 0xFF000000u);
    }
    SceGxmTexture p{};
    const int r = sceGxmTextureInitLinear(&p, data, SCE_GXM_TEXTURE_FORMAT_P4_ABGR, unsigned(a->second.aw) * 2, unsigned(a->second.ah), 0);
    if (r < 0) {
        SDL_Log("vita: a palette texture %d x %d: 0x%08X", int(a->second.aw) * 2, int(a->second.ah), unsigned(r));
        return false;
    }
    sceGxmTextureSetPalette(&p, palette);
    sceGxmTextureSetMinFilter(&p, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&p, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetUAddrMode(&p, SCE_GXM_TEXTURE_ADDR_CLAMP);
    sceGxmTextureSetVAddrMode(&p, SCE_GXM_TEXTURE_ADDR_CLAMP);
    *t = p;
    return true;
}

void hotd::vita::uniform4v(int loc, int n, const float* x)
{
    const Loc* l = nullptr;
    const GLint v = liveLoc(loc, &l);
    if (v != 0 && l) glUniform4fv(v, std::min<GLsizei>(n, l->elems), x);
}

void hotd::vita::worldDraw(WorldDraw kind) { gWorldDraw = kind; }
uint64_t hotd::vitaperf::nowUs() { return sceKernelGetProcessTimeWide(); }
void hotd::vitaperf::add(Slot k, uint64_t us) { gSlotUs[k] += us; }
void hotd::vitaperf::count(Counter c) { ++gCounts[c]; }
void hotd::vitaperf::soundThread(uint64_t mixUs, uint64_t boardUs, uint64_t waitUs, uint32_t frames)
{
    gSndMixUs += mixUs, gSndBoardUs += boardUs, gSndWaitUs += waitUs, gSndFrames += frames, ++gSndCalls;
    // the worst callback against the time its frames last
    const uint64_t pct = frames ? mixUs * 441 / (uint64_t(frames) * 100) : 0;   // its time / its frames' time, in %
    uint64_t w = gSndWorstUs.load();
    while (pct > w && !gSndWorstUs.compare_exchange_weak(w, pct)) {}
}

// ---- SDL's OpenGL calls, linked here (-Wl,--wrap) -----------------------------------------------------------------

void hotd::vita::fullView(bool on)
{
    static GLuint kept = 0;   // the game's own framebuffer while the menus draw on the screen's
    static int w = 0, h = 0;
    if (!gInit || on == (kept != 0) || (on && !gSceneFbo)) return;
    if (on) {
        kept = gSceneFbo, w = viewW(), h = viewH();
        gSceneFbo = 0;
        setViewSize(960, 544);
    } else {
        gSceneFbo = kept, kept = 0;
        setViewSize(w, h);
    }
    gStep = kFull;
    if (gFbo == 0) glBindFramebuffer(GL_FRAMEBUFFER, gSceneFbo);
    gViewport[0] = gViewport[1] = 0, gViewport[2] = viewW(), gViewport[3] = viewH();
    applyViewport();
    applyScissor();
}

extern "C" {

int __real_sceGxmEndScene(SceGxmContext* c, const SceGxmNotification* v, const SceGxmNotification* p);
int __wrap_sceGxmEndScene(SceGxmContext* c, const SceGxmNotification* v, const SceGxmNotification* p)
{
    if (gMarkSema < 0) return __real_sceGxmEndScene(c, v, p);
    static uint32_t n = 0;
    ++n;
    gMarks[n % kMarks] = SceneMark{n, sceKernelGetProcessTimeWide(), gPresentScene};
    const SceGxmNotification mv{markAt(n, 0), n}, mp{markAt(n, 1), n};
    const int r = __real_sceGxmEndScene(c, &mv, &mp);
    if (r >= 0) sceKernelSignalSema(gMarkSema, 1);
    else --n;
    return r;
}

SDL_GLContext __wrap_SDL_GL_CreateContext(SDL_Window*)
{
    initVitaGL();
    return reinterpret_cast<SDL_GLContext>(uintptr_t(1));
}
bool __wrap_SDL_GL_MakeCurrent(SDL_Window*, SDL_GLContext) { return true; }
bool __wrap_SDL_GL_DestroyContext(SDL_GLContext) { return true; }
bool __wrap_SDL_GL_SetAttribute(SDL_GLAttr, int) { return true; }
bool __wrap_SDL_GL_GetAttribute(SDL_GLAttr attr, int* value)
{
    if (!value) return false;
    switch (attr) {
    case SDL_GL_RED_SIZE: case SDL_GL_GREEN_SIZE: case SDL_GL_BLUE_SIZE: case SDL_GL_ALPHA_SIZE: *value = 8; break;
    case SDL_GL_DEPTH_SIZE: *value = 24; break;
    case SDL_GL_STENCIL_SIZE: *value = 8; break;
    case SDL_GL_DOUBLEBUFFER: *value = 1; break;
    case SDL_GL_CONTEXT_MAJOR_VERSION: *value = 3; break;
    case SDL_GL_CONTEXT_PROFILE_MASK: *value = SDL_GL_CONTEXT_PROFILE_ES; break;
    default: *value = 0;
    }
    return true;
}
bool __wrap_SDL_GL_SetSwapInterval(int interval)
{
    gSwapInterval = interval;
    if (gInit) vglWaitVblankStart(interval != 0 ? GL_TRUE : GL_FALSE);
    return true;
}
bool __wrap_SDL_GL_SwapWindow(SDL_Window*)
{
    DBGCHECK("before the swap");
    // gputime.txt: the frame's drawing waited for here, so the log has the GPU's own time a frame (to measure: the CPU
    // and the GPU no longer work at the same time)
    static const bool gpuTime = [] { SceIoStat st; return sceIoGetstat("ux0:data/hotd-rewrithe/gputime.txt", &st) >= 0; }();
    static uint64_t gpuUs = 0;
    if (gpuTime) {
        const uint64_t g0 = sceKernelGetProcessTimeWide();
        glFinish();
        gpuUs += sceKernelGetProcessTimeWide() - g0;
    }
    const uint64_t t0 = sceKernelGetProcessTimeWide();
    if (gSteady30) {   // (a frame shown for two refreshes at least: an even beat where some frames miss the 60)
        static int last = 0;
        while (int(sceDisplayGetVcount()) - last < 2 && int(sceDisplayGetVcount()) >= last) sceDisplayWaitVblankStart();
        last = int(sceDisplayGetVcount());
    }
    if (gSceneFbo) presentScene();
    else vglSwapBuffers(GL_FALSE);
    const uint64_t t1 = sceKernelGetProcessTimeWide();
    {   // SELECT + L: the world twin's mode (gTwinMode), on the press
        static bool held = false;
        SceCtrlData pad{};
        sceCtrlPeekBufferPositive(0, &pad, 1);
        const bool now = (pad.buttons & SCE_CTRL_SELECT) && (pad.buttons & SCE_CTRL_LTRIGGER);
        if (now && !held) {
            gTwinMode = (gTwinMode + 1) % 3;
            static const char* const kNames[] = {"for the opaque runs (the default)", "off: every world draw with discards",
                                                 "for every arcade draw (a measure: see-through texels drawn)"};
            SDL_Log("vita: SELECT + L: the world program's twin without discards %s", kNames[gTwinMode]);
        }
        held = now;
        static bool heldR = false;
        const bool nowR = (pad.buttons & SCE_CTRL_SELECT) && (pad.buttons & SCE_CTRL_RTRIGGER);
        if (nowR && !heldR) {
            gSteady30 = !gSteady30;
            SDL_Log("vita: SELECT + R: the frame rate %s", gSteady30 ? "steady at 30" : "free (up to 60)");
        }
        heldR = nowR;
    }
    DBGCHECK("after the swap");
    static uint64_t since = t1, swapUs = 0, draws = 0, opaque = 0, verts = 0, bytes = 0;
    static unsigned frames = 0;
    gStepSum += uint64_t(gStep);
    swapUs += t1 - t0, draws += gDraws, opaque += gOpaqueDraws, verts += gVerts, bytes += gUploadBytes, ++frames;
    gDraws = 0, gOpaqueDraws = 0, gVerts = 0, gUploadBytes = 0;
    if (t1 - since >= 1000000) {
        const double s = double(t1 - since) / 1e6, f = double(frames);
        SDL_Log("vita perf: %.1f fps, a frame %.1f ms (%.1f of it in the swap: the GPU), %.0f draws (%.0f without discards, "
                "twin mode %d), %.0fK vertices, %.0f KB uploaded a frame", f / s, s * 1000.0 / f, double(swapUs) / 1000.0 / f,
                double(draws) / f, double(opaque) / f, gTwinMode, double(verts) / f / 1000.0, double(bytes) / f / 1024.0);
        auto ms = [&](hotd::vitaperf::Slot k) { return double(gSlotUs[k]) / 1000.0 / f; };
        using namespace hotd::vitaperf;
        SDL_Log("vita perf:   CPU a frame: logic %.1f ms, sound %.1f, view %.1f (its GL draw %.1f), HUD under %.1f, HUD %.1f, "
                "menu %.1f; the largest upload %s %d x %d (%u KB, %u times)", ms(Logic), ms(Sound), ms(View), ms(Gl3d),
                ms(HudUnder), ms(Hud), ms(Menu), gBigUp.what, gBigUp.w, gBigUp.h, unsigned(gBigUp.bytes >> 10), gBigUp.n);
        SDL_Log("vita perf:   the view's parts: set-up %.1f ms, world %.1f, the game's models %.1f, matching %.1f, skins %.1f, "
                "the rest %.1f; %.1f skins rebuilt and %.1f ROM pages read from the card a frame", ms(Lap0), ms(Lap1),
                ms(Lap2), ms(Lap3), ms(Lap4), ms(Lap5), double(gCounts[SkinRebuilds].exchange(0)) / f,
                double(gCounts[RomPages].exchange(0)) / f);
        SDL_Log("vita perf:   in the HUD: the 2D layer composed %.1f ms, sent %.1f; the frame outside these parts %.1f ms",
                ms(HudCells), ms(HudSend), s * 1000.0 / f - double(swapUs) / 1000.0 / f - ms(Logic) - ms(Sound) - ms(View) -
                ms(HudUnder) - ms(Hud) - ms(Menu));
        if (gpuTime) SDL_Log("vita perf:   gputime.txt: the wait for the GPU at the frame's end %.1f ms", double(gpuUs) / 1000.0 / f);
        gpuUs = 0;
        SDL_Log("vita perf:   the game's loop: after the swap and the events %.1f ms, the ticks %.1f, the picture %.1f, the swap "
                "and this log %.1f", ms(LoopEvents), ms(LoopTicks), ms(LoopDraw), ms(LoopEnd));
        {
            const double gf = std::max(1.0, double(gGpuFrames.exchange(0)));
            SDL_Log("vita perf:   the GPU: vertices %.1f ms, pixels %.1f (without the stretch); the picture's size %d/%d now, %.1f on "
                    "average", double(gGpuVtxSum.exchange(0)) / 1000.0 / gf, double(gGpuPixSum.exchange(0)) / 1000.0 / gf, gStep, kFull,
                    double(gStepSum) / f);
            gStepSum = 0;
            static int every = 0;
            if (++every % 5 == 0) {
                const struct mallinfo mi = mallinfo();
                SDL_Log("vita perf:   memory: heap %u MB used, %u free; graphics %u MB free (textures %u MB in %u, buffers %u MB in %u)",
                        unsigned(mi.uordblks >> 20), unsigned(mi.fordblks >> 20), unsigned(vglMemFree(VGL_MEM_ALL) >> 20),
                        unsigned(gTexTotal >> 20), unsigned(gTexBytes.size()), unsigned(gBufTotal >> 20), unsigned(gBufBytes.size()));
            }
        }
        {
            const double fr = double(gSndFrames.exchange(0)), calls = double(gSndCalls.exchange(0));
            const double mixUs = double(gSndMixUs.exchange(0)), boardUs = double(gSndBoardUs.exchange(0));
            const double waitUs = double(gSndWaitUs.exchange(0)), real = fr / 44100.0 * 1e6;
            SDL_Log("vita perf:   sound thread: %.0f%% of real time (the arcade board %.0f%%, the lock's wait %.0f%%), worst "
                    "callback %u%%; %.0f callbacks of %.0f frames, %.0f frames in %.2f s", real > 0 ? 100.0 * mixUs / real : 0.0,
                    real > 0 ? 100.0 * boardUs / real : 0.0, real > 0 ? 100.0 * waitUs / real : 0.0,
                    unsigned(gSndWorstUs.exchange(0)), calls, calls > 0 ? fr / calls : 0.0, fr, s);
        }
        for (uint64_t& u : gSlotUs) u = 0;
        gBigUp = BigUp{};
        since = t1, swapUs = draws = opaque = verts = bytes = 0, frames = 0;
    }
    return true;
}
SDL_FunctionPointer __wrap_SDL_GL_GetProcAddress(const char* name)
{
    if (!name) return nullptr;
    for (const Proc& p : kProcs)
        if (!std::strcmp(p.name, name)) return reinterpret_cast<SDL_FunctionPointer>(p.fn);
    return reinterpret_cast<SDL_FunctionPointer>(vglGetProcAddress(name));
}

} // extern "C"
