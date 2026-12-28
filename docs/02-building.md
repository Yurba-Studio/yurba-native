# Building

YurbaNative is built with CMake and Ninja, on top of YurbaEmbed and YurbaDisplay:

| Target | Header | What it has |
| --- | --- | --- |
| `yurba-native` | `yurba/native/native.h`, `yurba/native/c.h` | Static library: the C++ API and the C API; linking it brings the engine and the Windows libraries |
| `yurba-native-dll` | `yurba/native/c.h` | `yurba-native.dll`, the C API for other languages (import library `yurba-native-dll.lib`); x64 only |
| `yurba-native-client` | `yurba/native/client.h` | Static library: the C++ API over `yurba-native.dll`, loaded at run time ([the client library](03-api.md#the-client-library)); x64 only |
| `yurba-pack` | | `yurba-pack.exe`, the packing tool ([Packing the UI](06-packing.md)) |
| `yurba-native-notes`, `yurba-native-notes-client` | | The "Notes" sample (`samples/notes`) with the engine linked in, and the same source over `yurba-native.dll`; x64 only |
| `native_test`, `native_client_test` | | The tests (`tests/`); x64 only ([Testing](05-testing.md)) |

An application links `yurba-native` or `yurba-native-client`, never both: they define the same classes, and each brings
the JSON code of YurbaEmbed.

`include/yurba/native/native.d.ts` has the TypeScript types of `yurba.native` and `yurba.on` for the pages.

## Requirements

| Name | Version | Where |
| --- | --- | --- |
| Visual Studio | 2026 18.11 LTSC or 18.12+ with "Desktop development with C++" (MSVC v145; CMake and Ninja come with it) | https://visualstudio.microsoft.com/ |
| CMake | 3.28+ | with Visual Studio |
| YurbaEmbed, YurbaDisplay and the projects under them | the same workspace | next to this folder, or downloaded ([How projects find each other](https://github.com/Yurba-Studio/yurba-html/blob/main/docs/06-build-system.md#how-projects-find-each-other)) |
| V8 | the build YurbaHTML-JS uses | `deps` next to the projects, downloaded by the configure step ([Getting deps](https://github.com/Yurba-Studio/yurba-html/blob/main/docs/06-build-system.md#getting-deps)) or built ([V8 and ANGLE](https://github.com/Yurba-Studio/yurba-html-js/blob/main/docs/06-v8-and-angle.md)) |
| ANGLE (WebGL only) | `libEGL.dll`, `libGLESv2.dll` | `deps\angle` (downloaded the same way) or `YURBA_ANGLE_DIR` ([WebGL](03-api.md#webgl)) |

## Building from source

From a "Developer PowerShell for VS 2026" (x64):

```
cmake --preset x64-release
cmake --build --preset x64-release
dist\x64-release\yurba-native-notes.exe
```

Projects missing from the workspace are downloaded from GitHub at the version this project pins
([How projects find each other](https://github.com/Yurba-Studio/yurba-html/blob/main/docs/06-build-system.md#how-projects-find-each-other)).

| Preset | What it is |
| --- | --- |
| `x64-release` | x64 Release, V8 with the JIT |
| `x64-lite` | x64 Release, V8 without the JIT |
| `x86-lite` | Win32 Release, V8 without the JIT: only `yurba-native` and `yurba-pack` |
| `x64-debug` | x64 Debug |
| `x64-memcheck` | [AddressSanitizer](https://learn.microsoft.com/en-us/cpp/sanitizers/asan) |
| `x64-fuzzer` | AddressSanitizer with libFuzzer |
| `x64-ltcg` | Release with link-time code generation |

Objects, `.lib` and `.pdb` files go to `build\<preset>`, programs and DLLs to `dist\<preset>`, with the CRT DLLs
(`vcruntime140*.dll`, `msvcp140*.dll`): every preset uses the DLL release CRT
([`/MD`](https://learn.microsoft.com/en-us/cpp/build/reference/md-mt-ld-use-run-time-library)). Sources are compiled
as C++23 with `/utf-8`. The sample and the tests link with `/STACK:8388608` (V8 wants an 8 MB main-thread stack).

## Using it from another CMake project

```cmake
find_package(YurbaNative CONFIG REQUIRED PATHS path/to/YurbaNative/build/x64-release NO_DEFAULT_PATH)
add_executable(notes WIN32 main.cpp)
target_link_libraries(notes PRIVATE yurba-native)
yurba_native_add_app(notes UI ui)
```

The config ([`find_package`](https://cmake.org/cmake/help/latest/command/find_package.html)) also defines
`yurba_native_add_app` ([Packing the UI](06-packing.md)) and `yurba_native_add_webgl` ([WebGL](03-api.md#webgl)).
`yurba_native_add_app` copies the CRT DLLs next to the exe. The public headers include YurbaEmbed's, which are C++23:
build the application with `/std:c++23` and `/MD` as well.

With the engine in the DLL only the link line changes:

```cmake
target_link_libraries(notes PRIVATE yurba-native-client)
target_link_options(notes PRIVATE /STACK:8388608)
yurba_native_add_app(notes UI ui)
```

The pages stay in the exe. Ship next to it, from `dist\<preset>`:

- `yurba-native.dll`;
- `yurba-native.snapshot.bin`, in the folder of the DLL: the first start is faster with it;
- the CRT DLLs, and `libEGL.dll` and `libGLESv2.dll` for WebGL, which `yurba_native_add_app` copies.

The application's own thread runs V8, so the exe keeps the 8 MB stack. `SNAPSHOT` of `yurba_native_add_app` is for
applications with the engine linked in.

## The SDK

`tools/pack-sdk.ps1 [-Preset x64-release]` packs an x64 preset's build into
`dist\sdk\YurbaNative-sdk-<date>-api<C API version>.zip` (about 230 MB, most of it V8). An application built against
it needs no engine sources:

| Folder | What |
| --- | --- |
| `include` | `yurba/native/native.h`, `yurba/native/client.h`, `yurba/native/types.h` (included by both), `yurba/native/c.h`, `yurba/native/native.d.ts` and the YurbaEmbed headers `yurba/native/native.h` includes |
| `lib\x64` | `yurba-native.lib`, every static library of the engine and `v8_monolith.lib`; `yurba-native-client.lib` with `yurba-embed-client.lib` (its JSON); `yurba-native-dll.lib` |
| `bin\x64` | `yurba-pack.exe`, `yurba-native.dll` with its `yurba-native.snapshot.bin`, the CRT DLLs (`vcruntime140*.dll`, `msvcp140*.dll`), `libEGL.dll` and `libGLESv2.dll` |
| `cmake` | `YurbaNativeConfig.cmake` (from `sdk/cmake`), `YurbaNativeApp.cmake`, `YurbaNativeLibs.cmake`, and `YurbaSnapshot.cmake` with `WriteSnapshot.cmake` from YurbaHTML-JS |
| `samples` | the Notes sample, built both ways, with `sdk/samples/CMakeLists.txt` |

The engine's libraries and their order are read from the link line of `yurba-native-notes` in `build.ninja` and
written into `YurbaNativeLibs.cmake`, so a new library of the engine comes into the SDK by itself. The imported
`yurba-native` target brings them, the Windows libraries, the folder V8 is linked from (by name), `/STACK:8388608` and
`/ignore:4099` (the libraries ship without their `.pdb`). `yurba-native-client` brings
`yurba-embed-client.lib` and the stack option, `yurba-native-c` is the imported `yurba-native.dll` for C, and
`yurba_native_copy_runtime(<target>)` copies the DLLs and the snapshot of `bin\x64` next to the exe of either.
The SDK sets `YURBA_ANGLE_DIR` to `bin\x64` unless the project sets it, and `yurba_native_add_app` copies the CRT DLLs
from `bin\x64` next to the exe. `sdk/README.md` is the SDK's own readme.

Next: [API](03-api.md).
