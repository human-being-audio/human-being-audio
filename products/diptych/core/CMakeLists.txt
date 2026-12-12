add_library(dp_core STATIC
    include/dp/circuit.h
    include/dp/instrument.h
    include/dp/modulation.h
    include/dp/modulators.h
    include/dp/param_help.h
    include/dp/params.h
    include/dp/preset.h
    include/dp/renamed.h
    include/dp/telemetry.h
    src/modulation.cpp
    src/params.cpp
    src/preset.cpp)
target_include_directories(dp_core PUBLIC include)
target_compile_features(dp_core PUBLIC cxx_std_20)
target_link_libraries(dp_core PUBLIC hba_dsp hba_core PRIVATE dp_warnings)

# Compile the original instrument laws into Diptych so the voicing and the response have one source.
target_include_directories(dp_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../../halide/core/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../vernier/core/include")
