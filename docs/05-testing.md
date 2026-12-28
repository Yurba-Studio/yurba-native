# Testing

Build the `x64-release` preset (see [Building](02-building.md)), then run:

```
dist\x64-release\native_test.exe
dist\x64-release\native_client_test.exe
```

`native_test.exe` is in `dist\<preset>` of every x64 preset. It checks:

- JSON and packing;
- serving files and trusted origins;
- every kind of handler: synchronous, answered from another thread, throwing, never answered;
- `app::emit` from another thread;
- binary data and Unicode;
- `fs`, `store`, `window`;
- `app-region` and window edges;
- the buttons of a frameless window: hit test, close through `on_close`, the page's `env()` and
  `navigator.windowControlsOverlay`, pixels at 100 % and 150 %. Minimizing and maximizing with them isn't checked,
  since that shows the window;
- clicks and typing through window messages;
- navigating to a foreign site, a second instance, a crash report, idling without load (usually 0-15 ms of CPU in
  1.5 s; the check fails at 150 ms);
- `PrintWindow` on the hidden window, and media in a page when Windows has no Media Foundation;
- closing a window from the page and saving `localStorage` to disk;
- menus, accelerators, printing, developer tools, file choosers and drag and drop, Windows notifications, and UI
  Automation with a real `IUIAutomation` client on another thread (including the Text pattern and notifications).

For the second instance, the crash and the media check it starts itself again (`--as-second`, `--as-crash`,
`--as-no-media`). Its window is hidden and doesn't take focus. Its data (`%APPDATA%\YurbaNativeTest`) is deleted at the end. It prints `PASS` or `FAIL` per check
and `passed N of M`, and exits with 0 when all passed, 1 otherwise. The workspace's full check runs it.

`native_client_test.exe` checks `yurba-native-client` over the `yurba-native.dll` in its own folder: refusing a missing
DLL, every kind of handler, windows opened by the program and by a page, their callbacks, the menu bar, hot keys, a file
input, the developer tools, a second instance (`--as-second`), exceptions from callbacks, and that destroying the app
closes its windows once and frees the handlers. Its windows are hidden too, its data (`%APPDATA%\YurbaNativeClientTest`)
is deleted at the end, and it reports the same way.
