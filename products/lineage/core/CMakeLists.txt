add_library(ln_core STATIC
    include/ln/curve.h
    include/ln/dsp_law.h
    include/ln/modulation.h
    include/ln/modulators.h
    include/ln/param_help.h
    include/ln/params.h
    include/ln/preset.h
    include/ln/print_recipe.h
    include/ln/renamed.h
    src/modulation.cpp
    src/params.cpp
    src/preset.cpp
    src/print_recipe.cpp)

target_include_directories(ln_core PUBLIC include)
target_compile_features(ln_core PUBLIC cxx_std_20)
target_link_libraries(ln_core PUBLIC hba_dsp hba_core PRIVATE nlohmann_json::nlohmann_json ln_warnings)
