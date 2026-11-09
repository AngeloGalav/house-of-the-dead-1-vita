# A test homebrew (docs/vita.md): compiles every Cg program the Vita build uses (src/render/vita_shaders.cpp) and the
# probes in probes/ with vitaShaRK, and writes the compiler's messages to ux0:data/hotd-shadertest/log.txt. Runs on a
# console or in Vita3K (with libshacccg.suprx in ur0:data). Built by vita/build.sh shadertest.
cmake_minimum_required(VERSION 3.16)
project(hotd_shadertest C CXX)
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)
set(CMAKE_CXX_STANDARD 20)
add_executable(shadertest main.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../../src/render/vita_shaders.cpp)
target_include_directories(shadertest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../src)
target_link_libraries(shadertest vitashark SceShaccCgExt taihen_stub SceShaccCg_stub SceKernelDmacMgr_stub
    SceSysmodule_stub SceLibKernel_stub SceIofilemgr_stub stdc++ m c)
vita_create_self(eboot.bin shadertest UNSAFE)
file(GLOB PROBES ${CMAKE_CURRENT_SOURCE_DIR}/probes/*)
set(PROBE_FILES "")
foreach(p ${PROBES})
    get_filename_component(n ${p} NAME)
    list(APPEND PROBE_FILES FILE ${p} probes/${n})
endforeach()
vita_create_vpk(shadertest.vpk HOTD00099 eboot.bin VERSION 01.00 NAME "HOTD shader test" ${PROBE_FILES})
