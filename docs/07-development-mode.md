# Development mode

```
notes.exe --dev --ui D:\project\ui
```

`--dev` (or `YURBA_NATIVE_DEV=1`, or `app_options::dev`) turns on:

- pages are read from the folder and reload when a file is saved;
- F5 and Ctrl+R reload the window;
- F12 or Ctrl+Shift+I open the developer tools for the window, in a separate window;
- `console.log` and script errors go to the console the program was started from and to the debugger.

Reloading on save needs pages from a folder (`--ui <folder>`, `--ui=<folder>`, `YURBA_NATIVE_UI` or
`app_options::ui_dir`), not the packed ones. For the "Notes" sample:
`yurba-native-notes.exe --dev --ui <YurbaNative>\samples\notes\ui`.

## A dev server

With Vite or another dev server, open the window at its address (`w.url = "http://localhost:5173/"`) and add the
address to `app_options::trusted_origins`.

## Developer tools

The developer tools also open without `--dev`: `window::open_devtools()` in C++ or
`yurba.native.window.openDevTools()` from a page. They live in their own window and close with the inspected one.
`app_options::devtools = false` turns them off completely.

## Remote debugging

`--remote-debugging-port=9222` turns on remote control of the windows for tests: a Node test with YurbaHTML-DevTools'
`client/yurba.mjs` clicks, types and takes screenshots. It does nothing when `app_options::devtools = false`.
