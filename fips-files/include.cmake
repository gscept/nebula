fips_ide_group(nebula)

if (CMAKE_VERSION VERSION_GREATER_EQUAL "3.31")
cmake_policy(SET CMP0175 OLD)
endif()
if (CMAKE_VERSION VERSION_GREATER_EQUAL "3.27")
cmake_policy(SET CMP0147 NEW)
endif()
if (CMAKE_VERSION VERSION_GREATER_EQUAL "4.0")
cmake_policy(SET CMP0184 NEW)
endif()
cmake_policy(SET CMP0079 NEW)

SET(NROOT ${CMAKE_CURRENT_LIST_DIR}/..)
SET(CODE_ROOT ${CMAKE_CURRENT_LIST_DIR}/code)

set (CMAKE_MODULE_PATH "${NROOT}/extlibs/scripts")

option(N_USE_PRECOMPILED_HEADERS "Use precompiled headers" OFF)
option(N_ENABLE_SHADER_COMMAND_GENERATION "Generate shader compile file for live shader reload" ON)
option(N_EDITOR "Build as an editor build" ON)
option(N_PUBLIC_BUILD "Build for players: PUBLIC_BUILD, without the http server, profiling and development paths" OFF)
option(N_USE_CHECKED_PHYSX "Use Checked PhysX in optimized builds" ON)
option(N_USE_COMPILETIME_PROJECT_ROOT "Embed the project and toolkit directories into binaries for development builds" ON)
option(N_SHADER_PROFILE_BUILDS "Profile shader compilation, slows down compilation time" OFF)
option(N_SHADER_SYMBOLS "Generate debug symbols for shader builds, disables optimizations" OFF)
option(N_SHADER_VALIDATION "Validate the shader output, slows down cimpilation time" ON)
option(N_SHADER_DEBUG "Output textual version of shader binary code to binary output folder" OFF)
option(N_DEBUG_SYMBOLS "Generate debug symbols for release builds" OFF)
option(N_SANITIZERS "Build with sanitizers (only supported on linux)" OFF)
option(N_ENABLE_TBUI "Build the tbui addon and its test app" OFF)
option(N_ENABLE_RMLUI "Build the rmlui addon (RmlUi HTML/CSS game UI)" OFF)
option(N_DISABLE_LIBDECOR "Do not let GLFW use libdecor for window decorations on Wayland" ON)

if (N_ENABLE_TBUI AND N_ENABLE_RMLUI)
    # both render in the StaticUI To Backbuffer subgraph, which takes a single callback
    message(FATAL_ERROR "N_ENABLE_TBUI and N_ENABLE_RMLUI are mutually exclusive")
endif()
option(N_ENABLE_PHYSICS_FORMAT_NVX "Compile the nvx mesh reader into the physics cooking layer" ON)
option(N_ENABLE_PHYSICS_FORMAT_DDS "Compile the DDS heightfield reader into the physics cooking layer" ON)

if (N_ENABLE_PHYSICS_FORMAT_NVX)
    add_compile_definitions(WITH_NEBULA_PHYSICS_FORMAT_NVX)
endif()
if (N_ENABLE_PHYSICS_FORMAT_DDS)
    add_compile_definitions(WITH_NEBULA_PHYSICS_FORMAT_DDS)
endif()

if (N_PUBLIC_BUILD)
    add_definitions(-DPUBLIC_BUILD=1)
endif()

if(N_USE_COMPILETIME_PROJECT_ROOT)
    # The project root is the directory fips was invoked from, and the toolkit
    # root is the nebula checkout this project imports. Both are known at
    # configure time, so nothing has to be read from a settings file.
    get_filename_component(nebula_toolkit_root "${NROOT}" ABSOLUTE)
    add_definitions(-DNEBULA_PROJECT_ROOT=\"${FIPS_PROJECT_DIR}\")
    add_definitions(-DNEBULA_TOOLKIT_ROOT=\"${nebula_toolkit_root}\")
endif()

if (N_SHADER_PROFILE_BUILDS)
    set(shader_compiler_args ${shader_compiler_args} "-p")
endif()

if (N_SHADER_SYMBOLS)
    set(shader_compiler_args ${shader_compiler_args} "-s")
else()
    set(shader_compiler_args ${shader_compiler_args} "-Ox")
endif()

if (N_SHADER_DEBUG)
    set(shader_compiler_args ${shader_compiler_args} "-d")
endif()

if (N_SHADER_VALIDATION)
    set(shader_compiler_args ${shader_compiler_args} "-v")
endif()

add_definitions(-DNEBULA_BINARY_FOLDER=\"${FIPS_PROJECT_DEPLOY_DIR}\")
add_definitions(-DNEBULA_BUILD_FOLDER=\"${FIPS_PROJECT_BUILD_DIR}\")

include(create_resource)
include(CMakeDependentOption)

string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" ARCH)
if(ARCH STREQUAL "amd64" OR ARCH STREQUAL "x86_64")
    set(ARCH "x86_64")
    add_definitions(-DNEBULA_SIMD_X64=1)
    set(WINDOWS_SIMD_FLAGS "/arch:AVX")
    # AVX2 and FMA, not -march=native: a binary has to run on other machines than the one that built it
    set(LINUX_SIMD_FLAGS "-march=x86-64-v3")
elseif(ARCH STREQUAL "arm64" OR ARCH STREQUAL "aarch64")
    set(ARCH "aarch64")
    set(WINDOWS_SIMD_FLAGS "/arch:NEON")
    set(LINUX_SIMD_FLAGS "-march=native")
    add_definitions(-DNEBULA_SIMD_AARCH64=1)
else()
    message(WARNING "Unsupported Architecture ${ARCH}")
endif()

if(FIPS_WINDOWS)
    set(CMAKE_MSVC_RUNTIME_CHECKS "$<$<CONFIG:Debug,RelWithDebInfo>:StackFrameErrorCheck;UninitializedVariable>")
    SET(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${WINDOWS_SIMD_FLAGS} /fp:fast /GS- /wd4324 /wd4100 /wd4996 /wd4458 /wd4201 /wd4505 /wd4244 /wd4018 /permissive- /Zc:rvalueCast /W3")
    SET(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${WINDOWS_SIMD_FLAGS} /fp:fast /GS-")
    SET(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG} /JMC")
    SET(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} /JMC")
    SET(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} /Qpar")
    if (N_DEBUG_SYMBOLS)
        set(CMAKE_EXE_LINKER_FLAGS_RELEASE "/DEBUG")
    endif()
    set(CMAKE_EXE_LINKER_FLAGS_DEBUG "/DEBUG:full")
    add_definitions(-D_SILENCE_CXX17_ITERATOR_BASE_CLASS_DEPRECATION_WARNING)
elseif(FIPS_LINUX)
    if (N_SANITIZERS)
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fsanitize=address,undefined ${LINUX_SIMD_FLAGS}")
        set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fsanitize=address,undefined ${LINUX_SIMD_FLAGS}")
        set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -fsanitize=address,undefined")
    endif()
    SET(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fpermissive ${LINUX_SIMD_FLAGS} -ffast-math -fPIC -fno-trapping-math -funsafe-math-optimizations -ffinite-math-only -mrecip=none -Wall")
    SET(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${LINUX_SIMD_FLAGS} -ffast-math -fPIC -fno-trapping-math -funsafe-math-optimizations -ffinite-math-only -mrecip=none -Wall")
    set(EXTERNAL_LIB_WARNING_FLAGS "-Wno-class-memaccess -Wno-comment -Wno-type-limits")
    set(CXX_WARNING_FLAGS "-Wno-sign-compare -Wno-unused-parameter -Wno-deprecated-copy -Wno-deprecated-volatile -Wno-unused-function -Wno-reorder-ctor -Wno-unknown-pragmas -Wno-ignored-pragmas -Wno-missing-braces -Wno-overloaded-virtual -Wno-unused-variable -Wno-tautological-constant-out-of-range-compare -Wno-unused-but-set-variable -Wno-inconsistent-missing-override -Wno-switch -Wno-nontrivial-memcall -Wno-deprecated-literal-operator -Wno-nan-infinity-disabled -Wno-unknown-warning-option ${EXTERNAL_LIB_WARNING_FLAGS}")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${CXX_WARNING_FLAGS} ")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -z noexecstack")

    
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(FIPS_WINDOWS_LTCG OFF)

OPTION(N_USE_AVX "Use AVX instructionset" ON)
OPTION(N_USE_FMA "Use FMA instructionset" OFF)
OPTION(N_USE_CURL "Use libcurl for httpclient" ON)

if (N_USE_CURL)
    add_definitions(-DUSE_CURL)
endif()

if (N_USE_AVX)
    add_definitions(-DN_USE_AVX)
endif()
if (N_USE_FMA)
    add_definitions(-DN_USE_FMA)
endif()
add_definitions(-DIL_STATIC_LIB=1)

find_package(Python 3.7 COMPONENTS Development REQUIRED)
# MESSAGE(WARNING "Python Debug: ${Python_LIBRARY_DEBUG} Release: ${Python_LIBRARY_RELEASE} ${Python_INCLUDE_DIRS}")

#physx

SET(PX_LIBRARY_NAMES PhysX PhysXCommon PhysXCooking  PhysXFoundation)
SET(PX_LIBRARY_STATIC_NAMES PhysXCharacterKinematic PhysXExtensions PhysXPvdSDK PhysXVehicle2)
SET(PX_LINK_PREFIX _static_64)

macro(find_physx_libraries build_dir target_variable)
    SET(PX_DIR_TYPE ${FIPS_DEPLOY_DIR}/physx/bin/${PX_TARGET}/${build_dir}/)
    foreach(CUR_LIB ${PX_LIBRARY_NAMES})
        find_library(PX_${build_dir}_${CUR_LIB} ${CUR_LIB}${PX_LINK_PREFIX} PATHS ${PX_DIR_TYPE})
        LIST(APPEND ${target_variable} ${PX_${build_dir}_${CUR_LIB}})
    endforeach()

    foreach(CUR_LIB ${PX_LIBRARY_STATIC_NAMES})
        find_library(PX_${build_dir}_${CUR_LIB} ${CUR_LIB}_static_64 PATHS ${PX_DIR_TYPE})
        LIST(APPEND ${target_variable} ${PX_${build_dir}_${CUR_LIB}})
    endforeach()
endmacro()

if(FIPS_WINDOWS)
    
    if(NOT PX_TARGET)
        MESSAGE(FATAL_ERROR "PX_TARGET undefined, select a physx build folder (eg. win.x86_64.vs143)")
    endif()

    SET(PX_DEBUG_LIBS)
    SET(PX_RELEASE_LIBS)
    find_physx_libraries("debug" PX_DEBUG_LIBS)
    if (N_USE_CHECKED_PHYSX)
        find_physx_libraries("checked" PX_RELEASE_LIBS)
    else()
        find_physx_libraries("release" PX_RELEASE_LIBS)
    endif()
    add_library(PxLibs INTERFACE)
    target_link_libraries(PxLibs INTERFACE $<$<CONFIG:Debug>:${PX_DEBUG_LIBS}> $<$<CONFIG:Release>:${PX_RELEASE_LIBS}>)
else()
    SET(PX_DIR_LINUX ${FIPS_DEPLOY_DIR}/physx/bin/linux.x86_64/checked/)
    SET(PX_LIBRARY_NAMES PhysX PhysXCooking PhysXCharacterKinematic PhysXExtensions PhysXPvdSDK PhysXVehicle2  PhysXCommon PhysXFoundation)
    SET(PX_POST _static_64.a)
    SET(PX_LIBRARIES)
    foreach(CUR_LIB ${PX_LIBRARY_NAMES})
        find_library(PX_${CUR_LIB} lib${CUR_LIB}${PX_POST} PATHS ${PX_DIR_LINUX})
        LIST(APPEND PX_LIBRARIES ${PX_${CUR_LIB}})
    endforeach()

    add_library(PxLibs INTERFACE)
    target_link_libraries(PxLibs INTERFACE ${PX_LIBRARIES})
    MESSAGE(STATUS "Found PhysX: ${PX_LIBRARIES}")
endif()

target_include_directories(PxLibs INTERFACE ${FIPS_DEPLOY_DIR}/physx/include)

set(DEF_RENDERER "N_RENDERER_VULKAN")
set(N_RENDERER ${DEF_RENDERER} CACHE STRING "Nebula 3D Render Device")
set_property(CACHE N_RENDERER PROPERTY STRINGS "N_RENDERER_VULKAN" )
set(${N_RENDERER} ON)

if(N_RENDERER_VULKAN)
    OPTION(N_VALIDATION "Use Vulkan validation" OFF)
    if (N_VALIDATION)
        add_definitions(-DNEBULAT_VULKAN_VALIDATION)
    endif()
    add_definitions(-DNEBULA_DEFAULT_FRAMESHADER_NAME="vkdebug")
    add_definitions(-D__VULKAN__)
    add_definitions(-DGRAPHICS_IMPLEMENTATION_NAMESPACE=Vulkan)
endif()

option(USE_DOTNET "Build with .NET support" OFF)
set(NEBULA_DOTNET_MAJOR_VERSION "8" CACHE STRING ".NET major version used by managed Nebula projects")
set(NEBULA_DOTNET_SDK_VERSION "" CACHE STRING "Exact .NET SDK version; empty selects the latest installed SDK for the configured major version")

IF (USE_DOTNET)
    cmake_policy(PUSH)
    # Ignore policy that disallows environment variables
    cmake_policy(SET CMP0074 NEW)
    find_package(Dotnet REQUIRED)
    cmake_policy(POP)
    add_compile_definitions(NEBULA_DOTNET)
ENDIF (USE_DOTNET)

macro(nebula_flatc root)
    string(COMPARE EQUAL ${root} "SYSTEM" use_system)
	string(COMPARE EQUAL ${root} "LOCAL" use_relative)
    set_nebula_export_dir()

    if(${use_system})
        set(rootdir ${NROOT}/syswork/data/flatbuffer/)
		set(ide_folder ${CurDir}/flatbuffers)
	elseif(${use_relative})
		set(rootdir ${CurDir})
		set(ide_folder ${CurGroup}/flatbuffers)
    else()
        set(rootdir ${WORK_DIR}/work/data/flatbuffer/)
		set(ide_folder ${CurGroup}/flatbuffers)
    endif()

	fips_dir(${rootdir})
    foreach(fb ${ARGN})
        set(target_has_flatc 1)
        get_filename_component(filename ${fb} NAME)
        get_filename_component(foldername ${fb} DIRECTORY)
		get_filename_component(absolutePath ${rootdir}${fb} ABSOLUTE)
        string(REPLACE ".fbs" ".h" out_header ${filename})
       
        set(abs_output_folder "${CMAKE_BINARY_DIR}/generated/flat/${foldername}")
        set(fbs ${rootdir}${fb})
        set(output ${abs_output_folder}/${out_header})
        add_custom_command(OUTPUT ${output}
                COMMAND ${FLATC} -c --gen-object-api --gen-mutable --include-prefix flat --keep-prefix --cpp-str-flex-ctor --cpp-str-type Util::String -I "${rootdir}" -I "${NROOT}/syswork/data/flatbuffer/" --filename-suffix "" -o "${abs_output_folder}" "${absolutePath}"
                COMMAND ${FLATC} -b -o "${EXPORT_DIR}/data/flatbuffer/${foldername}/" -I "${rootdir}" -I "${NROOT}/syswork/data/flatbuffer/" --schema ${absolutePath}
				# Activate below line to emit flatbuffers as python into the root/data/flatbuffers folder
				#COMMAND ${FLATC} -p  --gen-mutable --include-prefix flat --keep-prefix --gen-onefile -I "${rootdir}" -I "${NROOT}/syswork/data/flatbuffer/" -o "${WORK_DIR}/data/flatbuffer/${foldername}/" ${absolutePath}
                MAIN_DEPENDENCY "${absolutePath}"
                DEPENDS ${FLATC}
                WORKING_DIRECTORY ${FIPS_PROJECT_DIR}
                COMMENT "Compiling ${fb} flatbuffer"
                VERBATIM
                )

        target_sources(${CurTargetName} PRIVATE ${fbs})
        target_sources(${CurTargetName} PRIVATE ${output})

        SOURCE_GROUP("${ide_folder}\\Generated" FILES "${output}")
        source_group("${ide_folder}\\Source" FILES ${fbs})
    endforeach()
    fips_dir(.)
endmacro()

macro(compile_gpulang_intern)
    set(shd ${ARGV0})
    set(nebula_shader ${ARGV1})
    if(GPULANGC)
        unset(shader_compiler_args CACHE) # remove from cache if it exists


        if (nebula_shader)
            set(foldername system_shaders/${CurDir})
            set(base_path ${NROOT}/syswork/shaders/gpulang)
        else()
            set(foldername ${CurDir})
			set(base_path ${CMAKE_CURRENT_SOURCE_DIR}/${CurDir})
        endif()

        cmake_path(SET shd_path ${shd})

        cmake_path(RELATIVE_PATH shd_path BASE_DIRECTORY ${base_path} OUTPUT_VARIABLE rel_path)
        cmake_path(GET rel_path STEM basename)

        set(binaryOutput ${EXPORT_DIR}/shaders/${foldername}${basename}.gplb)
        set(headerOutput ${CMAKE_BINARY_DIR}/shaders/gpulang/${CurTargetName}/${foldername}${basename}.h)
        cmake_path(NORMAL_PATH binaryOutput)
		cmake_path(NORMAL_PATH headerOutput)

        # first calculate dependencies
        file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/${foldername})
        file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/shader_dependencies/gpulang/${CurTargetName}/)
        set(depoutput ${CMAKE_BINARY_DIR}/shader_dependencies/gpulang/${CurTargetName}/${foldername}${basename}_gpulang.dep)
        # create it the first time by force, after that with dependencies
        # since custom command does not want to play ball atm, we just generate it every time
        if(NOT EXISTS ${depoutput} OR ${shd} IS_NEWER_THAN ${depoutput})
            execute_process(COMMAND ${GPULANGC} ${shd} -M -I ${NROOT}/syswork/shaders/gpulang -I ${foldername} -I ${CMAKE_BINARY_DIR}/material_templates/render/materials/gpulang -o ${depoutput})
        endif()

        if(EXISTS ${depoutput})
            file(READ ${depoutput} deps)
        endif()

        if (${foldername})
		    cmake_path(NORMAL_PATH foldername)
        endif()
		cmake_path(NORMAL_PATH shd)
		cmake_path(NORMAL_PATH GPULANGC)
        add_custom_command(OUTPUT ${binaryOutput}
            COMMAND ${GPULANGC} ${shd} -I ${NROOT}/syswork/shaders/gpulang -I ${foldername} -I ${CMAKE_BINARY_DIR}/material_templates/render/materials/gpulang -o ${binaryOutput} -h ${headerOutput} ${shader_compiler_args} -g 3
            MAIN_DEPENDENCY ${shd}
            DEPENDS ${GPULANGC} ${deps}
            WORKING_DIRECTORY ${FIPS_PROJECT_DIR}
            COMMENT ""
            VERBATIM
            )

        SET(tmp_dir ${CurDir})
        SET(CurDir "")
        fips_files(${shd})

        SET(CurDir ${tmp_dir})

        if(N_ENABLE_SHADER_COMMAND_GENERATION)
            # create compile flags file for live shader compile
            file(WRITE ${FIPS_PROJECT_DEPLOY_DIR}/shaders/${basename}.txt "${GPULANGC} -i ${shd} -I ${NROOT}/syswork/shaders/gpulang -I ${foldername} -I ${CMAKE_BINARY_DIR}/material_templates/render/materials/gpulang -o ${binaryOutput} -h ${headerOutput} ${shader_debug} ${shader_profile} -g 3")
        endif()
    endif()
endmacro()

macro(nebula_add_script_library target)
    IF (USE_DOTNET)
        fips_deps(nsharp ${target})
        IF(WIN32)
            set_target_properties(${CurTargetName} PROPERTIES VS_GLOBAL_ResolveNuGetPackages "false")
        ENDIF(WIN32)
    ENDIF (USE_DOTNET)
endmacro()

macro(nebula_idl_compile)
    file(GLOB NIDL_GENERATOR_DEPS "${NROOT}/fips-files/generators/IDLC/*.py")
    list(APPEND NIDL_GENERATOR_DEPS "${NROOT}/fips-files/generators/NIDL.py")
    SOURCE_GROUP("NIDL Files" FILES ${ARGN})
    set(target_has_nidl 1)
    foreach(nidl ${ARGN})
        get_filename_component(f_abs ${CurDir}${nidl} ABSOLUTE)
        get_filename_component(f_dir ${f_abs} PATH)
        STRING(REPLACE ".json" ".cc" out_source ${nidl})
        STRING(REPLACE ".json" ".h" out_header ${nidl})
        STRING(FIND "${CMAKE_CURRENT_SOURCE_DIR}"  "/" last REVERSE)
        STRING(SUBSTRING "${CMAKE_CURRENT_SOURCE_DIR}" ${last}+1 -1 folder)
        set(abs_output_folder "${CMAKE_BINARY_DIR}/nidl/${CurTargetName}/${CurDir}")
        add_custom_command(OUTPUT "${abs_output_folder}/${out_source}" "${abs_output_folder}/${out_header}"
            COMMAND ${PYTHON} ${NROOT}/fips-files/generators/NIDL.py "${f_abs}" "${abs_output_folder}/${out_source}" "${abs_output_folder}/${out_header}"
            WORKING_DIRECTORY "${NROOT}"
            MAIN_DEPENDENCY "${f_abs}"
            DEPENDS ${NIDL_GENERATOR_DEPS}
            VERBATIM)
        SOURCE_GROUP("${CurGroup}\\Generated" FILES "${abs_output_folder}/${out_source}" "${abs_output_folder}/${out_header}" )
        source_group("${CurGroup}" FILES ${f_abs})
        target_sources(${CurTargetName} PRIVATE "${abs_output_folder}/${out_source}" "${abs_output_folder}/${out_header}")
        target_sources(${CurTargetName} PRIVATE "${f_abs}")
    endforeach()
    include_directories("${CMAKE_BINARY_DIR}/nidl/${CurTargetName}")
endmacro()

macro(nebula_material_template_add)
    source_group("Material Template Files" FILES ${ARGN})
    set(target_has_materials 1)
    foreach(temp ${ARGN})
        get_filename_component(f_abs ${CurDir}${temp} ABSOLUTE)
        list(APPEND material_definition_files ${f_abs})
        source_group("${CurGroup}\\Templates" FILES ${f_abs})
        target_sources(${CurTargetName} PRIVATE "${f_abs}")
    endforeach()
endmacro()

macro(nebula_project_material_template_add)
    file(GLOB project_materials ${WORK_DIR}/code/materials/*.json)
    source_group("Material Template Files" FILES ${project_materials})
    set(target_has_materials 1)
    foreach(temp ${project_materials})
        get_filename_component(f_abs ${temp} NAME)
        list(APPEND material_definition_files ${temp})
        source_group("${CurGroup}\\Templates" FILES ${temp})
        target_sources(${CurTargetName} PRIVATE "${temp}")
    endforeach()
endmacro()

macro(nebula_material_template_gpulang_compile)
    if(NOT GPULANGC)
        MESSAGE(WARNING "Not compiling material templates, GPULang not found, did you run fips gpulang setup?")
        return()
    endif()

    set(out_header "materialtemplatesgpulang.h")
    set(out_source "materialtemplatesgpulang.cc")
    set(out_shader "material_interfaces.gpul")
    set(out_shader_header "material_interfaces.h")

    set(abs_output_folder "${CMAKE_BINARY_DIR}/material_templates/render/materials/gpulang")
    file(MAKE_DIRECTORY ${abs_output_folder})
    add_custom_target(materialtemplates_gpulang
        COMMAND ${PYTHON} ${NROOT}/fips-files/generators/materialtemplategpulangc.py ${material_definition_files} ${GPULANGC} ${NROOT}/syswork/shaders/gpulang "${abs_output_folder}"
        BYPRODUCTS "${abs_output_folder}/${out_header}" "${abs_output_folder}/${out_source}" "${abs_output_folder}/${out_shader}" "${abs_output_folder}/${out_shader_header}"
        WORKING_DIRECTORY "${NROOT}"
        SOURCES ${material_definition_files}
        DEPENDS ${NROOT}/fips-files/generators/materialtemplategpulangc.py ${material_definition_files}
        VERBATIM)
    set_target_properties(materialtemplates_gpulang PROPERTIES FOLDER "Material Definitions")
    source_group("materials\\gpulang\\Generated" FILES "${abs_output_folder}/${out_header}" "${abs_output_folder}/${out_source}" "${abs_output_folder}/${out_shader}" )
    source_group("materials\\gpulang\\Templates" FILES "${out_header}" "${out_source}" "${out_shader}")
    target_sources(render PRIVATE "${abs_output_folder}/${out_header}" "${abs_output_folder}/${out_source}" "${abs_output_folder}/${out_shader}" "${abs_output_folder}/${out_shader_header}")

    target_include_directories(render PUBLIC "${CMAKE_BINARY_DIR}/material_templates/render")
    add_dependencies(render materialtemplates_gpulang)
endmacro()

macro(nebula_framescript_add)
    source_group("Frame Script Files" FILES ${ARGN})
    set(target_has_frame_script 1)
    foreach(temp ${ARGN})
        get_filename_component(f_abs ${CurDir}${temp} ABSOLUTE)
        list(APPEND frame_script_definition_files ${f_abs})
        source_group("${CurGroup}\\FrameScripts" FILES ${f_abs})
        target_sources(${CurTargetName} PRIVATE "${f_abs}")
    endforeach()
endmacro()

macro(nebula_framescript_compile)
    set(abs_output_folder "${CMAKE_BINARY_DIR}/framescripts/render/frame")
    file(MAKE_DIRECTORY ${abs_output_folder})

    foreach(script ${frame_script_definition_files})
        get_filename_component(script_name ${script} NAME_WE)
        set(out_header ${script_name}.h)
        set(out_source ${script_name}.cc)
        set(target_name framescript_${script_name})
        add_custom_target(${target_name}
            COMMAND ${PYTHON} ${NROOT}/fips-files/generators/framescriptc.py ${script} "${abs_output_folder}/${out_header}" "${abs_output_folder}/${out_source}"
            BYPRODUCTS "${abs_output_folder}/${out_header}" "${abs_output_folder}/${out_source}"
            WORKING_DIRECTORY "${NROOT}"
            SOURCES ${script}
            DEPENDS ${NROOT}/fips-files/generators/framescriptc.py ${script}
            VERBATIM)
        add_dependencies(render ${target_name})
        set_target_properties(${target_name} PROPERTIES FOLDER "Frame Scripts")
        source_group("framescripts\\Generated" FILES "${abs_output_folder}/${out_header}" "${abs_output_folder}/${out_source}" )
        source_group("framescripts\\JSON" FILES "${script}")
        target_sources(render PRIVATE "${abs_output_folder}/${out_header}" "${abs_output_folder}/${out_source}")

    endforeach()
    target_include_directories(render PUBLIC "${CMAKE_BINARY_DIR}/framescripts/render")
endmacro()

# Call inside fips_sharedlib, after calling nebula_idl_generate_cs_target
macro(nebula_register_nidl_cs)
    add_dependencies(${CurTargetName} ${NIDL_Cs_Deps})
        
    if(WIN32)
        foreach(ncsfile IN LISTS NIDL_Cs_Files)
            # HACK:
            # cmake doesn't group these when using source_group for some reason    
            # override the csproj Link tag with custom link path.
            # for some reason, the link gets set twice in the file. Doesn't seem to matter though...
            get_filename_component(fileName ${ncsfile} NAME)
            set_source_files_properties(
                "${ncsfile}"
                PROPERTIES VS_CSHARP_Link "NativeComponents\\${fileName}"
            )
        endforeach()
    endif(WIN32)

    target_sources(${CurTargetName} PRIVATE ${NIDL_Cs_Files})
endmacro()

macro(nebula_idl_generate_cs_target)
    file(GLOB NIDL_CS_GENERATOR_DEPS "${NROOT}/fips-files/generators/IDLC/*.py")
    list(APPEND NIDL_CS_GENERATOR_DEPS "${NROOT}/fips-files/generators/NIDL.py")
    set(NIDL_Cs_Deps "")
    set(NIDL_Cs_Files "")
    foreach(nidl ${ARGN})
        get_filename_component(f_abs ${CurDir}${nidl} ABSOLUTE)
        get_filename_component(f_dir ${f_abs} PATH)
        STRING(FIND "${CMAKE_CURRENT_SOURCE_DIR}"  "/" last REVERSE)
        STRING(SUBSTRING "${CMAKE_CURRENT_SOURCE_DIR}" ${last}+1 -1 folder)
        
        STRING(REPLACE ".json" "" nidlName ${nidl})
        get_filename_component(nidlName ${nidlName} NAME)
        
        set(abs_output_folder "${CMAKE_BINARY_DIR}/nidl/cs/${nidlName}/")
        get_filename_component(nidl ${nidl} NAME)
        STRING(REPLACE ".json" ".cs" out_cs ${nidl})
        
        if (NOT EXISTS "${abs_output_folder}")
            file(MAKE_DIRECTORY ${abs_output_folder})
        endif()
        if (NOT EXISTS "${abs_output_folder}${out_cs}")
            file(TOUCH "${abs_output_folder}${out_cs}")
        endif()
        
        add_custom_target(GenerateNIDL_${nidlName}
            COMMAND ${PYTHON} ${NROOT}/fips-files/generators/NIDL.py "${f_abs}" "${abs_output_folder}/${out_cs}" "--csharp"
            BYPRODUCTS "${abs_output_folder}${out_cs}"
            COMMENT "IDLC: Generating ${out_cs}..."
            DEPENDS ${NIDL_CS_GENERATOR_DEPS}
            WORKING_DIRECTORY "${NROOT}"
            VERBATIM
            SOURCES "${f_abs}"
        )
        set_target_properties(GenerateNIDL_${nidlName} PROPERTIES FOLDER "NIDL")
        set_target_properties(GenerateNIDL_${nidlName} PROPERTIES VS_GLOBAL_ResolveNuGetPackages "false")
        list(APPEND NIDL_Cs_Files "${abs_output_folder}${out_cs}")
        list(APPEND NIDL_Cs_Deps GenerateNIDL_${nidlName})
    endforeach()
endmacro()

function(nebula_dotnet_project)
    cmake_parse_arguments(DOTNET_PROJECT "" "NAME;PROJECT_DIR;OUTPUT_DIR;RUNTIME_TEMPLATE" "SOURCES;GENERATED_SOURCES;DEPENDS;REFERENCES" ${ARGN})

    if(NOT DOTNET_PROJECT_NAME OR NOT DOTNET_PROJECT_PROJECT_DIR OR NOT DOTNET_PROJECT_OUTPUT_DIR)
        message(FATAL_ERROR "nebula_dotnet_project requires NAME, PROJECT_DIR, and OUTPUT_DIR")
    endif()

    set(project_file "${DOTNET_PROJECT_PROJECT_DIR}/${DOTNET_PROJECT_NAME}.csproj")
    set(managed_target "${DOTNET_PROJECT_NAME}Managed")
    file(MAKE_DIRECTORY "${DOTNET_PROJECT_PROJECT_DIR}")

    if(DOTNET_PROJECT_RUNTIME_TEMPLATE)
        configure_file(
            "${DOTNET_PROJECT_RUNTIME_TEMPLATE}"
            "${DOTNET_PROJECT_PROJECT_DIR}/runtimeconfig.template.json"
            COPYONLY
        )
    endif()

    set(compile_items "")
    foreach(csfile IN LISTS DOTNET_PROJECT_SOURCES DOTNET_PROJECT_GENERATED_SOURCES)
        string(APPEND compile_items "        <Compile Include=\"${csfile}\" />\n")
    endforeach()

    set(project_references "")
    foreach(reference IN LISTS DOTNET_PROJECT_REFERENCES)
        string(APPEND project_references "    <ProjectReference Include=\"${reference}\" />\n")
    endforeach()

    file(GENERATE OUTPUT "${project_file}" CONTENT
"<Project Sdk=\"Microsoft.NET.Sdk\">\n\
  <PropertyGroup>\n\
    <TargetFramework>net${NEBULA_DOTNET_MAJOR_VERSION}.0</TargetFramework>\n\
    <AssemblyName>${DOTNET_PROJECT_NAME}</AssemblyName>\n\
    <OutputPath>${DOTNET_PROJECT_OUTPUT_DIR}/</OutputPath>\n\
    <AppendTargetFrameworkToOutputPath>false</AppendTargetFrameworkToOutputPath>\n\
    <GenerateRuntimeConfigurationFiles>true</GenerateRuntimeConfigurationFiles>\n\
    <AllowUnsafeBlocks>true</AllowUnsafeBlocks>\n\
    <LangVersion>latestMajor</LangVersion>\n\
    <EnableDefaultCompileItems>false</EnableDefaultCompileItems>\n\
    <EnableRoslynAnalyzers>true</EnableRoslynAnalyzers>\n\
  </PropertyGroup>\n\
  <PropertyGroup Condition=\"'$(Configuration)' == 'Debug'\">\n\
    <DebugSymbols>true</DebugSymbols>\n\
    <DebugType>portable</DebugType>\n\
  </PropertyGroup>\n\
  <ItemGroup>\n\
${compile_items} </ItemGroup>\n\
<ItemGroup>\n\
    <Compile Remove=\"obj/**/*.cs\" />\n\
</ItemGroup>\n\
  <ItemGroup>\n\
  
${project_references}  </ItemGroup>\n\
</Project>\n")

    file(GENERATE OUTPUT "${DOTNET_PROJECT_PROJECT_DIR}/global.json" CONTENT
"{\n\
  \"sdk\": {\n\
    \"version\": \"${DOTNET_SDK_VERSION}\",\n\
    \"rollForward\": \"latestPatch\",\n\
    \"allowPrerelease\": false\n\
  }\n\
}\n")

    # What a running game needs to rebuild the assembly when a source changes (compile on save): the folders
    # the hand-written sources live in, and the command that builds the project. It sits next to the assembly
    # as <name>.build.json. Generated sources are left out, they are rebuilt by the build that generates them
    set(source_dirs "")
    foreach(csfile IN LISTS DOTNET_PROJECT_SOURCES)
        get_filename_component(source_dir "${csfile}" DIRECTORY)
        get_filename_component(source_dir "${source_dir}" ABSOLUTE)
        list(APPEND source_dirs "${source_dir}")
    endforeach()
    list(REMOVE_DUPLICATES source_dirs)
    set(source_dirs_json "")
    foreach(source_dir IN LISTS source_dirs)
        if(source_dirs_json)
            string(APPEND source_dirs_json ",\n")
        endif()
        string(APPEND source_dirs_json "    \"${source_dir}\"")
    endforeach()
    file(GENERATE OUTPUT "${DOTNET_PROJECT_OUTPUT_DIR}/${DOTNET_PROJECT_NAME}.build.json" CONTENT
"{\n\
  \"dotnet\": \"${DOTNET_EXE}\",\n\
  \"project\": \"${project_file}\",\n\
  \"configuration\": \"${CMAKE_BUILD_TYPE}\",\n\
  \"sources\": [\n\
${source_dirs_json}\n\
  ]\n\
}\n")

    add_custom_target(${managed_target} ALL
        COMMAND ${DOTNET_EXE} build "${project_file}" --configuration ${CMAKE_BUILD_TYPE} --nologo
        DEPENDS ${DOTNET_PROJECT_DEPENDS}
        WORKING_DIRECTORY "${DOTNET_PROJECT_PROJECT_DIR}"
        VERBATIM
    )

    set(${DOTNET_PROJECT_NAME}_DOTNET_TARGET ${managed_target} CACHE INTERNAL "")
    set(${DOTNET_PROJECT_NAME}_DOTNET_PROJECT ${project_file} CACHE INTERNAL "")
endfunction()

macro(add_addon)
    set_nebula_export_dir()
    foreach(addon ${ARGN})
        if(${addon} IN_LIST ADDON_LIST)
            add_subdirectory(${addon})
        endif()
    endforeach()
endmacro()

macro(add_addon_hook)
    set_nebula_export_dir()
    foreach(addon ${ARGN})
        if(${addon} IN_LIST ADDON_LIST)
            fips_deps(${addon})
            string(TOUPPER ${addon} addon)
            add_compile_definitions(WITH_NEBULA_ADDON_${addon})
        endif()
    endforeach()
endmacro()

macro(add_frameshader_intern)
    foreach(frm ${ARGN})
            get_filename_component(basename ${frm} NAME)
            set(output ${EXPORT_DIR}/frame/${basename})
            add_custom_command(OUTPUT ${output}
                COMMAND ${CMAKE_COMMAND} -E copy ${frm} ${EXPORT_DIR}/frame/
                MAIN_DEPENDENCY ${frm}
                WORKING_DIRECTORY ${FIPS_PROJECT_DIR}
                COMMENT "Copying Frameshader ${frm} to ${EXPORT_DIR}/frame"
                VERBATIM
                )
            fips_files(${frm})
            SOURCE_GROUP("res\\frameshaders" FILES ${frm})
        endforeach()
endmacro()

macro(add_frameshader)
    set_nebula_export_dir()
    foreach(frm ${ARGN})
        add_frameshader_intern(${CMAKE_CURRENT_SOURCE_DIR}/${frm})
    endforeach()
endmacro()

macro(add_material_intern)
    set_nebula_export_dir()
    foreach(mat ${ARGN})
        get_filename_component(basename ${mat} NAME)
        set(output ${EXPORT_DIR}/materials/${basename})
        add_custom_command(OUTPUT ${output}
            COMMAND ${CMAKE_COMMAND} -E copy ${mat} ${EXPORT_DIR}/materials/
            MAIN_DEPENDENCY ${mat}
            WORKING_DIRECTORY ${FIPS_PROJECT_DIR}
            COMMENT "Copying material ${mat} to ${EXPORT_DIR}/materials"
            VERBATIM
        )
        fips_files(${mat})
        SOURCE_GROUP("res\\materials" FILES ${mat})
    endforeach()
endmacro()

macro(add_material)
    foreach(mat ${ARGN})
        add_material_intern(${CMAKE_CURRENT_SOURCE_DIR}/${mat})
    endforeach()
endmacro()

# minimal resolving for toolkit and proj assigns used in projectinfo
function(resolve_assigns str resolved projdir)
    string(REPLACE "toolkit:" ${NROOT}/ out ${str})
    string(REPLACE "proj:" ${projdir}/ out2 ${out})
    set (${resolved} ${out2} PARENT_SCOPE)
endfunction()

include(JSONParser)

macro(set_nebula_export_dir)
    # The project root is the directory fips was invoked from, which is also the
    # directory projectinfo.json lives in. No out-of-band state is consulted.
    set(workdir ${FIPS_PROJECT_DIR})
    if(EXISTS ${workdir}/projectinfo.json)
        file(READ "${workdir}/projectinfo.json" projectJson)
        sbeParseJson(projectInfo projectJson)
        resolve_assigns(${projectInfo.DestDir} targetdir ${workdir})
        set(EXPORT_DIR ${targetdir})
        set(WORK_DIR "${workdir}")
        set(ADDON_LIST "")
        foreach(addon ${projectInfo.Addons})
            list(APPEND ADDON_LIST ${projectInfo.Addons_${addon}})
        endforeach()
    else()
        MESSAGE(WARNING "No projectinfo found in project folder, setting default export")
        set(EXPORT_DIR "${workdir}/export")
        set(WORK_DIR "${workdir}")
        set(ADDON_LIST "")
    endif()
    if(N_ENABLE_TBUI)
        if(NOT tbui IN_LIST ADDON_LIST)
            list(APPEND ADDON_LIST tbui)
        endif()
    endif()
    if(N_ENABLE_RMLUI)
        if(NOT rmlui IN_LIST ADDON_LIST)
            list(APPEND ADDON_LIST rmlui)
        endif()
    endif()
endmacro()

if(N_USE_COMPILETIME_PROJECT_ROOT)
    # Embed where this project's shaders, frame scripts and materials are
    # compiled to, so the runtime export: assign matches the projectinfo DestDir
    set_nebula_export_dir()
    get_filename_component(nebula_export_root "${EXPORT_DIR}" ABSOLUTE)
    add_definitions(-DNEBULA_EXPORT_ROOT=\"${nebula_export_root}\")
endif()

macro(compile_gpulang_recursive)

    set(base_path ${ARGV0})
    set(full_path ${ARGV1})
    set(system_shader ARGV3)
    file(GLOB CHILDREN LIST_DIRECTORIES true ${full_path}/*)
    file(GLOB GPUH ${full_path}/*.gpuh)
    file(GLOB GPUL ${full_path}/*.gpul)
    file(RELATIVE_PATH DIR ${base_path} ${full_path})
    if (GPUH)
        fips_files(${GPUH})
        if (system_shader)    
            SOURCE_GROUP(TREE "${full_path}" PREFIX "res\\shaders\\gpulang\\${DIR}" FILES ${GPUH})
        endif()
    endif()
    set(CurDir ${DIR}/)
    foreach(shd ${GPUL})
        compile_gpulang_intern(${shd} ${system_shader})
    endforeach()
    set(CurDir "")

    if (system_shader)
        SOURCE_GROUP(TREE "${full_path}" PREFIX "res\\shaders\\gpulang\\${DIR}" FILES ${GPUL})
    endif()
    
    foreach(CHILD ${CHILDREN})
        if (IS_DIRECTORY ${CHILD})
            compile_gpulang_recursive(${base_path} ${CHILD} ${system_shader})
        endif()
    endforeach()
endmacro()

macro(add_nebula_shaders)
    if(NOT GPULANGC)
        MESSAGE(WARNING "Not compiling shaders, GPULang not found, did you run fips gpulang setup?")
    else()
        set_nebula_export_dir()
        
        compile_gpulang_recursive("${NROOT}/syswork/shaders/gpulang" "${NROOT}/syswork/shaders/gpulang" true)
        compile_gpulang_recursive("${workdir}/syswork/shaders/gpulang" "${workdir}/syswork/shaders/gpulang" false)
        
        # add configurations for the .vscode anyfx linter
        execute_process(COMMAND python ${NROOT}/fips-files/anyfx_linter/add_include_dir.py ${FIPS_PROJECT_DIR}/.vscode/anyfx_properties.json ${NROOT}/syswork/shaders/vk)

        file(GLOB_RECURSE FRM "${NROOT}/syswork/frame/win32/*.json")
        foreach(shd ${FRM})
            add_frameshader_intern(${shd})
        endforeach()

        file(GLOB_RECURSE FRMW "${workdir}/work/frame/win32/*.json")
        foreach(shd ${FRMW})
            add_frameshader_intern(${shd})
        endforeach()

         file(GLOB_RECURSE MAT "${NROOT}/syswork/materials/*.json")
        foreach(shd ${MAT})
            add_material_intern(${shd})
        endforeach()

        file(GLOB_RECURSE MATW "${workdir}/work/materials/*.json")
        foreach(shd ${MATW})
            add_material_intern(${shd})
        endforeach()
    endif()
endmacro()

macro(compile_gpulang)
    if(NOT GPULANGC)
        MESSAGE(WARNING "Not compiling shaders, GPULang not found, did you run fips gpulang setup?")
    else()
        set_nebula_export_dir()
        foreach(shd ${ARGN})
            compile_gpulang_intern(${CMAKE_CURRENT_SOURCE_DIR}/${CurDir}${shd} false)
        endforeach()
    endif()
endmacro()

macro(nebula_begin_app name type)
    fips_begin_app(${name} ${type})
    set(target_has_nidl 0)
    set(target_has_shaders 0)
    set(target_has_flatc 0)
    set(target_has_materials 0)
    set(target_has_frame_script 0)
    if(N_EDITOR)
        add_compile_definitions(WITH_NEBULA_EDITOR)
    endif()
    include_directories("${CMAKE_CURRENT_SOURCE_DIR}")
    set_target_properties(${name} PROPERTIES COMPILE_WARNING_AS_ERROR TRUE)
endmacro()

macro(nebula_end_app)
    set(curtarget ${CurTargetName})
    fips_end_app()
    if(target_has_nidl)
        target_include_directories(${curtarget} PUBLIC "${CMAKE_BINARY_DIR}/nidl/${CurTargetName}")
        target_include_directories(${curtarget} PUBLIC "${CMAKE_BINARY_DIR}/nidl/")
    endif()
    if (target_has_shaders)
        target_include_directories(${curtarget} PUBLIC "${CMAKE_BINARY_DIR}/shaders")
    endif()
    if (target_has_flatc)
        target_include_directories(${curtarget} PUBLIC "${CMAKE_BINARY_DIR}/generated/")
    endif()
    if (target_has_materials)
        nebula_material_template_gpulang_compile()
    endif()
    if (target_has_frame_script)
        nebula_framescript_compile()
    endif()
    IF (USE_DOTNET)
        # Managed code resolves [DllImport("__Internal")] against the main program handle, which
        # requires the app to keep a dynamic symbol table for the NEBULA_EXPORT bindings.
        set_target_properties(${curtarget} PROPERTIES ENABLE_EXPORTS true)
    ELSE()
        set_target_properties(${curtarget} PROPERTIES ENABLE_EXPORTS false)
    ENDIF()
    if (TARGET system_resources-res)
        target_link_libraries(${curtarget} $<TARGET_OBJECTS:system_resources-res>)
    endif()
    if(N_DEBUG_SYMBOLS)
        target_compile_options(${curtarget} PRIVATE $<IF:$<CONFIG:Debug>,/Zi,/Z7>)
    endif()

    add_custom_command(TARGET ${curtarget} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
            "${CMAKE_SOURCE_DIR}/icon.png"
            "$<TARGET_FILE_DIR:${curtarget}>/icon.png"
    )
endmacro()

macro(nebula_begin_module name)
    fips_begin_lib(${name})
    set(target_has_nidl 0)
    set(target_has_shaders 0)
    set(target_has_flatc 0)
    set(target_has_materials 0)
    set(target_has_frame_script 0)
    if(N_EDITOR)
        add_compile_definitions(WITH_NEBULA_EDITOR)
    endif()
    set_target_properties(${name} PROPERTIES COMPILE_WARNING_AS_ERROR TRUE)
endmacro()

macro(nebula_end_module)
    set(curtarget ${CurTargetName})
    fips_end_lib()
    if(target_has_nidl)
        target_include_directories(${curtarget} PUBLIC "${CMAKE_BINARY_DIR}/nidl/${CurTargetName}")
        target_include_directories(${curtarget} PUBLIC "${CMAKE_BINARY_DIR}/nidl/")
    endif()
    if (target_has_shaders)
        target_include_directories(${curtarget} PUBLIC "${CMAKE_BINARY_DIR}/shaders")
    endif()
    if (target_has_flatc)
        target_include_directories(${curtarget} PUBLIC "${CMAKE_BINARY_DIR}/generated")
    endif()
    if (target_has_materials)
        nebula_material_template_gpulang_compile()
    endif()
    if (target_has_frame_script)
        nebula_framescript_compile()
    endif()
    if(N_DEBUG_SYMBOLS)
        target_compile_options(${curtarget} PRIVATE $<IF:$<CONFIG:Debug>,/Zi,/Z7>)
    endif()
endmacro()

macro(nebula_begin_lib name)
    fips_begin_lib(${name})
    set(target_has_nidl 0)
    set(target_has_shaders 0)
    set(target_has_flatc 0)
    set(target_has_materials 0)
    set(target_has_frame_script 0)
    if(N_EDITOR)
        add_compile_definitions(WITH_NEBULA_EDITOR)
    endif()
endmacro()

macro(nebula_end_lib)
    set(curtarget ${CurTargetName})
    fips_end_lib()
    if(target_has_nidl)
        target_include_directories(${curtarget} PUBLIC "${CMAKE_BINARY_DIR}/nidl/${CurTargetName}")
        target_include_directories(${curtarget} PUBLIC "${CMAKE_BINARY_DIR}/nidl/")
    endif()
    if (target_has_shaders)
        target_include_directories(${curtarget} PUBLIC "${CMAKE_BINARY_DIR}/shaders")
    endif()
    if (target_has_flatc)
        target_include_directories(${curtarget} PUBLIC "${CMAKE_BINARY_DIR}/generated")
    endif()
    if (target_has_materials)
        nebula_material_template_gpulang_compile()
    endif()
    if (target_has_frame_script)
        nebula_framescript_compile()
    endif()
    if(N_DEBUG_SYMBOLS)
        target_compile_options(${curtarget} PRIVATE $<IF:$<CONFIG:Debug>,/Zi,/Z7>)
    endif()
endmacro()

macro(reuse_pch target from)

endmacro()
