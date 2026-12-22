add_library(bn_engine STATIC
    include/bn/engine.h
    src/modules.h
    src/engine.cpp)

target_include_directories(bn_engine PUBLIC include)
target_compile_features(bn_engine PUBLIC cxx_std_20)
target_link_libraries(bn_engine PUBLIC bn_core hba_dsp PRIVATE bn_warnings)
hba_require_nonblocking(bn_engine)
