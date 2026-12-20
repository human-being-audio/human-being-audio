add_library(hx_core STATIC
    include/hx/filter_law.h
    include/hx/modulation.h
    include/hx/param_help.h
    include/hx/params.h
    include/hx/spectrum.h
    include/hx/preset.h
    include/hx/shaper_law.h
    include/hx/telemetry.h
    include/hx/vowel.h
    src/params.cpp
    src/preset.cpp)

target_include_directories(hx_core PUBLIC include)
target_compile_features(hx_core PUBLIC cxx_std_20)
target_link_libraries(hx_core PUBLIC hba_dsp hba_core PRIVATE nlohmann_json::nlohmann_json hx_warnings)
