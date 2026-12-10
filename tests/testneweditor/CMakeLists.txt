#-------------------------------------------------------------------------------
# test the new editor's scene document
#-------------------------------------------------------------------------------

nebula_begin_app(testneweditor cmdline)
fips_src(. *.* GROUP test neweditor)

# The document now lives with the level formats in the application library, which this test
# links: the game database, the json reader and writer, and the extension hooks all come with it
target_include_directories(testneweditor PRIVATE ${NROOT}/toolkit)

fips_deps(foundation testbase application memdb)
target_precompile_headers(testneweditor REUSE_FROM foundation)
nebula_end_app()
