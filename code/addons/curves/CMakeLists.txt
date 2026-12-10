#-------------------------------------------------------------------------------
# curves
#
# Generic curves: the format a curve file is written in, the curve that is baked from it, and the
# loader that reads it. Kept free of the render and game layers so the editor, a game and a test
# can all link it.
#-------------------------------------------------------------------------------
nebula_begin_module(curves)
fips_ide_group(addons)
target_precompile_headers(curves PRIVATE [["foundation/stdneb.h"]])
fips_files(
    curve.h
    curve.cc
    curveresource.h
    curveresource.cc
    curveloader.h
    curveloader.cc
    curvesystem.h
    curvesystem.cc
)
nebula_flatc(SYSTEM curves/curveresource.fbs)
fips_deps(foundation resource nflatbuffer flatbuffers)
nebula_end_module()
