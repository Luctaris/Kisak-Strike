#//-----------------------------------------------------------------------------
#//	vaudio_miniaudio: open-source MP3 decoder module
#//-----------------------------------------------------------------------------

cmake_minimum_required(VERSION 3.16)
project(vaudio_miniaudio_client C CXX)
set(SRCDIR "${CMAKE_SOURCE_DIR}")
set(CMAKE_MODULE_PATH ${SRCDIR}/cmake)
set(OUTBINNAME "vaudio_miniaudio_client")
set(OUTBINDIR ${SRCDIR}/../game/bin)

include(${CMAKE_MODULE_PATH}/detect_platform.cmake)
include(${CMAKE_MODULE_PATH}/source_dll_base.cmake)

target_include_directories(${OUTBINNAME} PRIVATE ${SRCDIR}/thirdparty/miniaudio-0.11.26)

# Only the decoder (MP3) is needed: strip devices, engine, encoders and other formats.
target_compile_definitions(${OUTBINNAME} PRIVATE
    MA_NO_DEVICE_IO MA_NO_ENGINE MA_NO_NODE_GRAPH MA_NO_RESOURCE_MANAGER
    MA_NO_GENERATION MA_NO_ENCODING MA_NO_WAV MA_NO_FLAC)

target_sources(${OUTBINNAME} PRIVATE
    "mp3_miniaudio.cpp"
    "miniaudio_impl.c")
