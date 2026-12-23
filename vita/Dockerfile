# The PS Vita build environment of The House of the Dead: ReWrithe (docs/vita.md).
#
# VitaSDK pinned by digest (a tag moves), vitaGL built from a pinned commit, and the third-party sources the
# desktop CI fetches (.github/workflows/release.yml), at the same commits. Nothing of the game's data is in here.
#   vita/build.sh builds this image by itself (tag hotd-vita-build:<hash of this file>).
FROM vitasdk/vitasdk@sha256:acd15285e1ae473e925c6f83fa41e2de45eb8b9e8ba89be7df03e194c35c11d3

# vitaGL: the commit sh2-vita measured on a console. NO_DEBUG (no per-call error checks), NO_SPLASHSCREEN (no boot
# splash), HAVE_VERTEX_LAYOUT_CACHE (a draw with the vertex layout of the last ones skips the shader patcher); the
# README's "may crash" speed hacks left out. libvitaGL_debug.a: the same with its checks and every GL error
# logged through sceClibPrintf (vita/build.sh gldebug).
ARG VITAGL_COMMIT=c2b3b8ab9cf7a3b2a12671fffc09dcb7cd68c56c
ARG VITAGL_FLAGS="NO_DEBUG=1 NO_SPLASHSCREEN=1 HAVE_VERTEX_LAYOUT_CACHE=1"
ARG MUSASHI_COMMIT=313ebf1bd9f4d0d93341eb5ce21fd8a119e9dbdd
ARG DR_LIBS_COMMIT=51e61d308dde6b437fce0c5fabb32cd86b40f4d7
ARG STB_COMMIT=4e9b368bfc071e97206ea5c6adba68dd0cbf8897
ARG MAME_TAG=mame0289

ENV HOTD_DEPS=/opt/hotd-deps
SHELL ["/bin/bash", "-o", "pipefail", "-c"]

RUN apt-get update -qq && apt-get install -y -qq --no-install-recommends python3 unzip zip vorbis-tools ca-certificates \
    && rm -rf /var/lib/apt/lists/*

RUN git clone -q https://github.com/Rinnegatamante/vitaGL.git /tmp/vitagl \
    && git -C /tmp/vitagl checkout -q "$VITAGL_COMMIT" \
    && make -C /tmp/vitagl -j"$(nproc)" $VITAGL_FLAGS \
    && cp /tmp/vitagl/libvitaGL.a "$VITASDK/arm-vita-eabi/lib/" \
    && cp /tmp/vitagl/source/vitaGL.h "$VITASDK/arm-vita-eabi/include/" \
    && echo "$VITAGL_COMMIT $VITAGL_FLAGS" > "$VITASDK/arm-vita-eabi/lib/vitaGL.stamp" \
    && make -C /tmp/vitagl clean >/dev/null \
    && make -C /tmp/vitagl -j"$(nproc)" NO_SPLASHSCREEN=1 LOG_ERRORS=1 \
    && cp /tmp/vitagl/libvitaGL.a "$VITASDK/arm-vita-eabi/lib/libvitaGL_debug.a" \
    && rm -rf /tmp/vitagl

# the arcade sound board (Musashi without its FPU / MMU files: the repo's stand-ins replace them; MAME's SCSP), OGG
# music (stb_vorbis), MP3 music (dr_mp3). m68kops.c / .h generated here with the host compiler (a cross build cannot
# run m68kmake: HOTD_M68KOPS_DIR)
RUN mkdir -p "$HOTD_DEPS" && cd "$HOTD_DEPS" \
    && git clone -q https://github.com/kstenerud/Musashi musashi && git -C musashi checkout -q "$MUSASHI_COMMIT" \
    && rm -rf musashi/m68kfpu.c musashi/m68kmmu.h musashi/softfloat musashi/.git \
    && git clone -q https://github.com/mackron/dr_libs dr_libs && git -C dr_libs checkout -q "$DR_LIBS_COMMIT" \
    && rm -rf dr_libs/.git \
    && git clone -q https://github.com/nothings/stb stb && git -C stb checkout -q "$STB_COMMIT" && rm -rf stb/.git \
    && mkdir -p mame_scsp && for f in scsp.cpp scsp.h scspdsp.cpp scspdsp.h; do \
         curl -fsSL -o "mame_scsp/$f" "https://raw.githubusercontent.com/mamedev/mame/$MAME_TAG/src/devices/sound/$f"; done \
    && mkdir -p m68kgen && gcc -O1 -w -o /tmp/m68kmake musashi/m68kmake.c \
    && /tmp/m68kmake m68kgen musashi/m68k_in.c && rm /tmp/m68kmake \
    && chmod -R a+rX "$HOTD_DEPS"
