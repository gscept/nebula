nebula_begin_app(testrmlui windowed)

fips_files(
    main.cc
    rmluifeatureunit.h
    rmluifeatureunit.cc
)

fips_deps(foundation application graphicsfeature render resource rmlui)
target_precompile_headers(testrmlui PRIVATE [["foundation/stdneb.h"]] [["application/stdneb.h"]] [["render/stdneb.h"]])
nebula_end_app()
