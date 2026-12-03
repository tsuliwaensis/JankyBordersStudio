# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Overview

JankyBorders (`borders`) is a small C99/Objective-C daemon for macOS 14.0+ that draws colored borders around windows. It does **not** use the Accessibility API for tracking windows by default. Instead it talks directly to the WindowServer through the private **SkyLight** framework (`SLS*` / `SL*` functions), creating its own overlay windows positioned relative to each target window. The user-facing option reference is the man page source in `docs/borders.1.scd` (scdoc), rendered to `docs/borders.1`.

## Build

All builds and tests are managed through Xcode (`JankyBordersStudio.xcodeproj`):

```sh
open JankyBordersStudio.xcodeproj
xcodebuild -project JankyBordersStudio.xcodeproj -scheme "JankyBorders Studio" -configuration Debug build
xcodebuild -project JankyBordersStudio.xcodeproj -scheme "JankyBorders Studio" -configuration Release build
xcodebuild -project JankyBordersStudio.xcodeproj -scheme "JankyBorders Studio" test
```

The Xcode project defines four targets:
- **`JankyBorders Studio`** (`com.rhpt.JankyBordersStudio`) — native SwiftUI/AppKit macOS app (`ui/*.swift`), depending on and embedding `borders` into `JankyBorders Studio.app/Contents/MacOS/borders`.
- **`borders`** — C99/Objective-C SkyLight + CoreAnimation window border daemon (`src/*.c`, `src/layer.m`).
- **`ColorStyleTests`** — standalone C parser/interpolation test binary (`tests/color_style_test.c`, `#include`ing `src/parse.c` directly).
- **`JankyBordersStudioTests`** (`com.rhpt.JankyBordersStudio.tests`) — XCTest bundle (`tests/JankyBordersTests.swift`) covering Swift models/`bordersrc` serialization and executing `ColorStyleTests` during `xcodebuild test` (`⌘U`).

## Architecture

### Single-instance client/server over Mach
`main.c` looks up the bootstrap service `git.felix.borders` (`BS_NAME` in `mach.h`):
- **Found and args are valid:** acts as a client, packing `argv` as NUL-separated strings via `mach_send_message` and exiting.
- **Not found:** becomes the server, registers the port (`mach_server_begin`), enumerates existing windows, starts a 60s orphaned-border cleanup timer, and runs `CFRunLoopRun()`.

`message_handler` validates that the incoming IPC buffer is non-empty and NUL-terminated before walking NUL-separated tokens.

### Settings, filter lists, and color styles
- `parse_settings` (`parse.c`) is shared by CLI and runtime IPC paths and returns a `BORDER_UPDATE_MASK_*` bitmask.
- App filter tables (`g_blacklist`, `g_whitelist`) live as globals in `parse.c` (declared `extern` in `border.h`) rather than inside `struct settings`, because `struct settings` is shallow-copied for per-window overrides.
- `struct color_style` (`border.h`) supports `COLOR_STYLE_SOLID` (with up to 4 per-side colors `colors[BORDER_SIDE_COUNT]` for 1, 2, or 4 sides meeting at 45-degree mitered corners) and `COLOR_STYLE_GRADIENT`, plus an independent `bool glow` flag supporting both `glow(<color_list>)` and `glow(gradient(...))`.
- `fade_duration=<ms>` smoothly transitions borders between `inactive_color` and `active_color` using `colors_lerp` and smoothstep easing.
- `active_only=on` keeps only the focused window's border alive, detaching and reusing the existing border instance on focus switches.

### Renderers (`layer.m` and `border.c`)
- **`renderer=cg` (default):** `src/border.c` draws into a CoreGraphics window context using a cached nine-slice fast path for uniform solid rounded borders, ring-only clears, and `border_draw_slow` for gradients, glows, per-side colors, and square styles.
- **`renderer=layer` (opt-in):** `src/layer.m` creates a backing-store-free type-5 SkyLight window attached to a `CAContext` / `CALayer` tree, stretching a small nine-slice template via `CALayer.contentsCenter` (plus `CAGradientLayer` for gradients). WindowServer does not order these windows relative to their target window (they stack above every regular window of the same level), so `settings_layer_allowed()` in `border.h` only allows them while inactive borders are invisible (fully transparent `inactive_color`, no visible `background_color` with `order=below`) or `active_only=on`. Otherwise every border falls back to CoreGraphics; `border_update_internal` and `message_handler` recreate border windows whenever that decision flips at runtime.

### Event flow, debouncing, and Mission Control
- `events.c` coalesces focus and space updates via `schedule_coalesced` on the main queue, and `border_update` applies an adaptive generation-counted debounce (5ms normal, 80ms during space transitions started by `border_space_change_begin`).
- Focused `order=above` borders pin to `sub_level + 1` to avoid z-order flicker.
- `src/misc/mission_control.h` tracks `WindowManager` level-19 display-sized backdrop windows (macOS 27+) to hide borders while Mission Control is open and restore them on exit.
