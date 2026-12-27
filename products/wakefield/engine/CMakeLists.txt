add_library(wk_engine STATIC
    include/wk/engine.h
    src/engine.cpp)

target_include_directories(wk_engine
    PUBLIC include
    PRIVATE src)
target_compile_features(wk_engine PUBLIC cxx_std_20)
target_link_libraries(wk_engine PUBLIC wk_core hba_dsp PRIVATE wk_warnings)
hba_require_nonblocking(wk_engine)

add_library(wk_engine_internal INTERFACE)
target_include_directories(wk_engine_internal INTERFACE src)
target_link_libraries(wk_engine_internal INTERFACE wk_engine)

set(WK_GPU_SOURCES
    include/wk/gpu_backend.h
    src/gpu_backend.cpp
    src/gpu_cpu.cpp)

if(APPLE)
    list(APPEND WK_GPU_SOURCES src/gpu_metal.mm)
elseif(WIN32)
    list(APPEND WK_GPU_SOURCES src/gpu_d3d11.cpp)
elseif(UNIX)
    list(APPEND WK_GPU_SOURCES src/gpu_vulkan.cpp src/wavefield_spv.h)
endif()

add_library(wk_gpu_compute STATIC ${WK_GPU_SOURCES})
target_include_directories(wk_gpu_compute PUBLIC include PRIVATE src)
target_compile_features(wk_gpu_compute PUBLIC cxx_std_20)
target_link_libraries(wk_gpu_compute PUBLIC wk_core PRIVATE wk_warnings)

if(APPLE)
    set_source_files_properties(src/gpu_metal.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(wk_gpu_compute PRIVATE "-framework Metal" "-framework Foundation")
elseif(WIN32)
    target_link_libraries(wk_gpu_compute PRIVATE d3d11 d3dcompiler dxgi)
elseif(UNIX)
    target_link_libraries(wk_gpu_compute PRIVATE ${CMAKE_DL_LIBS})
endif()
