add_library(pf_core STATIC
    include/pf/cubes.h
    include/pf/legacy.h
    include/pf/modulation.h
    include/pf/modulators.h
    include/pf/nonblocking.h
    include/pf/param_help.h
    include/pf/params.h
    include/pf/preset.h
    include/pf/renamed.h
    include/pf/response.h
    include/pf/telemetry.h
    src/factory_cubes_data.cpp
    src/imprint_lpc.cpp
    src/lattice_eval.cpp
    src/legacy.cpp
    src/modulation.cpp
    src/params.cpp
    src/preset.cpp
    src/response.cpp)
target_include_directories(pf_core PUBLIC include)
target_compile_features(pf_core PUBLIC cxx_std_20)
target_link_libraries(pf_core PUBLIC hba_dsp hba_core PRIVATE pf_warnings)
