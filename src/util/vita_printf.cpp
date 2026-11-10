// vita (docs/vita.md): the printf family on stb_sprintf. VitaSDK's newlib has no C99 formats (%zu, %td, %jd): it printed
// "zu" and then read the wrong argument (a crash in _svfprintf_r at the first "%zu ... %s"). The game (and SDL, which
// formats through vsnprintf) use them throughout, so every call is linked here instead (-Wl,--wrap, CMakeLists.txt).
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define STB_SPRINTF_IMPLEMENTATION
#define STB_SPRINTF_STATIC
#include "stb_sprintf.h"

namespace {
char* toFile(const char* buf, void* user, int len)
{
    std::fwrite(buf, 1, size_t(len), static_cast<FILE*>(user));
    return const_cast<char*>(buf);
}
int fileOut(FILE* f, const char* fmt, va_list ap)
{
    char buf[STB_SPRINTF_MIN];
    return stbsp_vsprintfcb(toFile, f, buf, fmt, ap);
}
} // namespace

extern "C" {

int __wrap_vsnprintf(char* b, size_t n, const char* fmt, va_list ap) { return stbsp_vsnprintf(b, int(n > 0x7FFFFFFF ? 0x7FFFFFFF : n), fmt, ap); }
int __wrap_vsprintf(char* b, const char* fmt, va_list ap) { return stbsp_vsprintf(b, fmt, ap); }
int __wrap_vfprintf(FILE* f, const char* fmt, va_list ap) { return fileOut(f, fmt, ap); }
int __wrap_vprintf(const char* fmt, va_list ap) { return fileOut(stdout, fmt, ap); }
int __wrap_snprintf(char* b, size_t n, const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int r = __wrap_vsnprintf(b, n, fmt, ap);
    va_end(ap);
    return r;
}
int __wrap_sprintf(char* b, const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int r = stbsp_vsprintf(b, fmt, ap);
    va_end(ap);
    return r;
}
int __wrap_fprintf(FILE* f, const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int r = fileOut(f, fmt, ap);
    va_end(ap);
    return r;
}
int __wrap_printf(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int r = fileOut(stdout, fmt, ap);
    va_end(ap);
    return r;
}
int __wrap_vasprintf(char** out, const char* fmt, va_list ap)
{
    va_list ap2;
    va_copy(ap2, ap);
    const int n = stbsp_vsnprintf(nullptr, 0, fmt, ap2);
    va_end(ap2);
    *out = static_cast<char*>(std::malloc(size_t(n) + 1));
    if (!*out) return -1;
    return stbsp_vsnprintf(*out, n + 1, fmt, ap);
}
int __wrap_asprintf(char** out, const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int r = __wrap_vasprintf(out, fmt, ap);
    va_end(ap);
    return r;
}

} // extern "C"
