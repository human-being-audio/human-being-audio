# hba_product(<slug>) reads the product's identity from studio.json into HBA_* variables, generates
# studio/Product.h from modules/studio-ui/Product.h.in, and defines the hba_studio_ui target. Call it
# after JUCE is available (it uses juce_add_binary_data). Each product configures on its own, so this
# also works when an IDE opens a single product.
function(hba_product slug)
    set(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/..")
    set(catalog "${root}/studio.json")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${catalog}")
    file(READ "${catalog}" studio)
    foreach(key publisher website repository)
        string(JSON HBA_${key} GET "${studio}" ${key})
        set(HBA_${key} "${HBA_${key}}" PARENT_SCOPE)
    endforeach()
    foreach(key name bundle manufacturerCode pluginCode license)
        string(JSON HBA_${key} GET "${studio}" products "${slug}" ${key})
        set(HBA_${key} "${HBA_${key}}" PARENT_SCOPE)
    endforeach()
    configure_file("${root}/modules/studio-ui/Product.h.in" "studio/Product.h" @ONLY)
    juce_add_binary_data(hba_studio_art HEADER_NAME HbaStudioArt.h NAMESPACE HbaStudioArt
        SOURCES "${root}/design/studio/mark.png")
    add_library(hba_studio_ui INTERFACE)
    target_link_libraries(hba_studio_ui INTERFACE hba_studio_art)
    target_include_directories(hba_studio_ui INTERFACE "${root}/modules/studio-ui" "${CMAKE_CURRENT_BINARY_DIR}")
endfunction()

# hba_companion(<slug> <target>) reads a second plug-in the product's installers hold, studio.json's
# products.<slug>.companions.<target>, into HBA_companion_name, HBA_companion_bundle and HBA_companion_pluginCode.
# The installers hold a companion's VST3 and Audio Unit, so build it with FORMATS VST3 AU.
function(hba_companion slug target)
    file(READ "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../studio.json" studio)
    foreach(key name bundle pluginCode)
        string(JSON value GET "${studio}" products "${slug}" companions "${target}" ${key})
        set(HBA_companion_${key} "${value}" PARENT_SCOPE)
    endforeach()
endfunction()
