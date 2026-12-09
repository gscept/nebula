#-------------------------------------------------------------------------------
# multiplayer
#-------------------------------------------------------------------------------

nebula_begin_module(multiplayer)
fips_ide_group(addons)
fips_libs(foundation application)
fips_deps(GameNetworkingSockets)

target_include_directories(multiplayer PUBLIC ${CODE_ROOT}/foundation)
target_precompile_headers(multiplayer PRIVATE <foundation/stdneb.h>)

fips_files(
    multiplayerfeatureunit.cc
    multiplayerfeatureunit.h
)
fips_dir(server)
    fips_files(
        clientconnection.cc
        clientconnection.h
        basemultiplayerserver.cc
        basemultiplayerserver.h
        serverprocessors.cc
        serverprocessors.h
        standardmultiplayerserver.cc
        standardmultiplayerserver.h
    )
fips_dir(client)
    fips_files(
        basemultiplayerclient.cc
        basemultiplayerclient.h
        clientprocessors.cc
        clientprocessors.h
        standardmultiplayerclient.cc
        standardmultiplayerclient.h
    )
fips_dir(components)
		nebula_idl_compile(
			multiplayer.json
		)
fips_dir(.)

nebula_flatc(SYSTEM addons/multiplayer/standardprotocol.fbs)
nebula_end_module()

IF (USE_DOTNET)
	# The script api is an object library the app puts into its executable, like the audio feature's (see its
	# CMakeLists). The app also compiles scriptapi/Net.cs into its managed project
	add_library(multiplayer-scriptapi OBJECT
		scriptapi/netapi.cc
	)
	target_link_libraries(multiplayer-scriptapi PRIVATE foundation application multiplayer GameNetworkingSockets)
	target_include_directories(multiplayer-scriptapi PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CODE_ROOT}/addons)
	set_target_properties(multiplayer-scriptapi PROPERTIES CXX_VISIBILITY_PRESET hidden)
	add_dependencies(multiplayer-scriptapi multiplayer)
	set(MULTIPLAYER_SCRIPTAPI_TARGET multiplayer-scriptapi CACHE INTERNAL "")
	set(MULTIPLAYER_MANAGED_CS_FILES ${CMAKE_CURRENT_SOURCE_DIR}/scriptapi/Net.cs CACHE INTERNAL "")
ENDIF()
