# YurbaNative SDK: the C++ library with the whole engine, yurba-pack and the CMake functions of YurbaNative.
#   find_package(YurbaNative CONFIG REQUIRED PATHS <the SDK folder>)
#   target_link_libraries(app PRIVATE yurba-native)        # C++: yurba/native/native.h
#   yurba_native_add_app(app UI ui)                         # the ui folder packed into the exe, ANGLE next to it
#   target_link_libraries(tool PRIVATE yurba-native-c)      # C: yurba/native/c.h over yurba-native.dll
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
# from lib\x64; the libraries carry no .pdb, hence /ignore:4099. V8 wants an 8 MB main-thread stack.
add_library(yurba-native STATIC IMPORTED)
set_target_properties(yurba-native PROPERTIES
    IMPORTED_LOCATION ${_yn_root}/lib/x64/yurba-native.lib
    INTERFACE_INCLUDE_DIRECTORIES ${_yn_root}/include
    INTERFACE_COMPILE_FEATURES cxx_std_23
    INTERFACE_LINK_LIBRARIES "${_yn_engine_libs};${_yn_system_libs}"
    INTERFACE_LINK_DIRECTORIES ${_yn_root}/lib/x64
    INTERFACE_LINK_OPTIONS "/STACK:8388608;/ignore:4099")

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
