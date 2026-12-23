add_library(cr_engine STATIC
    include/cr/engine.h
    src/chirp_stage.h
    src/clip_stage.h
    src/engine.cpp
    src/fixed_delay.h
    src/limit_stage.h
    src/linear_split.h
    src/ott_stage.h)

target_include_directories(cr_engine
    PUBLIC include
    PRIVATE src)
target_compile_features(cr_engine PUBLIC cxx_std_20)
target_link_libraries(cr_engine PUBLIC cr_core hba_dsp PRIVATE cr_warnings)
hba_require_nonblocking(cr_engine)

add_library(cr_engine_internal INTERFACE)
target_include_directories(cr_engine_internal INTERFACE src)
target_link_libraries(cr_engine_internal INTERFACE cr_engine)
