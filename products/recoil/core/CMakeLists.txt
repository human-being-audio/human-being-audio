add_library(rc_core STATIC
    include/rc/modulation.h
    include/rc/modulators.h
    include/rc/nonblocking.h
    include/rc/params.h
    include/rc/preset.h
    include/rc/telemetry.h
    src/modulation.cpp
    src/params.cpp
    src/preset.cpp)

target_include_directories(rc_core PUBLIC include)
target_compile_features(rc_core PUBLIC cxx_std_20)
target_link_libraries(rc_core PUBLIC hba_core hba_dsp PRIVATE rc_warnings)
