#-------------------------------------------------------------------------------
# rmlui module
#-------------------------------------------------------------------------------

nebula_begin_module(rmlui)
fips_ide_group(addons)

fips_deps(render application rmluicore)
target_precompile_headers(rmlui PRIVATE <render/stdneb.h>)
target_include_directories(rmlui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

fips_files(
    rmluicontext.cc
    rmluicontext.h
    rmluidatabinding.cc
    rmluidatabinding.h
    rmluiinputhandler.cc
    rmluiinputhandler.h
)

compile_gpulang(rmlui.gpul)

fips_dir(backend)
    fips_files(
        rmluifileinterface.cc
        rmluifileinterface.h
        rmluirenderinterface.cc
        rmluirenderinterface.h
        rmluisysteminterface.cc
        rmluisysteminterface.h
    )

if(USE_DOTNET)
    fips_dir(nsharp)
        fips_files(rmluiapi.h)
endif()

nebula_end_module()

if(USE_DOTNET)
    target_compile_definitions(rmlui PUBLIC WITH_RMLUI_NSHARP)

    # C boundary for nsharp. Built as objects that go straight into the executable, like nsharp's own
    # bindings: nsharp links with --exclude-libs,ALL, which hides the exports of anything in a static library
    add_library(rmluinsharpapi OBJECT nsharp/rmluiapi.cc)
    target_link_libraries(rmluinsharpapi PRIVATE render application rmluicore)
    target_include_directories(rmluinsharpapi PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(rmluinsharpapi PRIVATE WITH_RMLUI_NSHARP)
    add_dependencies(rmluinsharpapi rmlui)
    target_sources(rmlui INTERFACE $<TARGET_OBJECTS:rmluinsharpapi>)

    # Nebula.Ui, the managed side, as its own assembly next to NebulaEngine
    nebula_dotnet_project(
        NAME NebulaUi
        PROJECT_DIR ${CMAKE_CURRENT_BINARY_DIR}/dotnet/NebulaUi
        OUTPUT_DIR ${FIPS_PROJECT_DEPLOY_DIR}
        SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/nsharp/NebulaUi/Ui.cs
        DEPENDS ${NebulaEngine_DOTNET_TARGET}
        REFERENCES ${NebulaEngine_DOTNET_PROJECT}
    )
endif()
