# YurbaNative Documentation

- [Getting started](01-start.md): a whole application with a frameless Mica window, a C++ function and its pages
- [Building](02-building.md): the targets, requirements, presets, using the library from another CMake project, the SDK
- [API](03-api.md): `app`, `window`, native functions, the built-in modules, printing, menus, notifications, events,
  WebGL, the C API and the client library over the DLL
- [Architecture](04-architecture.md): the source layout, the window's output, frameless windows, the message loop,
  serving pages, the bridge, files from the system, accessibility, crash reports
- [Testing](05-testing.md): what `native_test` and `native_client_test` check
- [Packing the UI](06-packing.md): `yurba_native_add_app`, `yurba-pack` and the `.ynpk` format
- [Development mode](07-development-mode.md): reload on save, developer tools, a dev server, remote debugging
