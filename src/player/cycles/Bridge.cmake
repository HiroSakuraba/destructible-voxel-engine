# Pass as CMAKE_PROJECT_INCLUDE to an isolated standalone Cycles build.
# Reuse its application compile settings and dependency list without modifying
# the upstream checkout or linking the standalone main into DVE.
include_guard(GLOBAL)
function(dve_add_cycles_bridge)
    if(NOT TARGET cycles OR NOT WIN32)
        message(FATAL_ERROR "DVE Cycles needs the Windows standalone Cycles 5.3 target")
    endif()
    add_library(dve_cycles SHARED "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/cycles_plugin.cpp")
    foreach(prop IN ITEMS INCLUDE_DIRECTORIES COMPILE_DEFINITIONS COMPILE_OPTIONS
                          LINK_DIRECTORIES LINK_OPTIONS LINK_LIBRARIES)
        get_target_property(value cycles ${prop})
        if(value)
            set_property(TARGET dve_cycles PROPERTY ${prop} "${value}")
        endif()
    endforeach()
    get_target_property(app_dir cycles SOURCE_DIR)
    get_directory_property(defs DIRECTORY "${app_dir}" COMPILE_DEFINITIONS)
    target_compile_definitions(dve_cycles PRIVATE ${defs})
    target_compile_features(dve_cycles PRIVATE cxx_std_20)
    install(TARGETS dve_cycles RUNTIME DESTINATION .)
endfunction()
cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL dve_add_cycles_bridge)
