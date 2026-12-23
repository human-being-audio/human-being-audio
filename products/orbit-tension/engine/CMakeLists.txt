add_library(co_engine STATIC
    include/co/engine.h
    src/engine.cpp
    src/tail.h)

target_include_directories(co_engine
    PUBLIC include
    PRIVATE src)
target_compile_features(co_engine PUBLIC cxx_std_20)
target_link_libraries(co_engine PUBLIC co_core hba_dsp PRIVATE co_warnings)
hba_require_nonblocking(co_engine)

add_library(co_engine_internal INTERFACE)
target_include_directories(co_engine_internal INTERFACE src)
target_link_libraries(co_engine_internal INTERFACE co_engine)
