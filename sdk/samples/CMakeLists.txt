# The Notes sample. In this folder, from a Visual Studio x64 developer prompt:
#   cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build
#   build\notes.exe           the engine linked in
#   build\notes-client.exe    the engine in yurba-native.dll
cmake_minimum_required(VERSION 3.28)
project(yurba-native-sample LANGUAGES C CXX)

# the SDK's libraries are built with the DLL release CRT
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(YurbaNative CONFIG REQUIRED PATHS ${CMAKE_CURRENT_SOURCE_DIR}/.. NO_DEFAULT_PATH)

foreach(t notes notes-client)
    add_executable(${t} WIN32 notes/main.cpp notes/notes.rc)
    target_compile_definitions(${t} PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS
        _WIN32_WINNT=0x0A00 WINVER=0x0A00)
    target_compile_options(${t} PRIVATE /utf-8 /EHsc)
    yurba_native_add_app(${t} UI notes/ui)
endforeach()

target_link_libraries(notes PRIVATE yurba-native)

target_compile_definitions(notes-client PRIVATE SAMPLE_CLIENT)
target_link_libraries(notes-client PRIVATE yurba-native-client)
yurba_native_copy_runtime(notes-client)
