cmake_minimum_required(VERSION 3.25)

set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")

project(Ligature VERSION 2.2.2 LANGUAGES C CXX)

include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProject.cmake")
hba_product_setup(LG)
add_subdirectory(core)
add_subdirectory(engine)
option(LG_BUILD_VOICES "Build the studio voices (Torus Glide, Lineage, Datum and Strike Body engines)" ON)
if(LG_BUILD_VOICES)
    add_subdirectory(voices)
endif()
add_subdirectory(tools)
hba_product_plugin(LG ui plugin)
hba_product_tests(LG)
