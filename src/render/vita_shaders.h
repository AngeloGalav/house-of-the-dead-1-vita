// vita (docs/vita.md): the renderer's GLSL 3.30 programs as Cg for the PS Vita (vitaGL + vitaShaRK). The game keeps
// sending its GLSL text through gl::ShaderSource; render/gl_vita.cpp finds the Cg program written for that text here
// (by the strings it must contain) and compiles that instead. No game code changes.
//
// Conventions of the Cg here (render/gl_vita.cpp provides them at every draw):
//   aVid           a float vertex attribute at location 15 holding the vertex's index (gl_VertexID)
//   vglFrag        float4: GL's gl_FragCoord.y = vglFrag.x * WPOS.y + vglFrag.y (GXM's origin is the top left)
//   vglAtlas       float4: a texture array drawn as a 2D atlas: layer width, height, layers per row, 0
//   vglAtlasInv    float4: 1 / the atlas's width, height
//   matrices       GL's column-major uploads are Cg's transposes: GL's M * v is mul(v, M) here
#pragma once

#include <vector>

namespace hotd::vita {

struct CgShader {
    const char* name;
    bool fragment;
    const char* const* needles;   // every one of these is in the GLSL text (null-terminated list)
    const char* cg;
    const char* const* attribs;   // vertex programs: the attribute names by location (null-terminated; may skip with "")
};

const std::vector<CgShader>& cgShaders();

// the Cg for a GLSL source (null: none written for it)
const CgShader* cgFor(const char* glsl, bool fragment);

// the lean world fragment program without its discards (null for any other): render/gl_vita.cpp links a second world
// program with it and draws with that the runs of arcade polygons that need none (no see-through 15, no checker), so the
// GPU's hidden-surface removal stays on for them. Renderer::draw says what each draw is (kWorldOther after)
const CgShader* opaqueTwin(const CgShader* fs);
enum WorldDraw { kWorldOther, kWorldArcadeCut, kWorldArcadeOpaque };
void worldDraw(WorldDraw kind);

// the game's picture size (util/vita_app.cpp: 736 x 416, a little over half the screen's pixels; res960.txt the
// screen's 960 x 544): what SDL_GetWindowSize* report; render/gl_vita.cpp draws framebuffer 0 there and stretches it
int viewW();
int viewH();
void setViewSize(int w, int h);
// framebuffer 0 the screen itself, 960 x 544 (the menus), or the game's picture again: between two frames
void fullView(bool on);

// the texels of the 2D texture bound on the active unit (RGBA8: linear, rows of the width rounded up to 8), to write a
// few of them in place: vitaGL's glTexSubImage2D copies the whole texture first when it was drawn lately
void* boundTexels();

// the texture bound on the active unit, uploaded with two shades 0-15 a byte (the even x low), read by the GPU as its
// 4-bit palette format from now on: twice as wide, r the shade (16 x shade + 8) / 255, a 0 for the shade 15. After the
// texture's own settings (nearest). False: left as it was
bool boundAsP4();

// n float4 of the bound program's uniform (gl.h has no glUniform4fv)
void uniform4v(int loc, int n, const float* x);

} // namespace hotd::vita
