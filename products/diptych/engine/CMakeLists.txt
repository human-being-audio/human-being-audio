add_library(dp_engine STATIC
    include/dp/engine.h
    src/instrument_filter.h
    src/engine.cpp)

target_include_directories(dp_engine
    PUBLIC include
    PRIVATE src)
target_compile_features(dp_engine PUBLIC cxx_std_20)
target_link_libraries(dp_engine PUBLIC dp_core hba_dsp PRIVATE dp_warnings)
hba_require_nonblocking(dp_engine)

add_library(dp_engine_internal INTERFACE)
target_include_directories(dp_engine_internal INTERFACE src)
target_link_libraries(dp_engine_internal INTERFACE dp_engine)
target_include_directories(dp_engine_internal INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/../../halide/engine/src")
target_include_directories(dp_engine PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../halide/engine/src")
