#-------------------------------------------------------------------------------
# rmlui module
#-------------------------------------------------------------------------------

nebula_begin_module(rmlui)
fips_ide_group(addons)

fips_deps(render rmluicore)
target_precompile_headers(rmlui PRIVATE <render/stdneb.h>)
target_include_directories(rmlui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

fips_files(
    rmluicontext.cc
    rmluicontext.h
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

nebula_end_module()
