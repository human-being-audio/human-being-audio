cmake_minimum_required(VERSION 3.25)
include("${CMAKE_CURRENT_LIST_DIR}/VisageClasses.cmake")
execute_process(COMMAND /usr/bin/otool -v -s __TEXT __objc_classname "${binary}"
    OUTPUT_VARIABLE classes COMMAND_ERROR_IS_FATAL ANY)
if(companion)
    # It loads beside the product's plug-in, which registers these classes in the same host.
    if(classes MATCHES "Visage[A-Za-z0-9_]+|PopupMenuTarget")
        message(FATAL_ERROR "${binary}: holds ${CMAKE_MATCH_0}. A companion's editor uses JUCE alone (hba_companion in "
            "cmake/StudioProduct.cmake): two plug-ins in one host cannot both register ${product}'s Visage classes.")
    endif()
else()
    hba_check_visage_classes("${product}" "${classes}")
endif()
