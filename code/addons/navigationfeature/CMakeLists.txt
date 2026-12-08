nebula_begin_module(navigationfeature)
fips_deps(navbuild Detour DetourCrowd Recast DetourTileCache DebugUtils application render dynui)
if(N_EDITOR)
	# The feature defines its own editor contribution: the navmesh asset, its panel and its fields.
	# Physics and graphics for the sources the scene's colliders and models give a navmesh
	fips_deps(neweditor editorassets physicsfeature graphicsfeature)
endif()
target_include_directories(navigationfeature PRIVATE ${CODE_ROOT}/foundation)
fips_files(
		navigationfeatureunit.h
		navigationfeatureunit.cc
		streamnavmeshcache.h
		streamnavmeshcache.cc
		navquery.h
		navquery.cc
	)
	fips_dir(managers)
		fips_files(
			navigationmanager.h
			navigationmanager.cc
			agentmanager.h
			agentmanager.cc
		)

	fips_dir(components)
		nebula_idl_compile(
			navigation.json
		)
    fips_dir(editor)
        fips_files(
            navigationeditor.h
            navigationeditor.cc
            navigationpanel.h
            navigationpanel.cc
            navmeshdocument.h
            navmeshdocument.cc
            navmeshsources.h
            navmeshsources.cc
        )
    fips_dir(debug)
        fips_files(detourdebug.h
                   detourdebug.cc
                   #navigationpagehandler.h
                   #navigationpagehandler.cc
        )
nebula_end_module()

IF (USE_DOTNET)
	# The script api is an object library the app puts into its executable, like the physics feature's (see its
	# CMakeLists): an exported symbol inside this module's archive doesn't reach the executable's dynamic symbol
	# table. The app also compiles scriptapi/Navigation.cs into its managed project
	add_library(navigationfeature-scriptapi OBJECT
		scriptapi/navigationapi.cc
	)
	target_link_libraries(navigationfeature-scriptapi PRIVATE foundation application navigationfeature)
	target_include_directories(navigationfeature-scriptapi PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CODE_ROOT}/addons)
	set_target_properties(navigationfeature-scriptapi PROPERTIES CXX_VISIBILITY_PRESET hidden)
	add_dependencies(navigationfeature-scriptapi navigationfeature)
	set(NAVIGATIONFEATURE_SCRIPTAPI_TARGET navigationfeature-scriptapi CACHE INTERNAL "")
	set(NAVIGATIONFEATURE_MANAGED_CS_FILES ${CMAKE_CURRENT_SOURCE_DIR}/scriptapi/Navigation.cs CACHE INTERNAL "")
ENDIF()
