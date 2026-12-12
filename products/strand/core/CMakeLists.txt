add_library(sn_core STATIC
    include/sn/filter_law.h
    include/sn/modulation.h
    include/sn/param_help.h
    include/sn/params.h
    include/sn/spectrum.h
    include/sn/preset.h
    include/sn/shaper_law.h
    include/sn/telemetry.h
    include/sn/vowel.h
    src/params.cpp
    src/preset.cpp)

target_include_directories(sn_core PUBLIC include)
target_compile_features(sn_core PUBLIC cxx_std_20)
target_link_libraries(sn_core PUBLIC hba_dsp hba_core PRIVATE nlohmann_json::nlohmann_json sn_warnings)
