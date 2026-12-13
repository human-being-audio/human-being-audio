add_library(vr_core STATIC
    include/vr/dsp_law.h
    include/vr/modulation.h
    include/vr/param_help.h
    include/vr/params.h
    include/vr/preset.h
    include/vr/sequencer.h
    include/vr/telemetry.h
    src/params.cpp
    src/preset.cpp)

target_include_directories(vr_core PUBLIC include)
target_compile_features(vr_core PUBLIC cxx_std_20)
target_link_libraries(vr_core PUBLIC hba_dsp hba_core PRIVATE nlohmann_json::nlohmann_json vr_warnings)
