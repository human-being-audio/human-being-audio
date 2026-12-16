hba_add_signalsmith_stretch()
add_library(kd_engine STATIC
    include/kd/engine.h
    include/kd/sampler.h
    include/kd/hit_level.h
    include/kd/envelope.h
    src/engine.cpp
    src/sampler.cpp
    src/stretch.cpp
    src/convert.h)

target_include_directories(kd_engine PUBLIC include)
target_compile_features(kd_engine PUBLIC cxx_std_20)
target_link_libraries(kd_engine PUBLIC hba_dsp PRIVATE kd_warnings hba_signalsmith_stretch)
hba_require_nonblocking(kd_engine)
