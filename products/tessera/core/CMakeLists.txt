add_library(ts_core STATIC
    include/ts/modulation.h
    include/ts/nonblocking.h
    include/ts/param_help.h
    include/ts/params.h
    include/ts/preset.h
    include/ts/telemetry.h
    include/ts/terrain.h
    src/params.cpp
    src/preset.cpp
    src/terrain.cpp)

target_include_directories(ts_core PUBLIC include)
target_compile_features(ts_core PUBLIC cxx_std_20)
target_link_libraries(ts_core PUBLIC hba_dsp hba_core PRIVATE nlohmann_json::nlohmann_json ts_warnings)
