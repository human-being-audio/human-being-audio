add_library(aps_engine STATIC
    include/aps/engine.h
    src/engine.cpp)

target_include_directories(aps_engine PUBLIC include)
target_compile_features(aps_engine PUBLIC cxx_std_20)
target_link_libraries(aps_engine PUBLIC aps_core hba_dsp PRIVATE aps_warnings)
hba_require_nonblocking(aps_engine)
