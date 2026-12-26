# JankyBorders Studio

<img align="right" width="25%" src="images/00-Main.png" alt="Preview">

JankyBorders Studio is a front-end and fork of Felix Kratz's [JankyBorders](https://github.com/FelixKratz/JankyBorders). Alongside a UI, this build incorporates the following upstream pull requests:

- [#191 fix: memory leak from unreleased CGContext on resize and orphaned borders](https://github.com/FelixKratz/JankyBorders/pull/191)
- [#195 Fix undefined behavior and unsafe fallback paths in events and drawings](https://github.com/FelixKratz/JankyBorders/pull/195)
- [#196 Add an active-only border mode](https://github.com/FelixKratz/JankyBorders/pull/196)
- [#203 [Feature] Add combined glow-gradient border style](https://github.com/FelixKratz/JankyBorders/pull/203)
- [#204 fix(border): debounce border redraws adaptively to prevent flicker without lag](https://github.com/FelixKratz/JankyBorders/pull/204)
- [#205 Harden IPC/event input handling against memory-safety bugs](https://github.com/FelixKratz/JankyBorders/pull/205)
- [#206 add a way to specify the colors of all borders](https://github.com/FelixKratz/JankyBorders/pull/206)
- [#208 perf: use CAContext nine-slice borders instead of a redrawn backing store](https://github.com/FelixKratz/JankyBorders/pull/208)
- [#210 fix mission control bug in macos 27](https://github.com/FelixKratz/JankyBorders/pull/210)
- [#211 add fade_duration option to fade border colors on focus change](https://github.com/FelixKratz/JankyBorders/pull/211)
- [#212 Fix order=above border flicker in Firefox](https://github.com/FelixKratz/JankyBorders/pull/212)
- [#215 Reduce CoreGraphics backing-store memory with border strips](https://github.com/FelixKratz/JankyBorders/pull/215)
- [#216 Preserve native square window corners](https://github.com/FelixKratz/JankyBorders/pull/216)
- [#217 Add a transparent gap between windows and borders](https://github.com/FelixKratz/JankyBorders/pull/217)
- [#219 Validate Mach messages before reading the out-of-line descriptor](https://github.com/FelixKratz/JankyBorders/pull/219)

---

## Architecture Overview

JankyBorders Studio splits responsibilities between a background C/Objective-C window border engine and a native SwiftUI/AppKit macOS app:

```
JankyBorders Studio.app/
└── Contents/
    ├── Info.plist
    ├── Library/
    │   └── LaunchAgents/
    │       ├── com.rhpt.JankyBordersStudio.daemon.plist
    │       └── com.rhpt.JankyBordersStudio.daemon.v2.plist
    ├── MacOS/
    │   ├── JankyBorders Studio
    │   └── borders
    └── Resources/
        ├── AppIcon.icns
        └── LICENSE
```

### Live Apply and startup configuration

Studio debounces edits and sends them through the bundled `borders --update-only` client. The current engine reports its PID, Accessibility status, and update results through `com.rhpt.JankyBordersStudio.engine-status`. Older engines receive updates through the original `git.felix.borders` Mach service. Studio reports skipped or failed updates. The daemon compares settings and filter membership before deciding which borders to redraw or recreate.

Studio saves a local draft. On first launch it can import literal options from an existing startup script. At login, the bundled agent runs `borders` without settings arguments. The engine looks for `~/.config/borders/bordersrc` first and falls back to `~/.bordersrc`.

- **Studio-managed file.** Automatic sync, login setup, or **Save** can write the generated executable script. Studio recognizes its own header.
- **Hand-written file.** Live Apply changes the running session while the original script still controls the next login. Automatic writes also preserve a fallback-only configuration by leaving the higher-priority path empty.
- **Taking ownership.** Choose **Save** and then **Back Up and Save** to adopt an existing script. Studio creates a uniquely named sibling backup before writing the new primary file. Cancel keeps the existing startup behavior.
- **Import and export.** Generated scripts and copied CLI commands quote each argument. The importer reads literal options, including quoted spaces, apostrophes, and multiline values, without executing the imported script.

---

## Background Helper Daemon & Launch on Login

JankyBorders Studio uses Apple's `SMAppService` (`ServiceManagement`) to run the headless background daemon at login:

### A. Borders Engine Daemon
- **Bundled Agent Plist:** `JankyBorders Studio.app/Contents/Library/LaunchAgents/com.rhpt.JankyBordersStudio.daemon.v2.plist`
- **What It Runs:** `Contents/MacOS/borders` with the startup-file lookup described above
- **Key Properties:**
  - `AssociatedBundleIdentifiers = ["com.rhpt.JankyBordersStudio"]` paired with `SMAppService.agent(plistName:)` — Associates the daemon directly with **Janky Borders Studio** in macOS Login Items (`Background Task Management`), while `src/borders-Info.plist` embeds `CFBundleDisplayName` and `CFBundleName` as **Janky Borders**.
  - `RunAtLoad = true` — Starts immediately upon user login into the macOS `Aqua` GUI session.
  - `KeepAlive = { SuccessfulExit = false }` — Automatically restarts `borders` if it exits abnormally, while allowing **Stop Daemon** (`SIGTERM` → exit `0`) to keep it stopped without unregistering your Login Item.
  - `ProcessType = Interactive` — Prevents macOS QoS throttling so 120Hz `fade_duration` transitions and SkyLight window focus events stay instantaneous.
  - `JankyBorders Studio.app` does not need to stay open for borders to work.

### Login-item migration and restart

- Studio keeps the previous enabled bundled agent available for restarts while its replacement awaits approval. Choose **Allow in Login Items…** to finish the migration. Studio leaves an unapproved legacy item alone if there is no enabled replacement.
- For an older file in `~/Library/LaunchAgents`, Studio saves the original plist and loaded state before switching services. Registration failure triggers rollback. Pending approval keeps the recovery data.
- **Restart** checks approval and configuration before stopping a working engine. If launchd reports a signing or configuration failure, Studio can run the bundled daemon directly for this session. The warning means the login item still needs attention.
- Studio can restart an outdated daemon running from its own bundle. On normal quit, Studio switches to accessory mode so macOS can classify the exited app as a UI element while a directly launched daemon continues running.

### External and Homebrew daemons

Studio distinguishes the persistent engine from short-lived command clients. It uses the helper's status response, the process it launched, or evidence from launchd and WindowServer when inspecting older engines. It scans the returned PID count and rechecks the executable path and process start time before signaling a PID. If it cannot verify identity, it displays **Engine identity unverified**.

Use **Switch to Bundled Engine** when Studio identifies an external installation. Older engines may ignore Studio-specific settings such as bundle filters and per-window pins.

### Manual `launchctl` Commands

```bash
# Inspect daemon status
launchctl print gui/$(id -u)/com.rhpt.JankyBordersStudio.daemon.v2

# Restart the background daemon immediately
launchctl kickstart -k gui/$(id -u)/com.rhpt.JankyBordersStudio.daemon.v2

# Unload manually if needed
launchctl bootout gui/$(id -u)/com.rhpt.JankyBordersStudio.daemon.v2
```

---

## JankyBorders Studio

#### Colors & Glow

<p align="center"><img src="images/01-Colors-And-Glow.png" alt="Colors and Glow"></p>

| Setting | Option | Notes |
| :--- | :--- | :--- |
| Solid | `active_color=0xAARRGGBB` | Uniform color on all four window edges. |
| 2-Side | `active_color=0xTOP,0xBOTTOM` | Colors top and bottom edges; left and right stay transparent. Includes **Match** and **Swap** helpers. |
| 4-Side | `active_color=0xTOP,0xRIGHT,0xBOTTOM,0xLEFT` | Independent clockwise per-side colors meeting at 45° mitered corners. Setting any side to `0%` opacity leaves it undrawn. |
| Gradient | `gradient(top_left=0x...,bottom_right=0x...)` or `gradient(top_right=0x...,bottom_left=0x...)` | Diagonal linear gradient with direction selector and **Swap** button. |
| Outer Glow Toggle | `glow(<solid\|sides\|gradient>)` | Enables outer glow shadow on solid, 2-side, 4-side, or gradient borders. |
| Enable Inactive Window Borders | `inactive_color=0x00000000` (off) / saved color (on) | Toggles outlines on unfocused windows on or off while preserving your configured inactive color style and enabling `renderer=layer` when off. With Active Window Only off, the daemon releases each unfocused window’s border surfaces once its inactive style is fully transparent and any fade finishes. Refocusing recreates them. |
| Window Background Fill | `background_color=0xAARRGGBB` (`0x00000000` when off) | Translucent interior tint behind windows with `order=below`. Inset borders suppress it. Gradients are unsupported. |

#### Style & Motion

<p align="center"><img src="images/02-Style-And-Motion.png" alt="Style and Motion"></p>

| Setting | Option | Notes |
| :--- | :--- | :--- |
| Pause Borders | `style=none` | Hides all borders while the daemon keeps running. Turn it off to restore the selected corner style and window overrides. |
| Border Placement | `position=outside\|inside\|auto` | Choose Outside (default), Inside or Automatic. Automatic moves clipped edges inside. |
| Corner Style Cards | `style=round` \| `uniform` \| `square` | `round` matches native macOS window radii, including square corners when the reported radius is zero; `uniform` uses fixed 9pt corners; `square` uses sharp 90° corners. |
| Border Width Slider & Stepper | `width=<float>` | Adjustable from `0.5pt` to `64.0pt` with quick-width chips (`2pt`–`12pt`). |
| Border Gap Slider & Stepper | `gap=<float>` | Leave transparent space between the window edge and the stroke. The slider covers 0–24 points and the stepper goes up to 64 points, both in half-point steps. |
| Retina HiDPI Rendering | `hidpi=on\|off` | Enables 2x Retina backing scale for crisp curves and shadows. |
| Window Z-Order | `order=below\|above` | `above` pins focused non-proxy borders to `sub_level + 1` to eliminate z-order flicker. |
| Focus Transition Fade | `fade_duration=<float>` | Smoothstep 120Hz color and glow transition in milliseconds (`0ms` disables). |

#### Engine & Focus

<p align="center"><img src="images/03-Engine-And-Focus.png" alt="Engine and Focus"></p>

| Setting | Option | Notes |
| :--- | :--- | :--- |
| Rendering Backend | `renderer=cg\|layer` | `cg` (default) draws eligible borders in four narrow strips and caches corners for uniform solid rounded borders, and each border is stacked directly with its own window. `layer` composites via backing-store-free CoreAnimation `CALayer`s, but macOS stacks those windows above all other windows, so it is only used while inactive borders are invisible (or with Active Window Only); otherwise borders fall back to CoreGraphics. The panel shows which renderer is actually in effect. |
| Active Window Only | `active_only=on\|off` | Keeps a single border window alive and moves it with focus to minimize WindowServer memory. |
| Accessibility Focus Resolution | `ax_focus=on\|off` | The badge reports the helper's effective focus mode or **Helper status unavailable**. When the helper lacks access, it continues tracking focus through WindowServer. **Grant Access…** requests authorization from the helper and opens System Settings. The panel provides version-specific guidance, including **System & App Protection Override** on macOS 27+. |

Active Window Only works with WindowServer focus and requires no Full Disk Access. The engine automatically hides borders during supported Mission Control transitions, coalesces redraws during Space changes, and checks for orphaned borders every 60 seconds.

#### App Filters

<p align="center"><img src="images/04-App-Filters.png" alt="App Filters"></p>

| Setting | Option | Notes |
| :--- | :--- | :--- |
| Blacklist - Excluded Apps | `blacklist=bundle:com.apple.finder` | Excludes matching windows, including those already open. |
| Whitelist - Exclusive Apps | `whitelist=Safari,kitty` | A non-empty list limits borders to matching apps. Blacklisted matches remain excluded. |
| App selection | **Running Apps…**, Finder drop, or click to browse | Both drop areas accept application bundles and open a native multi-selection picker. |

Studio records a selected app as `bundle:<CFBundleIdentifier>` when available and falls back to its bundle filename. This distinguishes apps that share a launcher executable. The engine also matches full executable basenames and legacy process names. Commas separate entries, so Studio rejects filter names containing a comma.

#### Window Overrides

<p align="center"><img src="images/05-Window-Overrides.png" alt="Window Overrides"></p>

| Setting| Option | Notes |
| :--- | :--- | :--- |
| Open Window Picker + Override Builder | `apply-to=<wid> ...` | Enumerates live on-screen windows via `CGWindowListCopyWindowInfo` (`App · Title (#WID)`) and applies custom per-window colors, glow, width, gap, style, or order. |
| Clear Override | `reset-override=<wid>` | Clears a per-window override live and restores global border settings for that window. |

Enable only the fields you want to pin. For example, leave **Custom Active Border** off and enable **Custom Width** to keep one window wider while it follows global color changes. Enable **Custom Gap** and set it to 0 to remove the gap for one window. Leave it off to follow the global gap. Pins survive renderer recreation and Active Window Only focus switches. Studio checks the owning process before replaying saved pins. Closing a window retires its pin, and clearing a pin restores the current global values.

#### Presets & Config

<p align="center"><img src="images/06-Presets-And-Config.png" alt="Presets and Config"></p>

- Curated Built-in Presets: *Classic Silver*, *Aurora Gradient Glow*, *Warm Amber*, *Horizon 2-Side Split*, *Prism 4-Side Miter*, and *Emerald Active-Only*.
- Custom Presets: Save, apply, and delete your own named configurations.
- `~/.config/borders/bordersrc` Manager: Live syntax preview, auto-sync toggle, **Save (`⌘S`)**, **Reload from Disk**, **Copy CLI Command (`⇧⌘C`)**, and **drag-and-drop `bordersrc` import**.

### Keyboard Shortcuts

| Shortcut | Action |
| :--- | :--- |
| `⌘1` – `⌘7` | Jump directly to sidebar sections (*Colors & Glow* through *Daemon & Login*) |
| `⌘F` | Focus the live option search bar (filters across all panels by keyword or CLI flag) |
| `⌘S` | Save current configuration to `~/.config/borders/bordersrc` |
| `⌘R` | Apply configuration immediately to the running `borders` daemon |
| `⌘T` | Trigger a simulated focus switch & fade transition in the Live Preview stage |
| `⇧⌘C` | Copy the shell-quoted `borders ...` CLI command to the clipboard |

---

## CLI Options Reference

All options below can be passed on startup, placed in `~/.config/borders/bordersrc` (or `~/.bordersrc`), or sent at runtime to an already-running `borders` instance (`borders <options...>`).

### New

| Option | Values | Default | Introduced By | Description |
| :--- | :--- | :--- | :--- | :--- |
| `active_only=<boolean>` | `on`, `off` | `off` | **PR-196** | Only draws and keeps a border alive for the currently focused window (detaching and reusing the single border instance as focus changes), lowering backing-surface / WindowServer memory usage. When `on`, `inactive_color` has no visible effect. |
| `renderer=<cg\|layer>` | `cg`, `layer` | `cg` | **PR-208**, **PR-215** | Selects the rendering backend. `cg` (default) draws each eligible border into four edge windows stacked with the target. `layer` renders via CoreAnimation (`CAContext` / `CALayer` nine-slice templates + `CAGradientLayer`) on a backing-store-free type-5 SkyLight window. macOS stacks those windows above all regular windows, so `layer` is only used while inactive borders are invisible (fully transparent `inactive_color`, no visible `background_color` with `order=below`) or with `active_only=on`; otherwise borders fall back to `cg` automatically (also used if `layer` symbols are unavailable). |
| `fade_duration=<float>` | Non-negative finite float (ms) | `0` | **PR-210**, **PR-211** | Duration in milliseconds of the smoothstep color and glow transition when focus moves between windows: the unfocused window fades toward `inactive_color` while the newly focused window fades toward `active_color`. `0` disables the transition. |
| `gap=<float>` | Finite float (points) | `0` | **PR-217** | Moves the stroke away from the window edge in the selected direction without changing its width. For example, `width=5 gap=3` leaves 3 clear points before the 5-point stroke. Negative values become zero. Existing configurations and presets default to zero. |

### Expanded `<color>` & `glow(...)` Syntax (`active_color`, `inactive_color`, `background_color`)

`<color>` values use `0xAARRGGBB` hex notation (`A` = alpha, `R` = red, `G` = green, `B` = blue) and support **per-side color lists**, **per-side glow**, and **gradient glow**:

1. **Single Solid Color**
   - `0xAARRGGBB` — applies one solid color to all four sides.
   - Example: `active_color=0xffe1e3e4`

2. **Per-Side Solid Colors (PR-206)**
   - **2 colors (Top & Bottom only):** `0xAARRGGBB,0xAARRGGBB`
     - Colors the **top** and **bottom** sides; **left** and **right** remain transparent and undrawn.
     - Example: `active_color=0xffff0000,0xff0000ff` (red top, blue bottom)
   - **4 colors (Top, Right, Bottom, Left — clockwise):** `0xTOP,0xRIGHT,0xBOTTOM,0xLEFT`
     - Colors each side individually; any side with `0x00......` alpha is left undrawn. Adjacent sides of different colors meet cleanly at 45-degree mitered corners.
     - Example: `active_color=0xffff0000,0xff00ff00,0xff0000ff,0xffffff00`

3. **Solid & Per-Side Glow (Base + PR-203 + PR-206)**
   - `glow(0xAARRGGBB)` — solid border with outer glow shadow.
   - `glow(0xTOP,0xBOTTOM)` — 2-side top/bottom border with per-side glow.
   - `glow(0xTOP,0xRIGHT,0xBOTTOM,0xLEFT)` — 4-side border with per-side glow.

4. **Linear Gradients**
   - `gradient(top_left=0xAARRGGBB,bottom_right=0xAARRGGBB)`
   - `gradient(top_right=0xAARRGGBB,bottom_left=0xAARRGGBB)`

5. **Glowing Gradients (PR-203 + PR-210)**
   - `glow(gradient(top_left=0xAARRGGBB,bottom_right=0xAARRGGBB))`
   - `glow(gradient(top_right=0xAARRGGBB,bottom_left=0xAARRGGBB))`
   - Renders the linear gradient stroke over an outer glow whose color is the alpha-weighted blend of the two gradient endpoint colors.

   > [!NOTE]
   > `background_color` only accepts solid/glow colors and rejects `gradient(...)` arguments.

### Pausing and border placement

Use **Style & Motion → Pause Borders** to hide borders without changing the login item. Studio saves the chosen corner shape alongside the paused state. From the command line, use `borders --update-only style=none` to pause and send a visible style such as `borders --update-only style=round` to resume.

Choose **Style & Motion → Border Placement**. The same options work in the CLI and with `apply-to=<wid>`.

| Placement | CLI | Behavior |
| --- | --- | --- |
| Outside | `position=outside` or `position=default` | Draw around the window. This is the default. Studio continues to write `position=default` for compatibility. |
| Inside | `position=inside` | Draw all four edges over the window content. With `width=5 gap=3`, the stroke starts 3 points inside the window and extends to 8 points inside. |
| Automatic | `position=auto` | Move an edge inside only when it would otherwise be clipped. With the same settings, each edge needs 8 points of clearance on the display containing most of the window. |

Inside and Automatic help keep borders visible on tiled, maximized and native fullscreen windows. Any inset edge makes the whole border use CoreGraphics above the window and suppresses the background fill. A parent with an attached sheet retains its lower stacking priority. Inside disables **Window Z-Order**. Studio remembers the selected order, renderer and tint for when placement allows them again. Existing presets with automatic placement enabled retain Automatic.

### Summary

| Option | Values | Default | Description |
| :--- | :--- | :--- | :--- |
| `style=<style>` | `round` (`r`), `square` (`s`), `uniform` (`u`), `none` (`n`) | `round` | Use `none` to hide borders. Border corner style (`round` matches macOS window corner radii, including zero for square windows; `uniform` uses a 9pt base radius with corner fill only at zero gap; `square` draws sharp corners). |
| `order=<order>` | `above` (`a`), `below` (`b`) | `below` | Orders border windows above or below target windows. With **PR-212**, focused `order=above` borders pin to `sub_level + 1` to eliminate z-order flicker. |
| `position=<mode>` | `outside` (`default`), `inside`, `auto` | `outside` | Place the stroke outside, inside, or move only clipped edges inside. |
| `width=<float>` | Positive finite float (points) | `4.0` | Border stroke width in points. |
| `gap=<float>` | Float (points) | `0` | Transparent spacing between the window and border. Supports `apply-to=<wid>` and live updates. |
| `hidpi=<boolean>` | `on`, `off` | `off` | Enables 2x Retina scale factor for border rendering. |
| `ax_focus=<boolean>` | `on`, `off` | Auto (`AXIsProcessTrusted`) | Uses the Accessibility API to resolve the frontmost window for window-manager compatibility. |
| `blacklist=<app_list>` | Comma-separated app names | Empty (disabled) | Excludes matching bundle identifiers, bundle filenames, or executable and legacy process names from receiving borders (e.g. `blacklist="Safari,kitty"`). |
| `whitelist=<app_list>` | Comma-separated app names | Empty (disabled) | Restricts borders to matching applications when non-empty. |
| `apply-to=<wid>` | Positive window ID (`uint32_t`) | Omitted (global) | Applies settings in the command as a per-window override to a specific window ID. |
| `reset-override=<wid>` | Window ID (`uint32_t`) | — | Clears a per-window override on the specified window ID and restores global settings. |
| `--start-only` | First argument | — | Starts the engine and fails if another instance owns the service. |
| `--update-only` | First argument | — | Sends settings to an existing engine and fails if none is available. |
| `--version`, `-v` | Flag | — | Prints version (`borders-v1.9.0`) and exits. |
| `--help`, `-h` | Flag | — | Prints man-page help hint and exits. |

The daemon validates each command before applying changes. Omit `apply-to` for global updates. A zero, malformed or duplicate target, conflicting reset, invalid owner PID, invalid value or global-only option mixed with a window target rejects the entire command. Filters, `active_only` and `ax_focus` are global. A reset takes a window ID and optionally its owner PID. Studio verifies the owner when replaying overrides. Width, gap and fade duration take numbers without unit suffixes.

### Example Configuration (`~/.config/borders/bordersrc`)

```bash
#!/bin/bash

options=(
  style=round
  width=5.0
  gap=3.0
  hidpi=on
  renderer=cg
  active_only=off
  fade_duration=180
  order=above
  'active_color=glow(gradient(top_left=0xffcba6f7,bottom_right=0xff89b4fa))'
  'inactive_color=0xff45475a,0xff313244'
  blacklist="System Settings,Finder"
)

borders "${options[@]}"
```

---

## Qeesung Fork

The following fixes, enhancements, and features from [qeesung/JankyBorders](https://github.com/qeesung/JankyBorders) were integrated into the project.

| Item | Result |
| --- | --- |
| FIX | Validated complete commands, bounded both IPC paths to 1 MiB, preserved short forms and rejected bad targets before changing settings, filters or pins. Omit the target for global updates. Explicit `apply-to=0` is rejected to prevent accidental global edits. |
| FIX | Reused the stroke gradient for the uniform corner fill at zero gap. Independent pixel checks cover both gradient directions, transparent endpoints and glow. |
| ENHANCEMENT | Checked Space dictionaries, numeric IDs, allocation sizes and geometry. Collected valid entries with a Core Foundation array to avoid repeated raw reallocations. |
| ENHANCEMENT | Separated incomplete focus lookups from confirmed empty results, cancelled superseded retries and checked each overlay's actual Space after migration. Only missing strips are moved again. |
| ENHANCEMENT | Drained display-link callbacks before tearing down a proxy. Covered partial startup, delayed stop, late callbacks, rapid simulated animations and a target closing with a proxy. |
| ENHANCEMENT | Removed the 1,024-entry limit on notification registration. A live regression reproduced a missed same-app focus switch in Active Window Only. Subscribing to eligible siblings of the tracked window fixed both directions. A preliminary benchmark averaged 0.271 ms over 100 visible-Space scans with about 10 candidates on this Mac. The implementation limits the additional lookup to the tracked owner. |
| NEW | Added **Pause Borders** in Style & Motion and `style=none`. Studio remembers the selected corner style. Resuming preserves overrides, including those on windows that were pinned before pausing. |
| NEW | Explicit placement with `position=inside\|center\|outside` **Automatic** in the Border Placement picker retains `position=auto`. Affected windows temporarily use CoreGraphics and suppress the background fill. Normal rendering returns when the window moves clear. Existing saved Automatic preferences migrate on load. **Outside** is the default. Both `position=outside` and `position=default` work. **Inside** uses `position=inside` and measures the gap inward. It draws above the target using CoreGraphics, suppresses background fill and preserves the saved order, tint and renderer. Sheet stacking still takes priority. |

## Summary of Merged Pull Requests & Technical Reconciliations

This repository merges 15 upstream pull requests onto `JankyBorders` (base commit `a7297ca7d1933f3a30b12e8f10750e8d84eeee1e`) in `src/`:

| PR | Branch / Topic | Source Commit | Base Version | Key Changes Merged |
| :--- | :--- | :--- | :--- | :--- |
| [**PR-191**](https://github.com/FelixKratz/JankyBorders/pull/191) | `fix-memory-leak-border-lifecycle` | `b13a458` | `v1.8.4` | Added `is_destroyed` lifecycle tracking, `pthread_mutexattr_destroy` & `pthread_mutex_destroy`, `CGContext` recreation on window shape resize in CG mode, `window_is_valid` (`src/misc/window.h`), `windows_cleanup_orphaned_borders` (`src/windows.c`), and a 60s periodic cleanup timer in `src/main.c`. |
| [**PR-195**](https://github.com/FelixKratz/JankyBorders/pull/195) | Event & CF/CG safety fixes | `c2e3b3b` | `v1.8.4` | Replaced unaligned struct pointer dereferences in `src/events.c` with length-checked `memcpy`, replaced the zero-length-unsafe VLA in `cfarray_of_cfnumbers` (`src/misc/helpers.h`) with `count <= 0` handling + `calloc`, and added NULL checks to `drawing_create_gradient` (`src/misc/drawing.h`) with solid-color fallback in `src/border.c`. |
| [**PR-196**](https://github.com/FelixKratz/JankyBorders/pull/196) | `feat-active-only-mode` | `525426a` | `v1.8.4` | Added `active_only=<on\|off>` option, single-border detachment/reuse (`windows_detach_first_border`, `windows_remove_all_except`) in `src/windows.c`, and active-only space-switch fast path in `src/events.c`. |
| [**PR-203**](https://github.com/FelixKratz/JankyBorders/pull/203) | `feature-glow-gradient` | `9c0f75f` | `v1.9.0` | Refactored `struct color_style` so `glow` is an orthogonal `bool` rather than a separate `stype` enum, added `glow(gradient(...))` parsing with strict `%n` full-token checks, rejected gradients on `background_color`, added alpha-weighted endpoint blending (`colors_mix`) and shadow punch-out (`kCGBlendModeDestinationOut`), and added `tests/color_style_test.c`. |
| [**PR-204**](https://github.com/FelixKratz/JankyBorders/pull/204) | `fix-border-flicker-debounce` | `84eedcd` | `v1.9.0` | Replaced the dead pthread async stub in `border_update` with a generation-counted adaptive `dispatch_after` debounce (`5ms` normal, `80ms` during a `500ms` space-change window started by `border_space_change_begin()` in `space_handler`). |
| [**PR-205**](https://github.com/FelixKratz/JankyBorders/pull/205) | `fix-ipc-message-memory-safety` | `49f02f5` | `v1.9.0` | Moved `g_blacklist` / `g_whitelist` out of shallow-copied `struct settings` into globals to fix use-after-free on `parse_list()`, replaced stack VLA in `parse_list()` with `malloc`, added NUL-termination and end-pointer bounds checks in `message_handler` (`src/main.c`), clamped `yabai_message` window counts to `512` (`src/misc/yabai.h`), and capped `windows_update_notifications` at `1024`. |
| [**PR-206**](https://github.com/FelixKratz/JankyBorders/pull/206) | `border-galore` | `98ba3a8` | `v1.9.0` | Added per-side colors (`uint32_t colors[BORDER_SIDE_COUNT]`) supporting 1, 2 (top/bottom), or 4 (top/right/bottom/left) comma-separated hex colors and `glow(<color_list>)`, plus 45-degree mitered trapezoid clipping (`drawing_clip_to_side`, `drawing_paint_path`) in `src/misc/drawing.h`. |
| [**PR-208**](https://github.com/FelixKratz/JankyBorders/pull/208) | `perf-lean-borders` | `35c5622` | `v1.9.0` | Added the backing-store-free CoreAnimation renderer (`src/layer.h`, `src/layer.m`, `renderer=<layer\|cg>`, `-framework QuartzCore`), a CoreGraphics nine-slice corner/band cache (`struct nine_slice_cache`) and ring-only `border_clear` for `renderer=cg`, `window_level`/`window_sub_level`/tag caching (`border_invalidate_props`, `windows_window_refresh`), and main-queue event coalescing (`schedule_coalesced`) in `src/events.c`. |
| [**PR-210**](https://github.com/FelixKratz/JankyBorders/pull/210) | Mission Control + `fade` + `glow(gradient)` | `fe8e98a` | `v1.9.0` | Added macOS 27+ Mission Control detection (`src/misc/mission_control.h`, tracking level-19 `WindowManager` display-sized backdrops to hide/restore borders via `g_mission_control_active` and `windows_hide_all`), combined `PR-203` + `PR-211` (`colors_lerp`), and added `CLAUDE.md`. |
| [**PR-211**](https://github.com/FelixKratz/JankyBorders/pull/211) | `feat-focus-transition` | `a9e3807` | `v1.9.0` | Added `fade_duration=<float>`, 120Hz `dispatch_source_t` focus fade timer (`border_set_focused`, `border_fade_step`, `border_fade_stop`), smoothstep easing, premultiplied-alpha color interpolation, and fractional `float glow` shadow alpha. |
| [**PR-212**](https://github.com/FelixKratz/JankyBorders/pull/212) | `fix-order-above-flicker` | `72a1186` | `v1.9.0` | Pinned focused, non-proxy borders when `order=above` to `sub_level + 1` in `SLSTransactionSetWindowSubLevel` (`src/border.c`) to prevent focused borders from flickering behind their target window. |
| [**PR-215**](https://github.com/FelixKratz/JankyBorders/pull/215) | CoreGraphics border strips | `bb6b8c8` | `v1.9.0` | Allocates backing stores around the edges of eligible windows and releases each graphics context after drawing. |
| [**PR-216**](https://github.com/FelixKratz/JankyBorders/pull/216) | Native square window corners | `1686526` | `v1.9.0` | Preserves a reported zero corner radius for `style=round`, with a 9-point fallback when the radius is unavailable. |
| [**PR-217**](https://github.com/FelixKratz/JankyBorders/pull/217) | Transparent border gap | `dac3283` | `v1.9.0` | Adds `gap=<float>` for all corner styles. Studio exposes it in Style & Motion, the live preview, presets and window overrides. |
| [**PR-219**](https://github.com/FelixKratz/JankyBorders/pull/219) | Mach message validation | [`b2976b6`](https://github.com/FelixKratz/JankyBorders/commit/b2976b668c3f131ccad0c5f63f8ea44408e5d3b4) | `v1.9.0` | Rejects missing or truncated headers before processing or cleaning up command and yabai messages. |

### Technical Reconciliations & Conflict Resolutions

1. **Preserving `v1.9.0` Base Changes Across `v1.8.4`-Based PRs (`PR-191`, `PR-195`, `PR-196`):**
   - `PR-191`, `PR-195`, and `PR-196` were branched from `v1.8.4`, prior to `v1.9.0`. The exact `v1.8.4` ancestor was reconstructed across those PRs so only forward commits applied onto `v1.9.0`—keeping `SLSWindowFreezeWithOptions`/`SLSWindowThaw`, GCD-based `yabai.h` dispatch, and `v1.9.0` window handling intact.
2. **Four-Way Unification of `color_style` & Rendering (`PR-203` + `PR-206` + `PR-208` + `PR-210`/`PR-211`):**
   - **Struct layout (`src/border.h`):** Unified `enum { COLOR_STYLE_GRADIENT, COLOR_STYLE_SOLID } stype; bool glow;` with `uint32_t colors[BORDER_SIDE_COUNT]` aliasing `uint32_t color` at offset 0.
   - **Strict parser validation (`src/parse.c`):** Updated `parse_color_list` to require `token[1] == '\0'` after a closing `')'` for `glow(...)` and write `*style` only after full validation.
   - **Focus fading with per-side colors & gradient glow (`src/border.c`, `src/misc/drawing.h`):** Extended `color_style_mix` to interpolate all 4 sides via premultiplied `colors_lerp`, mapped solid-to-gradient transitions cleanly, and parameterized `drawing_paint_path` / `drawing_draw_gradient_glow` with fractional `float glow`.
   - **CoreAnimation `layer` renderer (`src/layer.h`, `src/layer.m`):** Updated `layer.m` to support `bool glow`, `float glow_strength`, per-side `colors[4]`, `glow(gradient(...))`, and `border_fade_step` routing through `border_layer_draw` when `border->use_layer` is active.
   - **CoreGraphics nine-slice fast path (`src/border.c`):** Disabled nine-slice caching in `border_nine_slice_style` when glow is enabled, colors differ across sides (`!colors_are_uniform`), or `fade_timer` is active, delegating to `border_draw_slow`.
3. **Lifecycle & Async Concurrency Safety (`PR-191` + `PR-204` + `yabai.h`):**
   - Combined `volatile bool is_destroyed` and `pthread_mutex_destroy` with atomic reference counting (`border_retain` / `border_release`) across `border_update`, `border_move`, `border_destroy`, and `yabai_proxy_begin`/`end`, resolving `border_get_settings(border)` inside main-queue callbacks.
4. **`active_only` Border Reuse Across Renderers, Spaces & Fade Timers (`PR-196` + `PR-208` + `PR-210`/`PR-211`):**
   - Cleared fade timers, tag state, and cached props when detaching/reusing a border (`windows_detach_first_border`), moved reused borders across Spaces via `border->applied_sid`, and skipped unfocused redraws in `windows_window_focus` under `active_only=on`.
5. **Event Coalescing, Mission Control & Sub-Level Caching (`PR-195` + `PR-196` + `PR-204` + `PR-208` + `PR-210` + `PR-212`):**
   - Combined main-queue `schedule_coalesced` (`g_focus_job` and `g_space_job`), GCD `DELAY_ASYNC_EXEC_ON_MAIN_THREAD` (`helpers.h`) for `mission_control_exit()`, adaptive space-change debouncing, and cached `sub_level` pinning on `order=above`.
6. **Filter Table Globals & Standalone Unit Tests (`PR-205` + `PR-203`/`PR-210`):**
   - Placed `g_blacklist_enabled`, `g_blacklist`, `g_whitelist_enabled`, and `g_whitelist` in `src/parse.c` (`extern` in `src/border.h`) so both `borders` and `ColorStyleTests` link cleanly.
7. **CoreGraphics strip rendering (PR-215).** Four nonoverlapping edge windows leave the transparent center unallocated. Small or fractional-size border frames, background fills, and yabai animation proxies use one full-size window. The strips share the target’s Space, stacking order and visibility. Each strip samples the same full-frame drawing coordinates so gradients, side colors, glow and focus fades line up across edges. CoreAnimation continues to use a single layer window.

8. **Transparent spacing (PR-217).** CoreGraphics and CoreAnimation use the same stroke geometry. Rounded outlines expand with the gap, while square corners, including native zero-radius corners from PR-216, stay square. Glow stays outside the gap. At `gap=0`, the original corner fills and thick square border behavior are preserved.

9. **Mach message validation (PR-219).** Both receivers check for a complete Mach header before calling `mach_msg_destroy`. Studio retains its stricter payload checks. The received and declared sizes must match the expected message structure, the complex flag must be set, and exactly one out-of-line descriptor must point to a nonempty buffer. Messages with a complete header but an invalid payload still go through cleanup without reaching the handler.

---

## Build and test

Both Studio and the standalone `borders` daemon require macOS 26.6 or later. Build and test the shared Studio scheme from the project root.

```sh
xcodebuild -project JankyBordersStudio.xcodeproj -scheme 'JankyBorders Studio' -configuration Release build
xcodebuild -project JankyBordersStudio.xcodeproj -scheme 'JankyBorders Studio' -destination 'platform=macOS' test
```

XCTest runs the C parser suite alongside Swift tests for configuration ownership, Bash argument round-tripping, daemon discovery, bundle filters, and login-agent recovery. Migration coverage includes a temporary launchd job and simulated registration and approval outcomes.

Run the isolated daemon checks for Mach message validation and cleanup, argument decoding, notification coverage, focus and Space recovery, Mission Control, display-link shutdown and the placement comparisons, including the test-only centered stroke. The second command runs AddressSanitizer and UndefinedBehaviorSanitizer, then ThreadSanitizer on the display-link lifecycle.

```sh
./tests/run_daemon_regressions.sh
./tests/run_daemon_regressions.sh --sanitize
```

Run the standalone CoreGraphics regression from the project root to compare strip and full-frame pixels at 1× and 2×.

```sh
mkdir -p build
clang -O3 -std=c99 -Wl,-dead_strip tests/border_pieces_test.c src/animation.c src/hashtable.c src/layer.m -framework AppKit -framework CoreVideo -framework QuartzCore -F/System/Library/PrivateFrameworks -framework SkyLight -o build/border_pieces_test
./build/border_pieces_test
```

Run the AppKit fixture in an unlocked macOS session. Leave its windows in front until the checks finish. The runner builds a temporary daemon with unique service names, limits it to the test windows, and stops it on exit. It verifies width changes through both the original Mach command port and Studio’s acknowledged update port. It also exercises moves, resizes, focus, sheets, popover dismissal, configuration changes, pause and resume, overlapping windows, explicit and automatic placement, same-app focus changes and simulated yabai animations.

```sh
./tests/run_live_border_test.sh
```

Run the optional transition test separately. It moves a temporary window to a second display when available, then enters and exits native fullscreen on the primary display. Keep the fixture in front. The test checks overlay geometry, stacking and Space membership. It also pauses and resumes borders in fullscreen.

```sh
./tests/run_live_border_test.sh --transitions
```

## Source Code Map

| File | Purpose |
| :--- | :--- |
| `JankyBordersStudio.xcodeproj` | Xcode project defining `JankyBorders Studio`, `borders`, `ColorStyleTests`, and `JankyBordersStudioTests`. |
| `ui/Models.swift` | `ARGBColor`, `ColorStyleConfig`, `BordersConfiguration`, `WindowOverrideConfig`, `BorderPreset`, CLI flag generator, and shell-aware `bordersrc` parser/writer. |
| `ui/DaemonManager.swift` | `BordersAppStore` view model, `proc_pidpath` running-process & Homebrew conflict detector, live Mach IPC dispatcher, bundled `SMAppService` agent & legacy migration manager, Accessibility trust helper, and `CGWindowList` inspector. |
| `ui/SystemColorPickerWell.swift` | `NativeSystemColorWell` (`NSColorWell` wrapper), `SystemColorPanelCoordinator` (`NSColorPanel` alpha bridge), `ARGBColorRowEditor`, and `ColorStyleCardEditor`. |
| `ui/LiveBorderPreviewView.swift` | Interactive dual-window macOS desktop stage with Canvas rendering for per-side 45° miters, diagonal gradients, outer glow, and 60fps smoothstep focus fades. |
| `ui/OptionPanels.swift` | All seven configuration panels (*Colors & Glow*, *Style & Motion*, *Engine & Focus*, *App Filters*, *Window Overrides*, *Presets & Config*, *Daemon & Login*). |
| `ui/JankyBordersApp.swift` | `@main` SwiftUI app entry, `NavigationSplitView` shell, live search filter, keyboard shortcuts, `HelpWindowController`, `AboutStudioView`, `LicenseWindowView`, and AppKit lifecycle delegate. |
| `ui/Assets.xcassets` | macOS `AppIcon.appiconset` (16px – 1024px) compiled by Xcode `actool`. |
| `ui/generate_icon.swift` | CoreGraphics utility script used to render the vector app icon artwork. |
| `ui/com.rhpt.JankyBordersStudio.daemon.v2.plist` | Bundled `SMAppService` agent for the background daemon. The previous plist is retained for migration. |
| `src/borders-Info.plist` | Embedded `__TEXT,__info_plist` metadata for `borders` (`Janky Borders`, `com.rhpt.JankyBordersStudio.daemon`). |
| `src/*` | Merged C99/ObjC `borders` daemon (`v1.9.0` + PRs `#191`–`#219` + macOS 27 modal, lifecycle, and safety fixes). |
| `tests/color_style_test.c` | C unit tests (`ColorStyleTests` target) for color/glow/gradient/per-side parsing, interpolation, layer fallback, modal window filtering, focus lookup, and `apply-to` / `reset-override`. |
| `tests/JankyBordersTests.swift` | XCTest bundle (`JankyBordersStudioTests` target) verifying Swift models, `bordersrc` round-trip serialization, daemon/process helpers, Help windows, bundled license, and executing `ColorStyleTests`. |
| `ui/BordersrcFile.swift` | Startup-file discovery, generated-file recognition, backup, and explicit adoption. |
| `ui/LoginAgentMigration.swift` | Recovery journal, launch-service migration, rollback, and command results. |
| `tests/border_pieces_test.c` | CoreGraphics pixel and strip coverage comparisons. |
| `tests/run_live_border_test.sh` | Builds and runs `tests/live_border_test.m` with an isolated test engine. |
| `AGENT.md` | Build commands and engine architecture notes. |
| `LICENSE` | GNU General Public License v3.0. |

## License, Modification & Source Notice
Based on [JankyBorders](https://github.com/FelixKratz/JankyBorders) by Felix Kratz and upstream pull request contributors. Modified and extended by RHPT (November 2026) as **JankyBorders Studio**. Licensed under the GNU General Public
License v3.0 ([LICENSE](LICENSE)). This program comes with **ABSOLUTELY NO WARRANTY**; you may redistribute and/or modify it under the terms of the GPL v3.0. Corresponding source code is available at
[https://github.com/tsuliwaensis/JankyBordersStudio](https://github.com/tsuliwaensis/JankyBordersStudio).
