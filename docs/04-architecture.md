# Architecture

## The pieces

```mermaid
flowchart LR
    A["app"] --> E["YurbaEmbed (initialised once)"] --> B["embed::bridge (shared by all windows)"] --> N["native functions, built-in modules"]
    A --> W["window"] --> DW["display::window (Win32, WS_EX_NOREDIRECTIONBITMAP)"] --> V["DirectComposition visual"]
    R["embed::view::render"] --> T["view texture"] -->|"CopyResource"| SC["flip-model swap chain"] --> V
```

`native::app` initialises YurbaEmbed once: the JIT, the curl network unless `network = false`, storage in
`%APPDATA%\<id>\WebStorage`, the HTTP cache in `%LOCALAPPDATA%\<id>\Cache`. It owns one `embed::bridge` that all
windows share. Each `native::window` is a Win32 window with one Embed view; the window, the device and the swap chain
come from YurbaDisplay (`display::window`, `display::d3d11::device`, `display::d3d11::surface`), and YurbaNative adds
the view, input, menus, UI Automation and drag and drop through `display::window_events`.

## Source layout

| File | What |
| --- | --- |
| `include/yurba/native/native.h` | The C++ API |
| `include/yurba/native/client.h` | The C++ API over `yurba-native.dll` (`yurba-native-client`) |
| `include/yurba/native/types.h` | The options and the handler wrapper both C++ headers use |
| `include/yurba/native/c.h` | The C API |
| `include/yurba/native/native.d.ts` | TypeScript types for pages |
| `src/native_impl.h` | What `app`, `window` and the modules share |
| `src/app.cpp` | The application: Embed initialisation, the message loop, single instance, serving pages, trusted origins, `--dev` |
| `src/window.cpp` | A window: the view's output, input, `app-region`, frameless borders, menus, DPI |
| `src/controls.*` | The minimize, maximize and close buttons of frameless windows |
| `src/modules.cpp` | The built-in modules |
| `src/dialogs.cpp`, `src/menus.cpp`, `src/tray.cpp` | File dialogs and the message box, menus, the tray icon |
| `src/pack.*`, `tools/yurba-pack.cpp` | The `.ynpk` format and the packing tool |
| `src/uia*` | UI Automation providers built on Embed's accessibility tree |
| `src/drop.cpp` | [`IDropTarget`](https://learn.microsoft.com/en-us/windows/win32/api/oleidl/nn-oleidl-idroptarget): files dragged from Explorer |
| `src/toast.*` | Toast notifications (C++/WinRT), the tray balloon fallback |
| `src/crash.*` | Crash reports |
| `src/util.*` | Paths, UTF-8/UTF-16, accelerator parsing |
| `src/c_api.cpp` | The C API |
| `src/client.cpp` | `yurba-native-client`: loads the DLL and wraps the C API |
| `cmake/YurbaNativeApp.cmake` | `yurba_native_add_app` and `yurba_native_add_webgl` |
| `sdk/`, `tools/pack-sdk.ps1` | The SDK's config, sample project and readme, and the script that packs it |
| `samples/notes/` | The "Notes" sample |
| `tests/` | `native_test`, `native_client_test` and their pages |

## The window's output

The view renders into a texture, which is copied into a composition swap chain. The texture and the swap chain are
made on the engine's own Direct3D device (`embed::d3d_device`), so the view draws straight into the texture and the
process holds one GPU driver's state; the copy and `Present` run under `embed::device_lock`, because the engine's
Direct2D uses the same immediate context. If the engine loses its device, the windows move to the new one. When every
window of the app is minimized or hidden, `embed::trim_gpu()` returns the driver memory it can.

Because the window has no redirection bitmap
([`WS_EX_NOREDIRECTIONBITMAP`](https://learn.microsoft.com/en-us/windows/win32/winmsg/extended-window-styles)), DWM
can show Mica, acrylic and real transparency behind the page. A window is shown only when its first frame is drawn
(or after 3 seconds), so there is no white flash.

## Frameless windows

Frameless windows have no [`WS_SYSMENU`](https://learn.microsoft.com/en-us/windows/win32/winmsg/window-styles)
(otherwise DWM draws ghost caption buttons through a Mica or transparent title bar) and answer
[`WM_NCHITTEST`](https://learn.microsoft.com/en-us/windows/win32/inputdev/wm-nchittest) themselves:
`embed::view::drag_region` decides where `app-region: drag` is. The resize edges are outside the page on the left, the
right and the bottom, and its first rows at the top. Controls, links and fields inside a drag region stay clickable.

The library's buttons are drawn into the swap chain's buffer after the page's texture is copied there, so the
texture keeps only the page. Their icons are glyphs of Segoe Fluent Icons (Segoe MDL2 Assets on Windows 10),
minimize a line on whole pixels; sizes and colours are those of the Windows 11 theme. `WM_NCHITTEST` answers
`HTMINBUTTON`, `HTMAXBUTTON` and `HTCLOSE` over them, which gives the snap layouts, and the `WM_NC...` mouse
messages of the buttons stop there, because `DefWindowProc` draws buttons of its own. The first 4 CSS pixels at
the top still resize the window. For UI Automation they follow the document among the window's children, with the names of
the Windows system menu.

## The message loop

`app::run()` doesn't spin. Each turn it updates every window's view (`update()`, render if changed), then sleeps in
[`MsgWaitForMultipleObjectsEx`](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-msgwaitformultipleobjectsex)
for the shortest `view::idle_ms()` of the windows, at most 250 ms. `view_client::on_wake` (network data, a loaded page,
a deferred reply from another thread) posts a message to a hidden host window, which ends the wait. An idle page costs
well under 1% of a core; animations run in step with the monitor's refresh, drawing only changed areas.

Handlers run inside `view::update()`. Actions that could re-enter it (closing a window, resizing, dialogs, menus) are
posted and run after the update; an `in_tick` guard stops nested updates. Dialogs and menus run their own modal loops;
while one is open, a timer keeps the windows updating.

## Serving pages

Pages load from `https://app.localhost/`, which is a secure context, so `fetch`, `localStorage`, IndexedDB, ES modules
and `crypto.subtle` behave as on a normal site. The files come from, in order:

1. `app_options::ui_dir`, the `--ui <folder>` argument or `YURBA_NATIVE_UI`;
2. the `YURBA_NATIVE_UI` [RCDATA](https://learn.microsoft.com/en-us/windows/win32/menurc/rcdata-resource) resource in
   the exe (a `.ynpk` package, [Packing the UI](06-packing.md));
3. a `ui` folder next to the exe.

Without any of them, pages show 404 and `--dev` logs a warning.

A missing path whose last segment has no dot (`/settings/profile`) serves `index.html`, for single-page app routers.
A path with `..`, `\` or `:` gets a 400 page, so `..` can't leave the folder. Links to other sites open in the default
program (http, https, mailto and tel; other schemes are refused) and the window stays (`window::on_navigate` changes
that).

## The bridge

`yurba.native.<name>(...)` in a page becomes a `"yurba.native"` request through Embed's bridge; `app::expose(name,
handler)` registers a function. YurbaNative adds the calling window to each call (`context::win`,
`context::page_url`) and the built-in modules.

Calls are accepted only from trusted origins: the app's own `https://app.localhost` and `app_options::trusted_origins`.
Other sites in a window or a frame get a rejection, and their `yurba.send` messages don't reach `on_message`. The
developer tools page is not an app page and can't call native functions.

Built-in functions that show a dialog or a menu, or change the window, answer later: they run after the current update,
outside `view::update()`.

## Files from the system

`<input type=file>` and `showPicker()` open the Windows file dialog over the window (`accept`, `multiple`,
`webkitdirectory`); bytes are read from disk only when the page reads them. `window::on_choose_files` replaces the
dialog.

Dragging from Explorer: [`RegisterDragDrop`](https://learn.microsoft.com/en-us/windows/win32/api/ole2/nf-ole2-registerdragdrop)
after [`OleInitialize`](https://learn.microsoft.com/en-us/windows/win32/api/ole2/nf-ole2-oleinitialize) gives the page
standard drag events (only the types while dragging, files and text on drop; the cursor follows whether the page
cancels `dragover`). Files no element took arrive as the `window:files-dropped` event.

OLE needs a single-threaded COM apartment: the app initialises one on its thread, so create the app on a thread that
hasn't joined the multithreaded apartment.

## Accessibility

`src/uia.cpp` exposes each window to screen readers (Narrator, NVDA, JAWS) and automation clients through
[UI Automation](https://learn.microsoft.com/en-us/windows/win32/winauto/entry-uiauto-win32), built on YurbaEmbed's
accessibility tree. The provider is created on the first
[`WM_GETOBJECT`](https://learn.microsoft.com/en-us/windows/win32/winauto/wm-getobject), uses COM threading (calls
arrive on the app's STA) and looks nodes up in a snapshot rebuilt when the tree version changes (at most 10 times a
second).

Patterns: Invoke, Toggle, Value, SelectionItem, RangeValue, ExpandCollapse, ScrollItem, and Text on documents and text
fields ([`ITextProvider`](https://learn.microsoft.com/en-us/windows/win32/api/uiautomationcore/nn-uiautomationcore-itextprovider),
`ITextRangeProvider`).

Events: focus changes, throttled StructureChanged, TextChanged and TextSelectionChanged for the focused field, and UI
Automation notifications for live regions (Windows 10 1709 and later).

## Crash reports

`src/crash.cpp` installs an unhandled exception filter
([`SetUnhandledExceptionFilter`](https://learn.microsoft.com/en-us/windows/win32/api/errhandlingapi/nf-errhandlingapi-setunhandledexceptionfilter)),
plus a vectored exception handler for stack overflows only (the filter may not run on an overflowed stack);
first-chance exceptions that a `__try` recovers from are not crashes. Access violations, stack overflows, illegal
instructions, breakpoints outside a debugger and `abort()` are reported.

On a crash it writes `%LOCALAPPDATA%\<id>\Crashes\<name>_crash_<date>_<time>_<pid>.txt` with the exception, the
crashing thread's stack and the module list, keeping the newest 20. Function names and lines appear only if the `.pdb`
of that exact build is next to the exe. Windows Error Reporting still gets its dump.

`app::previous_crash_report()` (and `app.info().crashReport` in pages) gives a report from a run that crashed since the
last start, once, so an app can offer to send it. `app_options::crash_reports = false` turns reports off and
`crash_dir` moves them.

Next: [Testing](05-testing.md).
