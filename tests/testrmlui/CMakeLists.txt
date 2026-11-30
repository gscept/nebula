if(USE_DOTNET)
    # C# plugin that drives a document through Nebula.Ui, checked by -selftest
    nebula_dotnet_project(
        NAME RmlUiScriptTests
        PROJECT_DIR ${CMAKE_CURRENT_BINARY_DIR}/dotnet/RmlUiScriptTests
        OUTPUT_DIR ${FIPS_PROJECT_DEPLOY_DIR}
        SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/scripttests/Main.cs
        DEPENDS ${NebulaEngine_DOTNET_TARGET} ${NebulaUi_DOTNET_TARGET}
        REFERENCES ${NebulaEngine_DOTNET_PROJECT} ${NebulaUi_DOTNET_PROJECT}
    )
endif()

nebula_begin_app(testrmlui windowed)

fips_files(
    main.cc
    rmluifeatureunit.h
    rmluifeatureunit.cc
)

nebula_idl_compile(testrmluicomponents.json)

fips_deps(foundation application graphicsfeature render resource rmlui)
target_precompile_headers(testrmlui PRIVATE [["foundation/stdneb.h"]] [["application/stdneb.h"]] [["render/stdneb.h"]])
if(USE_DOTNET)
    fips_deps(nsharp)
    add_dependencies(testrmlui RmlUiScriptTestsManaged)
    target_compile_definitions(testrmlui PRIVATE WITH_SCRIPT_TESTS)
endif()
nebula_end_app()
