# Getting started

## A whole application

A frameless Mica window whose page draws the title bar, calls a C++ function, writes a file, opens a file dialog
and follows the window's state. The library draws the minimize, maximize and close buttons over the page. A second
launch hands its arguments to the running copy.

```cpp
// main.cpp
#include <yurba/native/native.h>
namespace native = yurba::native;

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    native::app app({.name = "Notes", .single_instance = true});
    if(!app.primary()) return 0;          // a second copy handed its arguments to the first and exits

    // yurba.native.math.add(2, 3) -> 5
    app.expose("math.add", [](const native::json& a) { return a[0].number() + a[1].number(); });

    native::window_options w;
    w.title = "Notes";
    w.frame = false;                      // the page draws the title bar; w.controls = false: and its buttons
    w.background = native::backdrop::mica;
    app.open(w);                          // ui/index.html
    return app.run();
}
```

```cmake
# CMakeLists.txt
add_executable(notes WIN32 main.cpp)
target_link_libraries(notes PRIVATE yurba-native)
yurba_native_add_app(notes UI ui)          # the ui folder is packed into the exe on every build
```

```html
<!-- ui/index.html -->
<!doctype html>
<title>Notes</title>
<style>
  html { background: transparent; }
  /* what the window's buttons leave of the title bar */
  header { app-region: drag; width: env(titlebar-area-width, 100%); height: env(titlebar-area-height, 32px); }
</style>
<header>Notes</header>
<script type="module" src="app.js"></script>
```

```js
// ui/app.js
const n = yurba.native;
const sum = await n.math.add(2, 3);
await n.fs.writeText('notes/today.md', '# Today');        // relative path: the app's data folder
const path = await n.dialog.open({ filters: [{ name: 'Text', extensions: ['md', 'txt'] }] });
yurba.on('window:state', (s) => document.body.classList.toggle('maximized', s.maximized));
```

The result is one `notes.exe` with its pages inside.

## The main pieces

- `native::app` starts the engine, owns the windows and runs the message loop; `app.expose(name, fn)` makes a C++
  function callable from pages as `yurba.native.<name>()`, which returns a promise.
- `app.open(window_options)` opens a window with one page, loaded from `https://app.localhost/`.
- `app-region: drag` in CSS marks the title bar of a frameless window; controls inside it stay clickable.
- `yurba.native.fs`, `dialog`, `window` and the other [built-in modules](03-api.md#built-in-modules) come with every
  page; `yurba.on(type, fn)` receives [events](03-api.md#events).
- `yurba_native_add_app` packs the `ui` folder into the exe ([Packing the UI](06-packing.md));
  `notes.exe --dev --ui ui` reads it from the folder instead and reloads on save
  ([Development mode](07-development-mode.md)).

Next: [Building](02-building.md), then the [API](03-api.md).
