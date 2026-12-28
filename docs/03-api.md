# API

The C++ API is in `namespace yurba::native`. `json`, `reply` and `error` are aliases of YurbaEmbed's bridge types.
Everything runs on the thread that created the app, except `reply`, `app::post` and `app::emit`, which work from any
thread.

| Header | What it has |
| --- | --- |
| `include/yurba/native/native.h` | C++: `app`, `app_options`, `window`, `window_options`, `context`, `json`, `reply`, `error` |
| `include/yurba/native/client.h` | the same C++ interface over `yurba-native.dll` ([the client library](#the-client-library)) |
| `include/yurba/native/types.h` | what both headers share: `app_options`, `window_options`, `json`, `error` |
| `include/yurba/native/c.h` | [The C API](#c-api), for `yurba-native.dll` and bindings in other languages |
| `include/yurba/native/native.d.ts` | TypeScript types of `yurba.native` and `yurba.on` for pages: copy it into the UI project |

## `app`

`native::app` is the application: it starts the engine, owns the windows and runs the message loop. Create one, on the
thread that will run it.

`app_options`:

| Field | Default | Meaning |
| --- | --- | --- |
| `name` | `"YurbaNative app"` | Display name. |
| `id` | `name` | Data folder name (`%APPDATA%\<id>`, `%LOCALAPPDATA%\<id>`) and single-instance key. |
| `single_instance` | `false` | A second copy hands its command line to the first (`app:second-instance`) and gets `primary() == false`. |
| `quit_on_last_window_closed` | `true` | `run()` returns when the last window closes. |
| `jit` | `true` | `false`: V8 without the JIT. |
| `network` | `true` | `false`: pages get only the app's files. |
| `builtins` | `true` | `false`: only functions from `expose`. |
| `ui_dir` | empty | The pages' folder; also `--ui <folder>` or `YURBA_NATIVE_UI` ([Serving pages](04-architecture.md#serving-pages)). |
| `dev` | `false` | [Development mode](07-development-mode.md); also `--dev` or `YURBA_NATIVE_DEV=1`. |
| `devtools` | `true` | `false`: no developer tools and no remote debugging. |
| `trusted_origins` | empty | Other origins whose pages may call native functions (a dev server). |
| `toasts` | `true` | Toast notifications (writes a Start menu shortcut); `false`: tray balloons. |
| `aumid` | `"Yurba." + id` | The [AppUserModelID](https://learn.microsoft.com/en-us/windows/win32/shell/appids). |
| `crash_reports`, `crash_dir` | `true`, `%LOCALAPPDATA%\<id>\Crashes` | [Crash reports](04-architecture.md#crash-reports). |

| Member | What it does |
| --- | --- |
| `app(options)`, `ok()`, `primary()`, `options()` | `ok()` is false if the engine couldn't start or another copy runs. |
| `args()` | The command line in UTF-8, without the exe and the options the app takes itself (`--dev`, `--ui`, `--remote-debugging-port`). |
| `data_dir()`, `crash_dir()` | The folders. |
| `previous_crash_report()` | The report of a run that crashed since the last start, once. |
| `open(window_options)`, `find(id)`, `windows()` | Open a window, find one by id, all of them. |
| `expose(name, fn)`, `unexpose(name)` | [Native functions](#native-functions); `"fs.*"` removes a whole module. |
| `emit(type, data)` | An event to every page; from any thread. From another thread it is posted, so a `reply` given right after it may arrive first. |
| `post(fn)` | Runs code on the app's thread, after the current handler or event; from any thread. |
| `set_accelerators(list)`, `clear_accelerators()` | Application [hot keys](#menus-and-hot-keys): `[{key: "Ctrl+Shift+K", id}]`. |
| `run()`, `quit(code)` | The message loop; `run()` returns the code of `quit()`, and 0 at once when `!primary()`. |
| `on_second_instance(args, cwd)` | With `single_instance`: called after the first visible window is brought to the front. |
| `app::current()` | The running app. |

## `window`

`app::open(window_options)` creates a window with one page and returns a `native::window&`. Pages open windows with
`yurba.native.app.openWindow(options)`, with the same options in camelCase.

`window_options`:

| Field | Default | Meaning |
| --- | --- | --- |
| `title` | empty | Empty: the page's `<title>`. |
| `url` | `"index.html"` | Relative to `https://app.localhost/`, or a full URL. |
| `width`, `height`, `min_width`, `min_height` | 1024, 720, 200, 120 | CSS pixels, scaled to the monitor's DPI. |
| `x`, `y` | `INT32_MIN` | Screen pixels; `INT32_MIN`: centred on the cursor's monitor. |
| `frame` | `true` | `false`: the page draws the title bar (`app-region: drag`). |
| `controls` | shown | The [buttons](#buttons-of-a-frameless-window) of a `frame = false` window; `false`: the page draws its own. |
| `background` | `backdrop::none` | `mica`, `acrylic` (Windows 11), `transparent` (frameless only). |
| `title_theme` | `theme::system` | A `light` or `dark` caption. |
| `resizable`, `maximized`, `always_on_top`, `taskbar` | `true`, `false`, `false`, `true` | |
| `show` | `true` | Shown once the first page is drawn. |

| Member | What it does |
| --- | --- |
| `id()`, `hwnd()` | The window's id in the app, its HWND. |
| `load(url)`, `reload()`, `url()` | Navigation. |
| `send(type, data)` | Reaches the page's `yurba.on(type, fn)`. |
| `eval(script)` | Runs a script in the page. |
| `set_title`, `title`, `show`, `hide`, `visible`, `focus` | |
| `minimize`, `maximize`, `restore`, `maximized`, `minimized`, `set_fullscreen`, `fullscreen`, `set_always_on_top` | |
| `set_size(w, h)`, `center()` | `set_size` takes the client area in CSS pixels. |
| `set_controls(window_controls)` | The [buttons](#buttons-of-a-frameless-window) of a `frame = false` window. |
| `print`, `print_dialog`, `print_to_pdf`, `print_page_count` | [Printing](#printing); each blocks for as long as the printer driver takes. |
| `open_devtools(show)`, `close_devtools()`, `devtools_open()` | `open_devtools` returns the developer tools' window, null when `app_options::devtools` is off. |
| `set_menu(items)`, `clear_menu()` | The window's [menu bar](#menus-and-hot-keys). |
| `close()` | Closes the window; ignores `preventClose` and is safe inside a handler. |

| Callback | When |
| --- | --- |
| `on_close` | The user closes the window: return `false` to keep it. Not called for `close()`. |
| `on_closed` | The window is gone. |
| `on_message` | `yurba.send(type, data)` from a page of a trusted origin. |
| `on_navigate` | A URL outside the app: return `true` to let the window go there, `false` to refuse. Without it http, https, mailto and tel links open in the default program and the window stays. |
| `on_console` | Console output: level 0 log, 1 info, 2 warn, 3 error, 4 debug. |
| `on_choose_files` | A file input: return `true` and call `done` later on the app's thread (empty: cancelled), or `false` to show the open dialog. |

### Buttons of a frameless window

A `frame = false` window has minimize, maximize (restore while maximized) and close buttons at the top right, over
the page. They look and act like those of other Windows windows: size, icons, hover and pressed colours, the grey
of an inactive window, high contrast, the snap layouts of Windows 11. The close button goes through `on_close` and
`preventClose`. A window with `resizable = false` has no maximize button, one with `taskbar = false` no minimize
button, a full-screen window none at all.

`window_options::controls`, `set_controls` and `yurba.native.window.setControls` take `false`, `true` or:

| `window_controls` | In pages, C and .NET JSON | Default | Meaning |
| --- | --- | --- | --- |
| `visible` | `visible` | `true` | `false`: the page draws its own buttons. |
| `height` | `height` | 0 | CSS pixels; 0: a Windows title bar's (31 at 100 %). |
| `color` | `color` | empty | Behind the buttons, `#RGB`, `#RRGGBB` or `#RRGGBBAA`; empty: the page shows through. |
| `symbol_color` | `symbolColor` | empty | The icons, in the same form; empty: black or white, by `title_theme`. |

```cpp
w.controls = false;                    // none
w.controls.height = 52;                // as tall as the page's title bar
w.controls.symbol_color = "#e8e8e8";
```

```js
yurba.native.window.setControls({ height: 52 });   // what is left out stays as it is
```

The page lays out its title bar with the [Window Controls
Overlay](https://developer.mozilla.org/en-US/docs/Web/API/Window_Controls_Overlay_API) API: `env(titlebar-area-x)`,
`-y`, `-width` and `-height` are the part the buttons leave free, and `navigator.windowControlsOverlay` has
`visible`, `getTitlebarAreaRect()` and the `geometrychange` event. Without buttons `env()` takes its fallback.

Windows opened without `controls` by a page (`app.openWindow`) or through the C API follow
`app_options::window_controls`: `true` in C++, `false` for a C program that doesn't set `"window_controls"`, so a
program made before these buttons keeps its own when it gets a newer DLL.

## Native functions

`app::expose(name, handler)` makes a C++ function available to pages as `yurba.native.<name>(...)`, which returns a
promise:

```cpp
app.expose("math.add", [](const native::json& a) { return a[0].number() + a[1].number(); });
```

```js
const sum = await yurba.native.math.add(2, 3);   // 5
```

Handlers take `(const json& args)`, `(const json& args, context&)` or nothing, and return a `json` or anything it is
built from (numbers, strings, `bool`, `std::vector<std::string>`), or `void` (the page gets `undefined`). A thrown
exception rejects the page's promise with its text. `json::bytes(...)` is a `Uint8Array` in the page.
`app::unexpose(name)` removes a function; `"fs.*"` removes a whole module, built-in ones included.

Long work leaves the window's thread and answers later:

```cpp
app.expose("image.resize", [](const native::json& a, native::context& ctx) {
    native::reply r = ctx.defer();                 // the answer comes later
    std::thread([r, path = a[0].str()] {
        try { r.resolve(resize(path)); } catch(const std::exception& e) { r.reject(e.what()); }
    }).detach();
});
```

A `reply` can be copied and called from any thread, once. If it is never answered, the promise is rejected. Once a call
is deferred, the handler's return value is ignored.

| `context` member | What it is |
| --- | --- |
| `win` | The calling window. |
| `page_url` | The calling page or frame. |
| `defer()`, `deferred()` | Answer later through a `reply`. |
| `no_result()`, `has_result()` | The page gets `undefined`. |

The same functions work in a plain YurbaEmbed view, because the bridge is YurbaEmbed's. Calls are accepted only from
trusted origins ([The bridge](04-architecture.md#the-bridge)).

## Built-in modules

Every page of the app gets these modules under `yurba.native`. `app_options::builtins = false` removes them all,
`app::unexpose("fs.*")` removes one.

| Module | Functions |
| --- | --- |
| `app` | `info()` (name, id, version from the exe's resources, arguments, `dev`, `paths`, `crashReport`), `quit(code)`, `openWindow(options)` → id, `emit(type, data)`, `setAccelerators([{key, id}])`, `clearAccelerators()` |
| `window` | `openDevTools()`, `closeDevTools()`, `minimize`, `maximize`, `restore`, `toggleMaximize`, `isMaximized`, `isMinimized`, `setFullscreen`, `isFullscreen`, `setAlwaysOnTop`, `setSize(w, h)`, `setControls(controls)`, `center`, `setTitle`, `show`, `hide`, `focus`, `close`, `preventClose(on)`, `id` |
| `fs` | `readText`, `readBytes`, `writeText`, `writeBytes`, `appendText`, `exists`, `stat`, `list`, `mkdir`, `remove(path, {recursive, trash, force})`, `rename(from, to, {overwrite})`, `copy(from, to, {overwrite})` |
| `dialog` | `open({title, filters, multiple, folder, defaultPath, buttonLabel})`, `save(...)`, `message({message, detail, title, type, buttons, defaultButton})` → button index, `confirm(text, title)` → boolean |
| `clipboard` | `readText`, `writeText` |
| `shell` | `openExternal(url)` (http, https, mailto, tel), `openPath(path)`, `showInFolder(path)` |
| `store` | `get(key, default)`, `set(key, value)`, `remove`, `all`, `clear`: small settings in `store.json` |
| `tray` | `set({tooltip, menu})`, `remove()` |
| `menu` | `popup(items)` → chosen id or null, `setWindowMenu(items)`, `removeWindowMenu()` |
| `notification` | `show({title, body, actions, silent, tag})` ([Notifications](#notifications)) |
| `print` | `show(options)`, `silent(options)`, `toPdf(path, options)`, `pageCount(options)`, `printers()` ([Printing](#printing)) |

The `window` functions act on the calling window. `window.preventClose(true)` makes the close button and Alt+F4 send
`window:close-requested` instead; `window.close()` still closes.

`fs` paths are absolute or relative to the data folder `%APPDATA%\<id>`; `/` works as a separator. `writeText` and
`writeBytes` create missing folders and write atomically through a temporary file. `readText` drops a UTF-8 byte order
mark. `remove(path, {trash: true})` moves to the Recycle Bin; `force` gives no error for a missing path. `rename` and
`copy` replace an existing file only with `{overwrite: true}`. `stat` and `list` give `size`, `mtime` and `ctime`
(milliseconds), `dir`, `file`, `hidden` and `readonly`; `list` adds `name`.

`dialog.open` and `dialog.save` answer null when cancelled; `dialog.message` answers -1 when the dialog is closed.
`store.set(key, null)` removes the key. `app.info().paths` holds `data`, `exe`, `ui` (when pages come from a folder),
`documents`, `downloads`, `desktop`, `pictures`, `music`, `videos`, `home`, `temp` and `crashes`.

## Printing

Pages print through the `print` module, C++ through the window's print methods; `window.print()` in a page opens the
same dialog as `print.show()`.

| Page | C++ | What it does |
| --- | --- | --- |
| `print.show(options)` | `window::print_dialog(o)` | The print dialog. |
| `print.silent(options)` | `window::print(o)` | Prints without a dialog. |
| `print.toPdf(path, options)` | `window::print_to_pdf(path, o)` | A PDF file; answers when the file is complete. |
| `print.pageCount(options)` | `window::print_page_count(o)` | The number of pages. |
| `print.printers()` | | `{printers, default, pdf}`: the printers, the default one and the PDF printer. |

Options: `paper: [width, height]` in mm (default: the printer's paper), `margins` as a number or `[l, t, r, b]`,
`zoom`, `backgrounds`, `headers`, `color`, `pages: [[1, 3], 7]`, `title`, `printer`.

PDFs are written by the Windows print service, so the folder must be writable by it (Documents and `%TEMP%` are, the
app's `%APPDATA%` folder is not). A relative `toPdf` path is in the data folder, like the `fs` paths, so give an
absolute one.

## Menus and hot keys

```js
const n = yurba.native;
await n.menu.setWindowMenu([
  { label: 'File', submenu: [
    { id: 'new', label: 'New', accelerator: 'Ctrl+N' },
    '-',
    { id: 'quit', label: 'Exit' },
  ]},
]);
yurba.on('menu:click', ({ id }) => { if (id === 'quit') n.app.quit(); });
await n.app.setAccelerators([{ key: 'Ctrl+Shift+K', id: 'palette' }]);
yurba.on('app:accelerator', ({ id }) => open(id));
```

Items are `{id, label, accelerator?, checked?, enabled?, submenu?}` or `"-"` for a separator; an item without an `id`
is known by its label. A window menu is a Win32 menu bar, so only framed windows have one; hot keys work in both. Keys
are written `Ctrl+S`, `Ctrl+Shift+P`, `F5`, `Alt+Enter`
([accelerators](https://learn.microsoft.com/en-us/windows/win32/menurc/keyboard-accelerators) have no Win key). An
application hot key is taken before the page, so no `keydown` fires for it. A window menu item's accelerator sends
`menu:click` to that window, an application hot key sends `app:accelerator` to every window.

`menu.popup(items)` shows a menu at the cursor and answers with the chosen id, or null. The tray takes a menu too:
`tray.set({tooltip, menu})`, answered with `tray:menu`. In C++ the same are `window::set_menu`, `window::clear_menu`,
`app::set_accelerators` and `app::clear_accelerators`.

## Notifications

```js
await yurba.native.notification.show({ title: 'Saved', body: 'notes/today.md', actions: ['Open'] });
yurba.on('notification:click', ({ action }) => { if (action === 'Open') showNote(); });
```

`show` takes `{title, body, actions, silent, tag}` or just the body text; the title defaults to the app's name. An
action is a label or `{id, label}`.

Windows shows toasts only for programs it knows by AppUserModelID, so when the app starts it writes its shortcut to the
Start menu (`%APPDATA%\Microsoft\Windows\Start Menu\Programs\<name>.lnk`) if it isn't there yet. `toasts = false` turns
this off; `aumid` sets the ID. Without toasts (turned off, no shortcut, Windows 8) a tray balloon is shown.

## Events

Pages listen with `yurba.on(type, fn)` and stop with `yurba.off(type, fn)`. Besides the events below, a page gets
whatever C++ sends with `app::emit` (every window) or `window::send` (one window), and `yurba.native.app.emit` from
another page. The other way, `yurba.send(type, data)` in a page reaches `window::on_message`.

| Event | Data |
| --- | --- |
| `window:state` | `{state, maximized, minimized, fullscreen}`; `state` is `normal`, `maximized`, `minimized` or `fullscreen` |
| `window:close-requested` | After `preventClose(true)`. |
| `window:files-dropped` | `{paths, x, y}`: files from Explorer no element accepted; `x`, `y` in CSS pixels |
| `tray:click`, `tray:double-click`, `tray:right-click`, `tray:menu` | `{id}` for the menu; `tray:right-click` comes only without a menu |
| `menu:click` | `{id}`: a window menu item or its hot key |
| `app:accelerator` | `{id}` |
| `notification:click` | `{action}`; empty: the notification itself was clicked |
| `notification:close` | `{reason}` |
| `app:second-instance` | `{args, cwd}` |

## WebGL

`canvas.getContext('webgl')` works when `libEGL.dll` and `libGLESv2.dll`
([ANGLE](https://chromium.googlesource.com/angle/angle), about 6 MB) are next to the exe; the engine loads them on
first use, and without them `getContext` returns `null`. Ship both files, and ANGLE's licence, with the app.

`yurba_native_add_app` copies them unless `NO_WEBGL` is given; without `yurba_native_add_app` call
`yurba_native_add_webgl(<target>)`. CMake looks for them in `YURBA_ANGLE_DIR`, then in `deps\angle` next to the
projects (downloaded when missing), then in the output folder; an application that only loads the config through
`find_package` searches `YURBA_ANGLE_DIR` alone. When none has them, the configure step says so and the app builds
without WebGL. Building ANGLE: [V8 and ANGLE](https://github.com/Yurba-Studio/yurba-html-js/blob/main/docs/06-v8-and-angle.md#building-angle).

## C API

`include/yurba/native/c.h` with `yurba-native.dll` (x64) is for C, C#, Rust, Go, Python and other languages:

```c
yn_app* app = yn_app_create("{\"name\":\"Notes\",\"window_controls\":true}");
yn_expose(app, "math.add", on_add, NULL);      /* answer: yn_call_resolve(call, "5") */
yn_window_open(app, "{\"frame\":false,\"backdrop\":\"mica\"}");
return yn_app_run(app);
```

| Function | What it does |
| --- | --- |
| `yn_api_version` | Compare with `YN_API_VERSION` (1), the version a binding was written for. |
| `yn_app_create`, `yn_app_destroy` | NULL if the engine couldn't start. |
| `yn_app_primary` | 0 in a second copy of a single-instance app, which should exit. |
| `yn_app_run`, `yn_app_quit` | The message loop. |
| `yn_app_post` | Code on the app's thread. |
| `yn_app_emit` | An event to every page; from any thread. |
| `yn_app_data_dir`, `yn_app_crash_dir`, `yn_app_previous_crash_report`, `yn_app_args` | The folders, the report of a crashed run, the command line (a JSON array); valid until the app is destroyed. |
| `yn_app_windows` | The ids of the open windows, those of pages included. |
| `yn_app_set_accelerators` | Application hot keys: `[{"key", "id"}]`; NULL removes them. |
| `yn_on_second_instance` | Another copy of a single-instance app was started: `(args_json, cwd, user)`. |
| `yn_expose` | A function for pages; a NULL handler removes it, `"fs.*"` removes a module. |
| `yn_call_resolve`, `yn_call_reject` | Answer a call; `result_json` NULL: `undefined`. |
| `yn_call_window`, `yn_call_page_url` | The calling window's id, the calling page or frame. |
| `yn_window_open` | The window's id, 0 on failure. |
| `yn_window_load`, `yn_window_send`, `yn_window_eval`, `yn_window_close`, `yn_window_hwnd` | A window by its id. |
| `yn_window_reload`, `yn_window_url`, `yn_window_title`, `yn_window_set_title` | A returned string is valid until the next call of `yn_window_url` or `yn_window_title`. |
| `yn_window_show`, `_hide`, `_visible`, `_focus`, `_minimize`, `_maximize`, `_restore`, `_maximized`, `_minimized`, `_set_fullscreen`, `_fullscreen`, `_set_always_on_top`, `_set_size`, `_center` | As the methods of [`window`](#window). |
| `yn_window_set_controls` | The [buttons](#buttons-of-a-frameless-window) as JSON: `false`, `true` or an object. |
| `yn_window_set_menu` | The menu bar as JSON; NULL removes it. |
| `yn_window_print`, `_print_dialog`, `_print_to_pdf`, `_print_page_count` | [Printing](#printing), with the options of pages as JSON. |
| `yn_window_open_devtools`, `_close_devtools`, `_devtools_open` | The first returns the id of the developer tools' window. |
| `yn_window_on_close`, `_on_closed`, `_on_message`, `_on_console`, `_on_navigate`, `_on_choose_files` | [Callbacks of one window](#callbacks-of-one-window). |
| `yn_choose_files_answer` | The paths for a file input, as a JSON array. |
| `yn_on_message` | `yurba.send(type, data)` from pages: `(window_id, type, data_json, user)`. |

`yn_on_message` hooks the windows open at the time and those opened later with `yn_window_open`; a window a page opens
with `app.openWindow()` doesn't reach it. `yn_window_on_message` works for any window, and replaces `yn_on_message` for
the one it is set on.

New functions do not change `YN_API_VERSION`: a program that loads the DLL itself checks that `GetProcAddress` finds
the ones it calls.

### Callbacks of one window

Each is set with `yn_window_on_...(app, window_id, handler, user)`; a NULL handler removes it.

| Callback | Handler | Answer |
| --- | --- | --- |
| `on_close` | `(window_id, user)` | 0 keeps the window the user is closing. |
| `on_closed` | `(window_id, user)` | The last callback of the window, so `user` can be freed in it; `yn_app_destroy` calls it for the windows still open. |
| `on_message` | `(window_id, type, data_json, user)` | |
| `on_console` | `(window_id, level, text, user)` | |
| `on_navigate` | `(window_id, url, user)` | 1: the window goes to the URL outside the app, 0: it stays, `YN_NAVIGATE_DEFAULT`: as without a handler. |
| `on_choose_files` | `(window_id, request, request_json, user)` | 1: `yn_choose_files_answer(app, request, paths_json)` gives the paths, now or later; 0: the open dialog. |

A C++ exception inside the engine ends the process with a [crash report](04-architecture.md#crash-reports) instead of
leaving the DLL; callbacks must not throw either.

Options are JSON strings. App options use the C++ field names (`name`, `id`, `single_instance`,
`quit_on_last_window_closed`, `jit`, `network`, `builtins`, `ui_dir`, `dev`, `trusted_origins`, `devtools`,
`toasts`, `aumid`, `crash_reports`, `crash_dir`, `window_controls`; the camelCase forms `singleInstance`,
`quitOnLastWindowClosed`, `uiDir`, `trustedOrigins`, `crashReports`, `crashDir`, `windowControls` work too). Window
options use the same camelCase keys as `app.openWindow()` in pages: `title`, `url`, `width`, `height`, `minWidth`,
`minHeight`, `x`, `y` (both or neither), `resizable`, `frame`, `controls`, `backdrop` (`none`, `mica`, `acrylic`,
`transparent`), `theme` (`system`, `light`, `dark`), `show`, `maximized`, `alwaysOnTop`, `taskbar`.

Strings are UTF-8. Everything runs on the app's thread except `yn_call_resolve`, `yn_call_reject`, `yn_app_post` and
`yn_app_emit`, which may be called from any thread. A handler gets each call as a `yn_call*` that must be answered
exactly once; answering frees it. `args_json` is the JSON array of the call's arguments, with binary data as
`{"$bytes": "<base64>"}`.

## The client library

`yurba-native-client` (`yurba/native/client.h`) is the C API wrapped back into the C++ interface of
`yurba/native/native.h`: `app`, `window`, `context`, `reply`, `json` and the rest, with the engine in `yurba-native.dll`.
An application moves to it by changing the header and the library, and by loading the DLL before it creates the `app`:

```cpp
#include <yurba/native/client.h>
namespace native = yurba::native;

if(!native::load_engine(exe_dir + L"\\yurba-native.dll")) return 1;   // a full path
native::app app({.name = "Notes"});
// from here on it is the yurba/native/native.h code
```

`load_engine` refuses a DLL that is missing, of another architecture, of another `yn_api_version()`, or without a
function the library calls; `engine_loaded()` tells whether one is loaded. Without an engine `app::ok()` is false. The
pages are still found in the resources of the exe or in the `ui` folder next to it.

What differs:

- `print_options` and `file_request` are types of `yurba::native` with the fields of the `yurba::embed` ones. The names
  `native::print_options` and `native::file_request` work with both headers.
- An exception that leaves a callback or a function given to `post` can't pass through the DLL: it stops the loop, and
  `run()` throws it again. Handlers given to `expose` reject the promise, as before.
- A `json` crosses the DLL as text, so large results cost a second serialization.
- `args()` is empty when the engine couldn't start.

What the DLL does not give:

- `yurba::embed`: `embed::view`, `embed::call`, `embed::bridge` and the other classes of YurbaEmbed, which
  `yurba/native/native.h` includes. A program that draws views itself uses YurbaEmbed's own client library.
- `app::internal()`, `window::internal()`: the engine's objects.

Next: [Architecture](04-architecture.md).
