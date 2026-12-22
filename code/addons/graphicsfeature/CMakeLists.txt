nebula_begin_module(graphicsfeature)
fips_deps(render application dynui nflatbuffer)
if(N_EDITOR)
    # The feature defines its own editor contribution, so it needs the editor's registry, and the
    # asset registry for the asset types it owns
    fips_deps(neweditor editorassets)
endif()
add_addon_hook(tbui)
add_addon_hook(rmlui)
target_precompile_headers(graphicsfeature PRIVATE <application/stdneb.h>)
fips_ide_group(features)
fips_files(
	graphicsfeatureunit.h
	graphicsfeatureunit.cc
	runtimeattach.h
	runtimeattach.cc
)
fips_dir(terrain)
	fips_files(
		terrainfile.h
		terrainfile.cc
	)
fips_dir(managers)
	fips_files(
		graphicsmanager.h
		graphicsmanager.cc
		cameramanager.h
		cameramanager.cc
	)
fips_dir(components)
	nebula_idl_compile(
		camera.json
		decal.json
		gi.json
		lighting.json
		model.json
		particle.json
        terrain.json
        environment.json
	)
fips_dir(editor)
	fips_files(
		graphicseditor.h
		graphicseditor.cc
		graphicsprofilerpanel.h
		graphicsprofilerpanel.cc
		framebenchmark.h
		framebenchmark.cc
		environmentpanel.h
		environmentpanel.cc
		rendersettings.h
		rendersettings.cc
		resourcespanel.h
		resourcespanel.cc
	)
fips_dir(editor/terrain)
	fips_files(
		terrainsession.h
		terrainsession.cc
		terraineditor.h
		terraineditor.cc
	)
fips_dir(editor/assets)
	fips_files(
		assetpreview.h
		assetpreview.cc
		clipplayback.h
		clipplayback.cc
		materialdocument.h
		materialdocument.cc
		modeldocument.h
		modeldocument.cc
		particledocument.h
		particledocument.cc
		particlewidgets.h
		particlewidgets.cc
		skeletonview.h
		skeletonview.cc
		texturedocument.h
		texturedocument.cc
	)
if(N_EDITOR)
	# the asset preview's frame script, compiled with the engine's like the others
	fips_dir(editor)
		nebula_framescript_add(preview.json)
endif()
nebula_end_module()


IF (USE_DOTNET)
	# The script api is an object library the app puts into its executable, like the physics feature's (see its
	# CMakeLists): an exported symbol inside this module's archive doesn't reach the executable's dynamic symbol
	# table. The app also compiles scriptapi/Animation.cs, Cursor.cs, Models.cs and Window.cs into its managed project
	add_library(graphicsfeature-scriptapi OBJECT
		scriptapi/animationapi.cc
		scriptapi/cursorapi.cc
		scriptapi/modelapi.cc
		scriptapi/windowapi.cc
	)
	target_link_libraries(graphicsfeature-scriptapi PRIVATE foundation render application graphicsfeature)
	target_include_directories(graphicsfeature-scriptapi PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CODE_ROOT}/addons)
	set_target_properties(graphicsfeature-scriptapi PROPERTIES CXX_VISIBILITY_PRESET hidden)
	add_dependencies(graphicsfeature-scriptapi graphicsfeature)
	set(GRAPHICSFEATURE_SCRIPTAPI_TARGET graphicsfeature-scriptapi CACHE INTERNAL "")
	set(GRAPHICSFEATURE_MANAGED_CS_FILES ${CMAKE_CURRENT_SOURCE_DIR}/scriptapi/Animation.cs ${CMAKE_CURRENT_SOURCE_DIR}/scriptapi/Cursor.cs ${CMAKE_CURRENT_SOURCE_DIR}/scriptapi/Models.cs ${CMAKE_CURRENT_SOURCE_DIR}/scriptapi/Window.cs CACHE INTERNAL "")
ENDIF()
