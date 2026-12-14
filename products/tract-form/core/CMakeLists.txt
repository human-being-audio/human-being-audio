add_library(tf_core STATIC
    include/tf/filter_law.h
    include/tf/modulation.h
    include/tf/param_help.h
    include/tf/params.h
    include/tf/spectrum.h
    include/tf/preset.h
    include/tf/shaper_law.h
    include/tf/telemetry.h
    include/tf/fseq.h
    src/params.cpp
    src/preset.cpp)

target_include_directories(tf_core PUBLIC include)
target_compile_features(tf_core PUBLIC cxx_std_20)
target_link_libraries(tf_core PUBLIC hba_dsp hba_core PRIVATE nlohmann_json::nlohmann_json tf_warnings)
