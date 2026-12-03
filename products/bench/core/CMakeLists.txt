add_library(bn_core STATIC
    include/bn/curve.h
    include/bn/dsp_law.h
    include/bn/lut_adaa.h
    include/bn/modulation.h
    include/bn/modulators.h
    include/bn/nonblocking.h
    include/bn/params.h
    include/bn/preset.h
    src/modulation.cpp
    src/params.cpp
    src/preset.cpp)

target_include_directories(bn_core PUBLIC include)
target_compile_features(bn_core PUBLIC cxx_std_20)
target_link_libraries(bn_core PUBLIC hba_dsp hba_core PRIVATE nlohmann_json::nlohmann_json bn_warnings)
