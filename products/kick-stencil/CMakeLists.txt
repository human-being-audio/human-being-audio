cmake_minimum_required(VERSION 3.25)

set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")

project(KickStencil VERSION 1.2.5 LANGUAGES C CXX)

include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProject.cmake")
hba_product_setup(DT)
add_subdirectory(core)
add_subdirectory(engine)
add_subdirectory(tools)
hba_product_plugin(DT ui plugin)
hba_product_tests(DT)
