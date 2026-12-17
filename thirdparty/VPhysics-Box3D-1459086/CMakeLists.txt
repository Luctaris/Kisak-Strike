#//-----------------------------------------------------------------------------
#//	VPhysics-Box3D for Kisak-Strike
#//
#//	vphysics reimplemented on the Box3D physics engine. Replaces upstream's
#//	CMakeLists.txt: uses Kisak's public headers and links Kisak's own
#//	libtier0 / libvstdlib / tier1 / mathlib instead of Source SDK 2013.
#//	See README.kisak.md.
#//
#//	Output: game/bin/linux64/vphysics_box3d_client.so
#//	Enable: cmake -DUSE_BOX3D_PHYSICS=1
#//-----------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.16)
project(vphysics_box3d C CXX)
set(SRCDIR "${CMAKE_SOURCE_DIR}")
set(CMAKE_MODULE_PATH ${SRCDIR}/cmake)
set(OUTBINNAME "vphysics_box3d_client")
set(OUTBINDIR ${SRCDIR}/../game/bin)

include(${CMAKE_MODULE_PATH}/detect_platform.cmake)
include(${CMAKE_MODULE_PATH}/source_dll_base.cmake)

set(VB3D_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src")
set(BOX3D_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/box3d")
set(QHULL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/qhull")

# Kisak compiles everything with -ffast-math. Nothing in here may be: Box3D relies on isfinite/NaN checks and
# upstream builds without it. -ffp-contract=off is Box3D's own setting (no FMA contraction).
set(VB3D_FP_FLAGS -fno-fast-math -ffp-contract=off)

#----- Box3D (C17)
file(GLOB BOX3D_SOURCES "${BOX3D_DIR}/src/*.c")
add_library(vphysics_box3d_box3d STATIC ${BOX3D_SOURCES})
target_include_directories(vphysics_box3d_box3d PUBLIC "${BOX3D_DIR}/include" PRIVATE "${BOX3D_DIR}/src")
set_target_properties(vphysics_box3d_box3d PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
target_compile_options(vphysics_box3d_box3d PRIVATE -O2 ${VB3D_FP_FLAGS} -w)
target_link_libraries(vphysics_box3d_box3d PUBLIC m)

#----- qhull (used by the compact surface builder)
add_library(vphysics_box3d_qhull STATIC
    ${QHULL_DIR}/geom.c
    ${QHULL_DIR}/geom2.c
    ${QHULL_DIR}/global.c
    ${QHULL_DIR}/io.c
    ${QHULL_DIR}/mem.c
    ${QHULL_DIR}/merge.c
    ${QHULL_DIR}/poly.c
    ${QHULL_DIR}/poly2.c
    ${QHULL_DIR}/qhull.c
    ${QHULL_DIR}/qset.c
    ${QHULL_DIR}/stat.c
    ${QHULL_DIR}/user.c
    ${VB3D_SRC}/compact_builder/qhull_sort.cpp
)
target_include_directories(vphysics_box3d_qhull SYSTEM PUBLIC "${QHULL_DIR}")
target_compile_definitions(vphysics_box3d_qhull PUBLIC qh_NOtrace)
set_target_properties(vphysics_box3d_qhull PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden)
target_compile_options(vphysics_box3d_qhull PRIVATE ${VB3D_FP_FLAGS} -w
    "SHELL:-include ${VB3D_SRC}/compact_builder/qhull_sort.h")

#----- vphysics
target_sources(${OUTBINNAME} PRIVATE
    ${VB3D_SRC}/vphysics/box3d_setup.cpp
    ${VB3D_SRC}/vphysics/conversion.cpp
    ${VB3D_SRC}/vphysics/create_interface.cpp
    ${VB3D_SRC}/vphysics/parse_file.cpp
    ${VB3D_SRC}/vphysics/physics.cpp
    ${VB3D_SRC}/vphysics/physics_car_system.cpp
    ${VB3D_SRC}/vphysics/physics_collide.cpp
    ${VB3D_SRC}/vphysics/physics_collision.cpp
    ${VB3D_SRC}/vphysics/physics_collision_set.cpp
    ${VB3D_SRC}/vphysics/physics_constraint.cpp
    ${VB3D_SRC}/vphysics/physics_constraint_solver.cpp
    ${VB3D_SRC}/vphysics/physics_controller.cpp
    ${VB3D_SRC}/vphysics/physics_environment.cpp
    ${VB3D_SRC}/vphysics/physics_filter_table.cpp
    ${VB3D_SRC}/vphysics/physics_fluid_controller.cpp
    ${VB3D_SRC}/vphysics/physics_friction_snapshot.cpp
    ${VB3D_SRC}/vphysics/physics_motion_controller.cpp
    ${VB3D_SRC}/vphysics/physics_object.cpp
    ${VB3D_SRC}/vphysics/physics_object_pair_hash.cpp
    ${VB3D_SRC}/vphysics/physics_player_controller.cpp
    ${VB3D_SRC}/vphysics/physics_polyhedron.cpp
    ${VB3D_SRC}/vphysics/physics_shadow_controller.cpp
    ${VB3D_SRC}/vphysics/physics_spring.cpp
    ${VB3D_SRC}/vphysics/physics_surface_props.cpp
    ${VB3D_SRC}/vphysics/physics_task_pool.cpp
    ${VB3D_SRC}/vphysics/physics_trace.cpp
    ${VB3D_SRC}/vphysics/physics_vehicle_controller.cpp
    ${VB3D_SRC}/vphysics/physics_virtual_mesh.cpp
    ${VB3D_SRC}/vphysics/vphysics_key_parser.cpp
    ${VB3D_SRC}/vphysics/vphysics_saverestore.cpp
    ${VB3D_SRC}/compact_builder/compact_surface.cpp
    ${VB3D_SRC}/compact_builder/qhull_build.c
    ${VB3D_SRC}/compact_builder/surface_builder_ledge_soup.cpp
    ${VB3D_SRC}/compact_builder/surface_builder_pointsoup.cpp
    ${VB3D_SRC}/compact_builder/template_polygon.cpp
)
target_include_directories(${OUTBINNAME} PRIVATE "${VB3D_SRC}" "${VB3D_SRC}/vphysics")
target_compile_definitions(${OUTBINNAME} PRIVATE
    VPHYSICS_VERSION="1459086-kisak" VPHYSICS_BOX3D_VERSION="042be585" VPHYSICS_PLATFORM="linux-x64")
set_target_properties(${OUTBINNAME} PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
    C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
target_compile_options(${OUTBINNAME} PRIVATE -fpic ${VB3D_FP_FLAGS}
    $<$<COMPILE_LANGUAGE:CXX>:-Wno-deprecated-declarations>
    $<$<COMPILE_LANGUAGE:CXX>:-Wno-register>
    $<$<COMPILE_LANGUAGE:CXX>:-Wno-volatile>
    $<$<COMPILE_LANGUAGE:CXX>:-Wno-deprecated-enum-enum-conversion>)
set_source_files_properties("${VB3D_SRC}/compact_builder/qhull_build.c" PROPERTIES COMPILE_OPTIONS "-w")
target_link_options(${OUTBINNAME} PRIVATE -Wl,--no-undefined)

#Linker: Kisak's own libs, then Box3D and qhull
find_package(Threads REQUIRED)
target_link_libraries(${OUTBINNAME} mathlib_client tier2_client libvstdlib_client
    vphysics_box3d_box3d vphysics_box3d_qhull Threads::Threads)
