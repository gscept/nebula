#-------------------------------------------------------------------------------
# Physics using PhysX 5.x
#-------------------------------------------------------------------------------

nebula_begin_lib(physics)

target_include_directories(physics PUBLIC ${FIPS_DEPLOY_DIR}/physx/include ${CMAKE_CURRENT_SOURCE_DIR} ${CODE_ROOT}/physics)
target_link_libraries(physics PxLibs) 
target_precompile_headers(physics PRIVATE [["foundation/stdneb.h"]])

# The physics subsystem is format agnostic, the optional format readers under physics/formats
# pull in the dependencies of the formats that are enabled
fips_deps(foundation resource nflatbuffer input imgui)
if (N_ENABLE_PHYSICS_FORMAT_NVX)
    target_include_directories(physics PUBLIC ${CODE_ROOT}/render)
endif()

fips_files(physicsinterface.h physicsinterface.cc)
fips_dir(physics)
fips_files( 
            actorcontext.cc
            actorcontext.h
            charactercontext.cc
            charactercontext.h
            jointcontext.cc
            jointcontext.h
            scenequery.cc
            scenequery.h
            streamactorpool.cc
            streamactorpool.h
            callbacks.cc
            callbacks.h
            debugui.cc
            debugui.h
            geometry.cc
            geometry.h
            cooking.cc
            cooking.h
            utils.h
            visualdebugger.cc
            visualdebugger.h
            physxstate.cc
            physxstate.h
            omnipvdsocketstream.h
            )
fips_dir(physics/formats GROUP formats)
    fips_files(formats.h formats.cc)
    if (N_ENABLE_PHYSICS_FORMAT_NVX)
        fips_files(nvx.cc)
    endif()
    if (N_ENABLE_PHYSICS_FORMAT_DDS)
        fips_files(dds.cc)
    endif()
nebula_flatc(SYSTEM physics/actor.fbs physics/collisions.fbs physics/material.fbs physics/constraints.fbs)
nebula_end_lib()

# OmniPVD streaming to opvd-viewer (-omnipvd): PhysX loads the OmniPVD runtime as a
# shared library at runtime, the deployed SDK has neither it nor its headers, so both
# come from the PhysX checkout next to nebula (the one 'fips physx' builds from)
get_filename_component(N_PHYSX_SOURCE_DIR "${FIPS_ROOT_DIR}/../physx/physx" ABSOLUTE)
if (EXISTS "${N_PHYSX_SOURCE_DIR}/pvdruntime/src/OmniPvdWriterImpl.cpp")
    file(GLOB N_PVDRUNTIME_SOURCES "${N_PHYSX_SOURCE_DIR}/pvdruntime/src/*.cpp")
    add_library(PVDRuntime_64 SHARED ${N_PVDRUNTIME_SOURCES})
    target_include_directories(PVDRuntime_64 PRIVATE "${N_PHYSX_SOURCE_DIR}/pvdruntime/include" "${N_PHYSX_SOURCE_DIR}/pvdruntime/src")
    set_target_properties(PVDRuntime_64 PROPERTIES FOLDER "physics")
    if (NOT FIPS_WINDOWS)
        target_compile_options(PVDRuntime_64 PRIVATE -w)
    endif()
    # next to the executables, where PhysxState loads it from (bin:)
    fips_config_output_directory(PVDRuntime_64)
    add_dependencies(physics PVDRuntime_64)
    target_include_directories(physics PRIVATE "${N_PHYSX_SOURCE_DIR}/pvdruntime/include")
    target_compile_definitions(physics PRIVATE N_PHYSX_OMNIPVD=1)
else()
    message(STATUS "PhysX source not found at ${N_PHYSX_SOURCE_DIR}, -omnipvd is not available")
endif()
