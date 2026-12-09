nebula_begin_module(audiofeature)
fips_deps(audio application)
fips_ide_group(features)
target_precompile_headers(audiofeature PRIVATE <application/stdneb.h>)
fips_files(
		audiofeatureunit.h
		audiofeatureunit.cc
	)
	fips_dir(managers)
		fips_files(
			audiomanager.h
			audiomanager.cc
		)
	fips_dir(components)
		nebula_idl_compile(
			audiofeature.json
		)
nebula_end_module()

IF (USE_DOTNET)
	# The script api is an object library the app puts into its executable, like the graphics feature's (see its
	# CMakeLists). The app also compiles scriptapi/Audio.cs into its managed project
	add_library(audiofeature-scriptapi OBJECT
		scriptapi/audioapi.cc
	)
	target_link_libraries(audiofeature-scriptapi PRIVATE foundation audio application audiofeature)
	target_include_directories(audiofeature-scriptapi PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CODE_ROOT}/addons ${CODE_ROOT}/audio)
	set_target_properties(audiofeature-scriptapi PROPERTIES CXX_VISIBILITY_PRESET hidden)
	add_dependencies(audiofeature-scriptapi audiofeature)
	set(AUDIOFEATURE_SCRIPTAPI_TARGET audiofeature-scriptapi CACHE INTERNAL "")
	set(AUDIOFEATURE_MANAGED_CS_FILES ${CMAKE_CURRENT_SOURCE_DIR}/scriptapi/Audio.cs CACHE INTERNAL "")
ENDIF()
