# Richard GUI

Minimal multi-process GUI stack for native Linux.

Richard GUI is a from-scratch graphical desktop environment that runs
directly on the Linux framebuffer (`/dev/fb0`) and evdev input devices,
with no dependency on X11, Wayland, or any display server.

## Architecture

```
┌──────────────────────────────────────────────────────────────┐
│  Apps  (demo_paint, demo_taskbar, demo_background, ...)     │
├──────────────────────────────────────────────────────────────┤
│  Client SDK  (IPC client, Canvas, Window)                   │
├───────────────────────────┬──────────────────────────────────┤
│  Server                   │  IPC Protocol (v1)               │
│  ├ Compositor             │  ├ Unix Domain Socket            │
│  ├ Window Manager         │  └ Message framing               │
│  └ Session Manager        │                                  │
├───────────────────────────┴──────────────────────────────────┤
│  Backend  (fbdev display, evdev input)                       │
├──────────────────────────────────────────────────────────────┤
│  Platform  (shared memory, unix sockets, VT guard)           │
├──────────────────────────────────────────────────────────────┤
│  Common  (types, status, geometry, bitmap font)              │
└──────────────────────────────────────────────────────────────┘
```

## Build

Requires: C++20, CMake ≥ 3.25, Linux headers.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
```

## Run Tests

```bash
cd build && ctest --output-on-failure
```

## Start Desktop

### Prerequisites

- A Linux machine with a framebuffer device (`/dev/fb0`).
- Run from a **local virtual console** (tty1, tty2, etc.), not from SSH or a
  graphical terminal emulator.
- The user needs read/write access to `/dev/fb0`, `/dev/input/event*`,
  and `/dev/tty`.  This usually means root, or membership in the `video`
  and `input` groups.

### Quick Start

```bash
# Build
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j

# Switch to a virtual console (Ctrl+Alt+F2), log in, then:
./scripts/start_desktop.sh
```

The script:
1. Launches `rgui_demo_desktop` on the current TTY.
2. The server takes over the VT (hides text cursor, captures keyboard).
3. Session apps (taskbar, background wallpaper) are spawned automatically.
4. On exit, the script restores the terminal to a usable state.

### Exit the Desktop

- **Normal exit**: Press **Ctrl+Alt+Backspace** (emergency exit key, like X11).
- **From the taskbar**: Click the Start menu → "Shut down" or "Exit desktop".
- **From another TTY**: Send `SIGTERM` to the `rgui_demo_desktop` process.

### Environment Variables

| Variable | Default | Description |
|---|---|---|
| `RGUI_BUILD_DIR` | `./build` | Build directory |
| `RGUI_DESKTOP_BIN` | `$BUILD_DIR/rgui_demo_desktop` | Desktop binary path |
| `RGUI_SESSION_BIN_DIR` | `$BUILD_DIR` | Directory containing session app binaries |
| `RGUI_DESKTOP_LOG` | `$BUILD_DIR/rgui_desktop.log` | Log file path |
| `RGUI_FB_DEVICE` | `/dev/fb0` | Framebuffer device path |
| `RGUI_INPUT_DEVICE` | *(auto-detect)* | Force a specific input device |
| `RGUI_POINTER_SPEED` | `0.55` | Mouse pointer speed multiplier |

### Troubleshooting

**Keyboard stuck / terminal broken after crash:**
If the desktop crashes and leaves the terminal in a bad state, from another
TTY or SSH run:
```bash
sudo kbd_mode -u           # restore keyboard to unicode mode
sudo chvt 1                # switch back to tty1
reset                      # reset terminal line discipline
```

**Permission denied on /dev/fb0 or /dev/input/event*:**
```bash
sudo usermod -aG video,input $USER
# Log out and back in for group changes to take effect.
```

**No display / blank screen:**
Check that your kernel has framebuffer support enabled and that
`/dev/fb0` exists.  Virtual machines may need `vesafb` or `simplefb`.

## Lint and Format

```bash
cmake --build build --target format-check
cmake --build build --target format
```

`clang-tidy` is enabled automatically when available (can be disabled with `-DRGUI_ENABLE_CLANG_TIDY=OFF`).

## License

This program is free software: you can redistribute it and/or modify it under
the terms of the GNU General Public License v3.0 or later.
