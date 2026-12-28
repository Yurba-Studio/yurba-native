# YurbaNative SDK

Windows desktop applications in HTML, CSS and JavaScript, built against the engine's static libraries without
building the engine

```cmake
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
find_package(YurbaNative CONFIG REQUIRED PATHS C:/sdk/YurbaNative NO_DEFAULT_PATH)
add_executable(app WIN32 main.cpp)
target_link_libraries(app PRIVATE yurba-native)
yurba_native_add_app(app UI ui)          # the ui folder is packed into the exe on every build
```

## What it has

| Folder | What |
| --- | --- |
| `include` | `yurba/native/native.h` (C++), `yurba/native/client.h` (the same over `yurba-native.dll`), `yurba/native/types.h` (included by both), `yurba/native/c.h` (C), `yurba/native/native.d.ts` (the pages' `yurba.native` types) and the YurbaEmbed headers it includes |
| `lib\x64` | `yurba-native.lib` and the engine's libraries, V8 (`v8_monolith.lib`) among them; `yurba-native-client.lib` and `yurba-embed-client.lib`; `yurba-native-dll.lib` |
| `bin\x64` | `yurba-pack.exe`, `yurba-native.dll` (the C API) and its `yurba-native.snapshot.bin`, the CRT DLLs (`vcruntime140*.dll`, `msvcp140*.dll`), `libEGL.dll` and `libGLESv2.dll` for WebGL |
| `cmake` | `YurbaNativeConfig.cmake` for [`find_package`](https://cmake.org/cmake/help/latest/command/find_package.html), with `yurba_native_add_app`, `yurba_native_add_webgl` and `yurba_native_copy_runtime` |
| `samples` | the Notes sample, with the engine linked in and over the DLL |

The targets: `yurba-native` (C++, `yurba/native/native.h`; brings the engine, the Windows libraries and an 8 MB stack),
`yurba-native-client` (C++, `yurba/native/client.h`; the engine stays in `yurba-native.dll`, which the program loads with
`native::load_engine`), `yurba-native-c` (C, `yurba/native/c.h` over `yurba-native.dll`) and `yurba-pack`. `yurba_native_add_app` copies the CRT
DLLs, `libEGL.dll` and `libGLESv2.dll` next to the exe; ship them with the program, with `LICENSE` and
`THIRD_PARTY_NOTICES.txt`. A program that uses `yurba-native-client` or `yurba-native-c` ships
`yurba-native.dll` and `yurba-native.snapshot.bin` as well; `yurba_native_copy_runtime(<target>)` puts them next to it.

## Requirements

Windows 10 or 11 x64, Visual Studio 2026 (MSVC toolset v145) or newer, CMake 3.28+. The libraries are built with the
DLL release CRT ([`/MD`](https://learn.microsoft.com/en-us/cpp/build/reference/md-mt-ld-use-run-time-library)) and
C++23, so a program that links them builds with `/MD` and C++23 too.

## Build the sample

From a Visual Studio x64 developer prompt in `samples`:

```
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
build\notes.exe
build\notes-client.exe
```

`notes.exe --dev --ui notes\ui` reads the pages from the folder and reloads them on save; F12 opens the developer
tools. The full documentation, and building the engine from source, are in the YurbaNative repository (`docs`).
