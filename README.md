# YurbaNative

Windows desktop applications in HTML, CSS and JavaScript on the Yurba engine: one exe, one process, C++ functions
called from the pages

[Documentation](docs/index.md) ⋅ [Getting started](docs/01-start.md) ⋅ [Building](docs/02-building.md) ⋅ [API](docs/03-api.md)

```cpp
#include <yurba/native/native.h>
namespace native = yurba::native;

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    native::app app({.name = "Notes"});
    app.expose("math.add", [](const native::json& a) { return a[0].number() + a[1].number(); });
    app.open({.title = "Notes", .frame = false, .background = native::backdrop::mica});   // ui/index.html
    return app.run();
}
```

## What it has

- **One exe**: the pages are packed into the exe as a resource (`yurba_native_add_app` in CMake, or `yurba-pack`) and
  served from `https://app.localhost/`, a secure context; one process, the engine (YurbaHTML layout, V8, Direct2D)
  linked in. The "Notes" sample is about 40 MB with V8 and its pages.
- **Native functions**: C++ functions exposed as `yurba.native.<module>.<function>()`, returning promises; answered at
  once or later from any thread, thrown exceptions reject the promise, bytes arrive as `Uint8Array`. Only the app's
  own origin and listed trusted origins may call them.
- **Windows**: Win32 windows from YurbaDisplay; frameless with the title bar in CSS (`app-region: drag`), Windows'
  minimize, maximize and close buttons over the page and resizable edges, Mica, acrylic or transparent backdrops,
  shown after the first frame is drawn, per-monitor DPI.
- **Built-in modules**: files, dialogs, the clipboard, the shell, a settings store, the tray, window and popup menus,
  application hot keys, toast notifications with a tray balloon fallback, printing and PDFs.
- **Windows integration**: file inputs through the Windows file dialog, drag and drop from Explorer, UI Automation
  for screen readers, single instance with the arguments handed to the running copy, crash reports on disk.
- **Development mode**: `--dev --ui <folder>` reads the pages from a folder and reloads on save; F12 opens the
  developer tools; `--remote-debugging-port` lets tests drive the windows.
- **WebGL** through ANGLE's `libEGL.dll` and `libGLESv2.dll` next to the exe.
- **C API**: `yurba/native/c.h` and `yurba-native.dll`, for bindings in other languages.

A C++ application links the static library `yurba-native` (it brings the engine and the Windows libraries), or the
small `yurba-native-client` with the same classes over `yurba-native.dll`; other languages load the DLL through its C
API. The SDK zip has all of them built, with `yurba-pack`, the CRT DLLs and a CMake config.

## Build and test

```
cmake --preset x64-release
cmake --build --preset x64-release
dist\x64-release\native_test.exe
dist\x64-release\native_client_test.exe
```
