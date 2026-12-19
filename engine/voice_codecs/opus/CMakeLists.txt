#//-----------------------------------------------------------------------------
#//	vaudio_opus: voice codec built on Opus's CELT layer (Opus custom modes).
#//-----------------------------------------------------------------------------

cmake_minimum_required(VERSION 3.16)
project(vaudio_opus_client C CXX)
set(SRCDIR "${CMAKE_SOURCE_DIR}")
set(CMAKE_MODULE_PATH ${SRCDIR}/cmake)
set(OUTBINNAME "vaudio_opus_client")
set(OUTBINDIR ${SRCDIR}/../game/bin)

# Opus as a static, position-independent library with custom modes (arbitrary rates/frame sizes).
# Added before the Source base scripts so the engine's compile flags don't leak into it.
set(OPUS_CUSTOM_MODES ON CACHE BOOL "" FORCE)
set(OPUS_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_CMAKE_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
# RmlUi puts BUILD_SHARED_LIBS=ON in the cache, which Opus honors; shadow it locally so Opus is static.
set(BUILD_SHARED_LIBS OFF)
add_subdirectory(${SRCDIR}/thirdparty/opus-1.6.1 ${CMAKE_CURRENT_BINARY_DIR}/opus EXCLUDE_FROM_ALL)

include(${CMAKE_MODULE_PATH}/detect_platform.cmake)
include(${CMAKE_MODULE_PATH}/source_dll_base.cmake)

target_include_directories(${OUTBINNAME} PRIVATE
    ${SRCDIR}/engine
    ${SRCDIR}/engine/audio/public
    ${SRCDIR}/engine/voice_codecs/frame_encoder
    ${SRCDIR}/thirdparty/opus-1.6.1/include)

# Expose the opus_custom_* declarations in opus_custom.h.
target_compile_definitions(${OUTBINNAME} PRIVATE ENABLE_OPUS_CUSTOM_API)

target_sources(${OUTBINNAME} PRIVATE
    "voiceencoder_opus.cpp"
    "${SRCDIR}/engine/voice_codecs/frame_encoder/voice_codec_frame.cpp")

target_link_libraries(${OUTBINNAME} opus)
