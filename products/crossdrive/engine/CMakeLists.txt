add_library(xd_engine STATIC
    include/xd/engine.h
    src/engine.cpp)

target_include_directories(xd_engine
    PUBLIC include
    PRIVATE src)
target_compile_features(xd_engine PUBLIC cxx_std_20)
target_link_libraries(xd_engine PUBLIC xd_core hba_dsp PRIVATE xd_warnings)
hba_require_nonblocking(xd_engine)

add_library(xd_engine_internal INTERFACE)
target_include_directories(xd_engine_internal INTERFACE src)
target_link_libraries(xd_engine_internal INTERFACE xd_engine)
