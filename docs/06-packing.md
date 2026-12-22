# Packing the UI

An application's pages travel inside its exe, as an
[RCDATA](https://learn.microsoft.com/en-us/windows/win32/menurc/rcdata-resource) resource named `YURBA_NATIVE_UI`.
Where the app looks for its pages, and in which order: [Serving pages](04-architecture.md#serving-pages).

## With CMake

```cmake
add_executable(notes WIN32 main.cpp)
target_link_libraries(notes PRIVATE yurba-native)
yurba_native_add_app(notes UI ui)            # NO_WEBGL to skip the ANGLE DLLs
```

`yurba_native_add_app(<target> UI <folder> [NO_WEBGL] [SNAPSHOT])` packs the folder with `yurba-pack` into `<target>_ui.ynpk`
whenever a file in it changes, embeds it as the `YURBA_NATIVE_UI` resource, and copies the CRT DLLs and
`libEGL.dll`/`libGLESv2.dll` next to the exe ([WebGL](03-api.md#webgl)).

`SNAPSHOT` also makes `<target>.snapshot.bin` next to the exe after each link, about 5 MB to ship with it: the engine's
start state, which the first start otherwise makes itself ([the snapshot file](https://github.com/Yurba-Studio/yurba-html-js/blob/main/docs/02-building.md#the-snapshot-file)).
The build runs the exe for it, and `app` answers before it opens anything, so the `app` comes first in `main`.

## Without CMake

```
yurba-pack ui out.ynpk            # pack a folder
yurba-pack ui --exe app.exe       # put it into a finished exe
yurba-pack --list app.exe         # list what an exe (or a .ynpk file) contains
```

The exe must not be running while `--exe` writes into it. Files and folders whose names start with a dot, and hidden
ones, are left out. Files that are compressed already (images, fonts, audio, video, archives) are stored as they are;
the rest is deflated when it is over 64 bytes and gets smaller.

## The `.ynpk` format

Little endian: `"YNPK"`, a `u32` version (1), a `u32` entry count, the entries, then the data. An entry is a `u32` path
length, the UTF-8 path with `/`, `u32` flags (1 = deflated), and `u64` offset into the data, stored size and size.

Next: [Development mode](07-development-mode.md).
