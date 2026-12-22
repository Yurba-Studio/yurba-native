# Testing

Build the `x64-release` preset (see [Building](02-building.md)), then run:

```
dist\x64-release\native_test.exe
```

`native_test.exe` is in `dist\<preset>` of every x64 preset. It checks:

- JSON and packing;
- serving files and trusted origins;
- every kind of handler: synchronous, answered from another thread, throwing, never answered;
- binary data and Unicode;
- `fs`, `store`, `window`;
- `app-region` and window edges;
- clicks and typing through window messages;
- navigating to a foreign site, a second instance, a crash report, idling without load (usually 0-15 ms of CPU in
  1.5 s; the check fails at 150 ms);
- closing a window from the page and saving `localStorage` to disk;
- menus, accelerators, printing, developer tools, file choosers and drag and drop, Windows notifications, and UI
  Automation with a real `IUIAutomation` client on another thread (including the Text pattern and notifications).

For the second instance and the crash it starts itself again (`--as-second`, `--as-crash`). Its window is hidden and
doesn't take focus. Its data (`%APPDATA%\YurbaNativeTest`) is deleted at the end. It prints `PASS` or `FAIL` per check
and `passed N of M`, and exits with 0 when all passed, 1 otherwise. The workspace's full check runs it.
