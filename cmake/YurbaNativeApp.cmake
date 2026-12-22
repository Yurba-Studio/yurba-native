# yurba_native_add_app and yurba_native_add_webgl: the project includes this file, and so does the
# generated YurbaNativeConfig.cmake, so find_package(YurbaNative CONFIG) gives an application the
# same two functions.
include_guard(GLOBAL)

# a cache variable: yurba_native_add_app runs in an application's directory scope
set(YN_ANGLE_DIR "" CACHE INTERNAL "The folder with libEGL.dll and libGLESv2.dll for WebGL")
set(YURBA_ANGLE_DIR "" CACHE PATH "The folder with libEGL.dll and libGLESv2.dll for WebGL (empty: looked for)")
# YURBA_WORKSPACE and YURBA_OUT_DIR come with YurbaHTML's build system; an application that only loads
# the config has neither, and then only YURBA_ANGLE_DIR is searched
if(COMMAND yurba_fetch_deps AND YURBA_WORKSPACE AND NOT YURBA_ANGLE_DIR AND NOT YN_ANGLE_DIR
   AND NOT EXISTS ${YURBA_WORKSPACE}/deps/angle/libGLESv2.dll)
    yurba_fetch_deps(angle)
endif()
foreach(dir ${YURBA_ANGLE_DIR} ${YURBA_WORKSPACE}/deps/angle ${YURBA_OUT_DIR})
    if(NOT YN_ANGLE_DIR AND EXISTS ${dir}/libGLESv2.dll)
        set(YN_ANGLE_DIR ${dir} CACHE INTERNAL "The folder with libEGL.dll and libGLESv2.dll for WebGL")
    endif()
endforeach()

# WebGL loads ANGLE from the folder of the exe
function(yurba_native_add_webgl target)
    if(NOT YN_ANGLE_DIR)
        message(STATUS "yurba-native: no ANGLE (YURBA_ANGLE_DIR), so ${target} has no WebGL (YurbaHTML-JS/tools/angle)")
        return()
    endif()
    foreach(file libEGL.dll libGLESv2.dll)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${YN_ANGLE_DIR}/${file} $<TARGET_FILE_DIR:${target}>/${file})
    endforeach()
endfunction()

# yurba_native_add_app(<target> UI <folder> [NO_WEBGL] [SNAPSHOT]): packs the folder into the exe's resources.
# SNAPSHOT: <exe>.snapshot.bin next to it, for a faster first start (yurba_add_snapshot)
function(yurba_native_add_app target)
    cmake_parse_arguments(YN "NO_WEBGL;SNAPSHOT" "UI" "" ${ARGN})
    # the DLL CRT next to the exe (YURBA_CRT_DLLS: from the SDK or the engine's build)
    foreach(_dll ${YURBA_CRT_DLLS})
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_dll} $<TARGET_FILE_DIR:${target}>)
    endforeach()
    if(NOT YN_NO_WEBGL)
        yurba_native_add_webgl(${target})
    endif()
    if(YN_SNAPSHOT)
        yurba_add_snapshot(${target})
    endif()
    get_filename_component(_ui ${YN_UI} ABSOLUTE)
    file(GLOB_RECURSE _files CONFIGURE_DEPENDS ${_ui}/*)
    set(_pack ${CMAKE_CURRENT_BINARY_DIR}/${target}_ui.ynpk)
    set(_rc ${CMAKE_CURRENT_BINARY_DIR}/${target}_ui.rc)
    # in an application the target is imported (export() in yurba_export), and an imported target
    # can't be a build dependency: then only the file is the dependency
    set(_tool $<TARGET_FILE:yurba-pack>)
    get_target_property(_imported yurba-pack IMPORTED)
    if(_imported)
        set(_tool_dep ${_tool})
    else()
        set(_tool_dep yurba-pack)
    endif()
    add_custom_command(OUTPUT ${_pack}
        COMMAND ${_tool} ${_ui} ${_pack}
        DEPENDS ${_tool_dep} ${_files}
        COMMENT "Packing the UI of ${target}")
    file(TO_NATIVE_PATH ${_pack} _pack_native)
    string(REPLACE "\\" "\\\\" _pack_rc "${_pack_native}")
    file(GENERATE OUTPUT ${_rc} CONTENT "YURBA_NATIVE_UI RCDATA \"${_pack_rc}\"\n")
    target_sources(${target} PRIVATE ${_rc})
    set_source_files_properties(${_rc} PROPERTIES OBJECT_DEPENDS ${_pack})
endfunction()
