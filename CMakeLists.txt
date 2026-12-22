cmake_minimum_required(VERSION 3.28)
project(YurbaNative LANGUAGES C CXX RC)
# yurba_require() comes with YurbaHTML
if(NOT COMMAND yurba_require)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../YurbaHTML/cmake/YurbaCommon.cmake)
        include(${CMAKE_CURRENT_SOURCE_DIR}/../YurbaHTML/cmake/YurbaCommon.cmake)
    else()
        set(YURBA_GIT_BASE https://github.com/Yurba-Studio CACHE STRING "Where the Yurba projects not in YURBA_WORKSPACE are downloaded from")
        set(YURBA_GIT_TAG main CACHE STRING "The branch or tag of a downloaded Yurba project whose yurba_require names no TAG")
        include(FetchContent)
        FetchContent_Declare(YurbaHTML GIT_REPOSITORY ${YURBA_GIT_BASE}/yurba-html.git GIT_TAG ${YURBA_GIT_TAG}
            GIT_SHALLOW TRUE SOURCE_SUBDIR _none)
        FetchContent_MakeAvailable(YurbaHTML)
        include(${yurbahtml_SOURCE_DIR}/cmake/YurbaCommon.cmake)
    endif()
endif()
yurba_require(YurbaEmbed)
yurba_require(YurbaDisplay)

set(YN_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(YN_ENGINE_LIBS yurba-embed yurba-display-d3d11 zlib)
set(YN_SYSTEM_LIBS d3d11 dxgi dcomp dwmapi shcore imm32 version comctl32 shell32 ole32 uuid user32 gdi32 advapi32
    dbghelp psapi)
set(YN_DEFINES _WIN32_WINNT=0x0A00 WINVER=0x0A00 NTDDI_VERSION=0x0A00000B UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
    _CRT_SECURE_NO_WARNINGS)

# tests and samples have non-ASCII text
add_compile_options(/utf-8)

set(YN_SOURCES
    src/util.cpp
    src/pack.cpp
    src/app.cpp
    src/window.cpp
    src/modules.cpp
    src/dialogs.cpp
    src/menus.cpp
    src/tray.cpp
    src/c_api.cpp
    src/crash.cpp
    src/toast.cpp
    src/uia.cpp
    src/uia_text.cpp
    src/drop.cpp
)

add_library(yurba-native STATIC ${YN_SOURCES})
target_include_directories(yurba-native PUBLIC include)
target_compile_definitions(yurba-native PRIVATE ${YN_DEFINES})
target_link_libraries(yurba-native PUBLIC ${YN_ENGINE_LIBS} ${YN_SYSTEM_LIBS})
yurba_standard(yurba-native 23)

add_executable(yurba-pack tools/yurba-pack.cpp src/pack.cpp src/util.cpp)
target_compile_definitions(yurba-pack PRIVATE ${YN_DEFINES})
target_link_libraries(yurba-pack PRIVATE zlib shell32 ole32)
# the header-only codecs of YurbaHTML (yurba/html/codec.h), without linking the engine
target_include_directories(yurba-pack PRIVATE $<TARGET_PROPERTY:yurba-html,INTERFACE_INCLUDE_DIRECTORIES>)
yurba_standard(yurba-pack 23)

# yurba_native_add_app and yurba_native_add_webgl; the generated config includes the same file,
# so an application gets them from find_package(YurbaNative CONFIG)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/YurbaNativeApp.cmake)
set_property(GLOBAL APPEND PROPERTY YURBA_REQUIRED_CONFIGS ${CMAKE_CURRENT_SOURCE_DIR}/cmake/YurbaNativeApp.cmake)

if(YURBA_PLATFORM STREQUAL x64)
    add_library(yurba-native-dll SHARED ${YN_SOURCES})
    # the import library is yurba-native-dll.lib, since yurba-native.lib is the static one
    set_target_properties(yurba-native-dll PROPERTIES OUTPUT_NAME yurba-native ARCHIVE_OUTPUT_NAME yurba-native-dll)
    target_include_directories(yurba-native-dll PUBLIC include)
    target_compile_definitions(yurba-native-dll PRIVATE ${YN_DEFINES} YURBA_NATIVE_BUILD_DLL)
    target_compile_definitions(yurba-native-dll INTERFACE YURBA_NATIVE_DLL)
    target_link_libraries(yurba-native-dll PRIVATE ${YN_ENGINE_LIBS} ${YN_SYSTEM_LIBS})
    yurba_standard(yurba-native-dll 23)
    yurba_add_snapshot(yurba-native-dll)

    add_executable(yurba-native-notes WIN32 samples/notes/main.cpp samples/notes/notes.rc)
    target_compile_definitions(yurba-native-notes PRIVATE ${YN_DEFINES})
    target_link_libraries(yurba-native-notes PRIVATE yurba-native)
    target_link_options(yurba-native-notes PRIVATE /STACK:8388608)
    yurba_standard(yurba-native-notes 23)
    yurba_native_add_app(yurba-native-notes UI samples/notes/ui SNAPSHOT)

    add_executable(native_test tests/native_test.cpp)
    target_include_directories(native_test PRIVATE src)
    target_compile_definitions(native_test PRIVATE ${YN_DEFINES})
    target_link_libraries(native_test PRIVATE yurba-native)
    target_link_options(native_test PRIVATE /STACK:8388608)
    yurba_standard(native_test 23)
    yurba_native_add_app(native_test UI tests/ui)
endif()

set(_yn_export yurba-native yurba-pack)
if(TARGET yurba-native-dll)
    list(APPEND _yn_export yurba-native-dll)
endif()
yurba_export(${_yn_export})
