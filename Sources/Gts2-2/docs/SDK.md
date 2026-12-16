# App SDK

Apps for GTS2-OS are written in C, compiled to WebAssembly and run in a
sandbox (wasm3) on the watch. An app can only use the functions of
`firmware/os/sdk/include/gts2_app.h`; it has no pointer into the system and
no access to hardware.

## Build

    make -C firmware/os/sdk          # examples -> build/*.gapp

Needs `clang` with the `wasm32` target and `wasm-ld` (Ubuntu: `clang lld`).
An app exports `app_start()`, `app_event(int id)` and optionally
`app_tick()` (once a second while shown). See `sdk/examples/counter.c` and
`sdk/examples/level.c`.

Package: `tools/gts2_app_pack.py --name Level --perms sensors level.wasm level.gapp`.

## Permissions

| Permission | Allows |
|------------|--------|
| `sensors` | `sensor_read()` — motion, pressure, magnetometer |
| `settings` | `setting_get()` — read system settings |
| `battery` | `battery_percent()` |

The package lists what it asks for. The first time the app is opened the
watch shows them and the user taps Allow or Deny. A call without the
permission stops the app (`GTS2:APP:STOP ... permission denied`).

## Install (developer mode)

    python3 tools/gts2_app_pack.py --install 0 build/level.gapp > install.txt

then send `install.txt` line by line to the console (UART4). The watch
checks the header and the CRC of the module. Apps appear in Developer → Apps.

## Limits

- One app at a time, inside the UI task, 64 KB of linear memory, 2 KB of
  WebAssembly stack.
- Each call must return within 250 ms. The check runs on every function
  call inside the app; a loop that calls nothing cannot be interrupted and
  freezes the UI until the watchdog resets the watch (32 s).
- Apps are not signed: only developer mode can install them.
- 8 slots of 64 KB.
