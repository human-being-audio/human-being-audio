add_library(vn_engine STATIC
    include/vn/engine.h
    src/engine.cpp
    src/sample_cell.h
    src/space.h)

target_include_directories(vn_engine PUBLIC include)
target_compile_features(vn_engine PUBLIC cxx_std_20)
target_link_libraries(vn_engine PUBLIC vn_core hba_dsp PRIVATE vn_warnings)
hba_require_nonblocking(vn_engine)
