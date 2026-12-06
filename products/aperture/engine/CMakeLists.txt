add_library(ap_engine STATIC
    include/ap/engine.h
    src/engine.cpp
    src/tone_stage.h)

target_include_directories(ap_engine
    PUBLIC include
    PRIVATE src)
target_compile_features(ap_engine PUBLIC cxx_std_20)
target_link_libraries(ap_engine PUBLIC ap_core hba_dsp PRIVATE ap_warnings)
hba_require_nonblocking(ap_engine)

add_library(ap_engine_internal INTERFACE)
target_include_directories(ap_engine_internal INTERFACE src)
target_link_libraries(ap_engine_internal INTERFACE ap_engine)
