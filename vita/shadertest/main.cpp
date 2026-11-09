// The Vita build's shader test (CMakeLists.txt here): every program of render/vita_shaders.cpp and every probe file
// (probes/*.v = vertex, *.f = fragment) through vitaShaRK; the messages in ux0:data/hotd-shadertest/log.txt
#include "render/vita_shaders.h"

#include <psp2/io/dirent.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <vitashark.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static FILE* gLog;

static bool compile(const char* name, const char* src, bool frag)
{
    uint32_t size = uint32_t(std::strlen(src));
    SceGxmProgram* p = shark_compile_shader_extended(src, &size, frag ? SHARK_FRAGMENT_SHADER : SHARK_VERTEX_SHADER,
                                                     SHARK_OPT_FAST, 0, 0, 0);
    const SceShaccCgCompileOutput* out = shark_get_internal_compile_output();
    std::fprintf(gLog, "%s %s (%s): %s", p ? "OK  " : "FAIL", name, frag ? "fragment" : "vertex",
                 p ? "" : "\n");
    if (p) std::fprintf(gLog, "%u bytes\n", size);
    for (int i = 0; out && i < out->diagnosticCount; ++i) {
        const SceShaccCgDiagnosticMessage* m = &out->diagnostics[i];
        std::fprintf(gLog, "    %u:%u: %s\n", m->location ? unsigned(m->location->lineNumber) : 0,
                     m->location ? unsigned(m->location->columnNumber) : 0, m->message ? m->message : "");
    }
    shark_clear_output();
    std::fflush(gLog);
    return p != nullptr;
}

int main()
{
    sceIoMkdir("ux0:data/hotd-shadertest", 0777);
    gLog = std::fopen("ux0:data/hotd-shadertest/log.txt", "w");
    if (!gLog) return 1;
    SceIoStat st;
    if (sceIoGetstat("ur0:data/libshacccg.suprx", &st) < 0) std::fprintf(gLog, "ur0:data/libshacccg.suprx is missing\n");
    if (shark_init(nullptr) < 0) {
        std::fprintf(gLog, "shark_init failed\n");
        std::fclose(gLog);
        sceKernelExitProcess(0);
        return 0;
    }
    int ok = 0, fail = 0;
    for (const hotd::vita::CgShader& p : hotd::vita::cgShaders())
        (compile(p.name, p.cg, p.fragment) ? ok : fail)++;
    if (SceUID d = sceIoDopen("app0:probes"); d >= 0) {
        SceIoDirent e;
        while (sceIoDread(d, &e) > 0) {
            const std::string n = e.d_name;
            FILE* f = std::fopen(("app0:probes/" + n).c_str(), "rb");
            if (!f) continue;
            std::string s;
            char buf[4096];
            for (size_t k; (k = std::fread(buf, 1, sizeof buf, f)) > 0;) s.append(buf, k);
            std::fclose(f);
            (compile(n.c_str(), s.c_str(), n.size() > 2 && n.compare(n.size() - 2, 2, ".f") == 0) ? ok : fail)++;
        }
        sceIoDclose(d);
    }
    std::fprintf(gLog, "DONE: %d compiled, %d failed\n", ok, fail);
    std::fclose(gLog);
    shark_end();
    sceKernelExitProcess(0);
    return 0;
}
