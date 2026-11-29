#-------------------------------------------------------------------------------
# test input
#-------------------------------------------------------------------------------

nebula_begin_app(testinput cmdline)
fips_src(. *.* GROUP test input)
fips_deps(foundation testbase input)
target_precompile_headers(testinput REUSE_FROM foundation)
nebula_end_app()
