#//-----------------------------------------------------------------------------
#//	STDSHADER_DBG.VPC
#//
#//	Project Script
#//-----------------------------------------------------------------------------

# The debug shaders, for mat_fillrate, mat_normalmaps, mat_showenvmapmask,
# mat_debugdepth and mat_luxels. The material system always loads this library.

cmake_minimum_required(VERSION 3.16)
project(stdshader_dbg_client)
set(SRCDIR "${CMAKE_SOURCE_DIR}")
set(CMAKE_MODULE_PATH ${SRCDIR}/cmake)
set(OUTBINNAME "stdshader_dbg_client")
set(OUTBINDIR ${SRCDIR}/../game/bin)
set(STDSHADERSDIR ${CMAKE_CURRENT_SOURCE_DIR}/..)

include(${CMAKE_MODULE_PATH}/detect_platform.cmake)
include(${CMAKE_MODULE_PATH}/source_dll_base.cmake)

include_directories(${STDSHADERSDIR}/fxctmp9)
include_directories(${STDSHADERSDIR}/vshtmp9)
include_directories(${STDSHADERSDIR}/..)
add_definitions(-DSTDSHADER_DBG_DLL_EXPORT -DFAST_MATERIALVAR_ACCESS)

target_sources(${OUTBINNAME} PRIVATE "${STDSHADERSDIR}/BaseVSShader.cpp")
target_sources(${OUTBINNAME} PRIVATE "${STDSHADERSDIR}/debugdepth.cpp")
target_sources(${OUTBINNAME} PRIVATE "${STDSHADERSDIR}/DebugDrawEnvmapMask.cpp")
target_sources(${OUTBINNAME} PRIVATE "${STDSHADERSDIR}/debugluxel.cpp")
target_sources(${OUTBINNAME} PRIVATE "${STDSHADERSDIR}/debugnormalmap.cpp")
target_sources(${OUTBINNAME} PRIVATE "${STDSHADERSDIR}/debugtangentspace.cpp")
target_sources(${OUTBINNAME} PRIVATE "${STDSHADERSDIR}/fillrate.cpp")

target_link_libraries(${OUTBINNAME} mathlib_client shaderlib_client libvstdlib_client)
