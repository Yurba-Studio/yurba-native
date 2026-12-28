# YurbaNative SDK: the C++ library with the whole engine, yurba-pack and the CMake functions of YurbaNative.
#   find_package(YurbaNative CONFIG REQUIRED PATHS <the SDK folder>)
#   target_link_libraries(app PRIVATE yurba-native)        # C++: yurba/native/native.h
#   yurba_native_add_app(app UI ui)                         # the ui folder packed into the exe, ANGLE next to it
#   target_link_libraries(app PRIVATE yurba-native-client) # C++: yurba/native/client.h, the engine in yurba-native.dll
#   target_link_libraries(tool PRIVATE yurba-native-c)      # C: yurba/native/c.h over yurba-native.dll
#   yurba_native_copy_runtime(app)                          # yurba-native.dll and what goes with it next to the exe
include_guard(GLOBAL)

get_filename_component(_yn_root ${CMAKE_CURRENT_LIST_DIR}/.. ABSOLUTE)
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "YurbaNative SDK: x64 only")
endif()
if(NOT MSVC)
    message(FATAL_ERROR "YurbaNative SDK: the libraries are built with MSVC")
endif()

# _yn_engine_libs (the engine's static libraries in lib\x64, link order) and _yn_system_libs, written by pack-sdk.ps1
include(${CMAKE_CURRENT_LIST_DIR}/YurbaNativeLibs.cmake)
list(TRANSFORM _yn_engine_libs PREPEND ${_yn_root}/lib/x64/)

# static C++ libraries built with /MD: the program uses the DLL CRT too. V8 (v8_monolith.lib) is linked by name
# from lib\x64; the libraries carry no .pdb, hence /ignore:4099. V8 wants an 8 MB main-thread stack. Media Foundation is
# loaded on demand, since Windows N has none; /ignore:4199: a program may not use all of it.
set(_yn_media_dlls mf.dll mfplat.dll mfreadwrite.dll avrt.dll)
list(TRANSFORM _yn_media_dlls PREPEND /DELAYLOAD:)
add_library(yurba-native STATIC IMPORTED)
set_target_properties(yurba-native PROPERTIES
    IMPORTED_LOCATION ${_yn_root}/lib/x64/yurba-native.lib
    INTERFACE_INCLUDE_DIRECTORIES ${_yn_root}/include
    INTERFACE_COMPILE_FEATURES cxx_std_23
    INTERFACE_LINK_LIBRARIES "${_yn_engine_libs};${_yn_system_libs}"
    INTERFACE_LINK_DIRECTORIES ${_yn_root}/lib/x64
    INTERFACE_LINK_OPTIONS "/STACK:8388608;/ignore:4099;/ignore:4199;${_yn_media_dlls}")

# yurba-embed-client.lib has the JSON code. The app's thread runs V8, which wants the 8 MB stack here too.
add_library(yurba-native-client STATIC IMPORTED)
set_target_properties(yurba-native-client PROPERTIES
    IMPORTED_LOCATION ${_yn_root}/lib/x64/yurba-native-client.lib
    INTERFACE_INCLUDE_DIRECTORIES ${_yn_root}/include
    INTERFACE_COMPILE_FEATURES cxx_std_23
    INTERFACE_LINK_LIBRARIES ${_yn_root}/lib/x64/yurba-embed-client.lib
    INTERFACE_LINK_OPTIONS /STACK:8388608)

add_library(yurba-native-c SHARED IMPORTED)
set_target_properties(yurba-native-c PROPERTIES
    IMPORTED_LOCATION ${_yn_root}/bin/x64/yurba-native.dll
    IMPORTED_IMPLIB ${_yn_root}/lib/x64/yurba-native-dll.lib
    INTERFACE_INCLUDE_DIRECTORIES ${_yn_root}/include
    INTERFACE_COMPILE_DEFINITIONS YURBA_NATIVE_DLL)

add_executable(yurba-pack IMPORTED)
set_target_properties(yurba-pack PROPERTIES IMPORTED_LOCATION ${_yn_root}/bin/x64/yurba-pack.exe)

# ANGLE for WebGL from the SDK, unless the project names another folder
if(NOT YURBA_ANGLE_DIR)
    set(YURBA_ANGLE_DIR ${_yn_root}/bin/x64 CACHE PATH "The folder with libEGL.dll and libGLESv2.dll for WebGL" FORCE)
endif()
# the DLL CRT from the SDK, for yurba_native_add_app
file(GLOB YURBA_CRT_DLLS ${_yn_root}/bin/x64/vcruntime140*.dll ${_yn_root}/bin/x64/msvcp140*.dll)
include(${CMAKE_CURRENT_LIST_DIR}/YurbaSnapshot.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/YurbaNativeApp.cmake)

set(YurbaNative_RUNTIME_DIR ${_yn_root}/bin/x64 CACHE INTERNAL "yurba-native.dll and the DLLs that go with it")

# yurba-native.dll and its snapshot, the DLL CRT, libEGL.dll and libGLESv2.dll next to the target's exe
function(yurba_native_copy_runtime target)
    file(GLOB _files ${YurbaNative_RUNTIME_DIR}/*.dll ${YurbaNative_RUNTIME_DIR}/*.snapshot.bin)
    foreach(_file ${_files})
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_file} $<TARGET_FILE_DIR:${target}>)
    endforeach()
endfunction()
