add_library(vn_core STATIC
    include/vn/biquad.h
    include/vn/dac_law.h
    include/vn/modulation.h
    include/vn/param_help.h
    include/vn/params.h
    include/vn/preset.h
    include/vn/sample.h
    include/vn/sample_engine.h
    include/vn/telemetry.h
    include/vn/zplane_law.h
    src/params.cpp
    src/preset.cpp
    src/vault.cpp)

target_include_directories(vn_core PUBLIC include)
target_compile_features(vn_core PUBLIC cxx_std_20)
target_link_libraries(vn_core PUBLIC hba_dsp hba_core PRIVATE nlohmann_json::nlohmann_json vn_warnings)
