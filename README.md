<div align="center">

  <h1>JankyBorders</h1>

  <p><b>Window borders for macOS that keep up with your windows.</b></p>

  <p>
    Double outlines, gradients, glow, focus animations, blurred backgrounds,<br/>
    shimmer, yabai state colors, and inside-window borders.<br/>
    No accessibility API. Built on the window server.
  </p>

<p>
  <a href="https://github.com/wiggly-sheets/JankyBorders/actions/workflows/ci.yml"><img src="https://img.shields.io/github/actions/workflow/status/wiggly-sheets/JankyBorders/ci.yml?branch=main&label=build" alt="Build status" /></a>
  <a href="https://github.com/wiggly-sheets/JankyBorders/blob/main/LICENSE"><img src="https://img.shields.io/github/license/wiggly-sheets/JankyBorders?color=blue" alt="License: GPL-3.0" /></a>
  <a href="https://github.com/wiggly-sheets/JankyBorders/releases/latest"><img src="https://img.shields.io/github/v/release/wiggly-sheets/JankyBorders?label=latest&color=red" alt="Latest release" /></a>
  <a href="https://github.com/wiggly-sheets/JankyBorders/releases"><img src="https://img.shields.io/github/downloads/wiggly-sheets/JankyBorders/total?label=downloads&color=orange" alt="Total downloads" /></a>
  <a href="https://github.com/wiggly-sheets/JankyBorders/stargazers"><img src="https://img.shields.io/github/stars/wiggly-sheets/JankyBorders?color=yellow" alt="GitHub stars" /></a>
</p>

  <p>
    <a href="https://github.com/wiggly-sheets/JankyBorders/releases/latest"><b>Download</b></a>
    &nbsp;·&nbsp;
    <a href="#installation">Install guide</a>
    &nbsp;·&nbsp;
    <a href="#build-from-source">Build from source</a>
    &nbsp;·&nbsp;
    <a href="#features">Features</a>
  </p>

  <img src="images/screenshot.png" width="720" alt="JankyBorders drawing borders around tiled windows" />

</div>

---

JankyBorders draws a colored outline around the focused window, and optionally around every other window, by talking to the macOS window server directly. It does not use the accessibility API, so it stays out of the way of the window manager and costs almost nothing when nothing moves.

> [!NOTE]
> This is the wiggly-sheets fork of [FelixKratz/JankyBorders](https://github.com/FelixKratz/JankyBorders). It keeps the upstream configuration syntax and adds the features described below. Version 2.0.0 is the first release of this fork.

Every border setting can be changed at runtime by running `borders` again with new arguments. A running instance picks up the new values; nothing restarts and no window is recreated unless the option requires it.

---

## Features

### What is new in this fork

- Double borders with independent outer and inner color styles and a configurable gap
- Gradient, glow, and glow-on-gradient rendering, including per-edge `multi(...)` and comma-separated side colors
- Outward spacing with `gap=<float>` between a window and its border
- Focus animations, inactive animations, shimmer, fade, and pulse
- Focus-aware window backgrounds, blur, and a CoreAnimation renderer with a CoreGraphics fallback
- `position=inside` and `position=auto` for edge-to-edge and display-touching windows
- Adaptive corners that stay square when macOS reports a radius of 0 or 1
- Application and window-title filters, `active_only`, sticky-window following, and per-window `apply-to` overrides
- Hide borders in Mission Control, on single-window Spaces, and while yabai moves windows
- Adaptive border color sampled from the pixels behind each edge
- Faster redraws: coalesced resizes, one shared fade ticker, cached Space visibility, and released backing stores for hidden borders
- A `make install-service` LaunchAgent for builds from source

### Borders

- Solid `0xAARRGGBB` colors with independent active and inactive colors
- `style=round` (follows the detected window radius), `style=uniform` (fixed radius), `style=square`, or `style=none`
- `position=inside` draws within the window bounds, so maximized and edge-to-edge windows keep a visible border
- `position=auto` draws outside, except on display-touching edges where the border moves inside
- `gap=<float>` leaves transparent space between the window and an outside border
- `active_only=on` borders only the focused window and saves backing surfaces
- `hide_single_window=on` hides borders on a Space until it holds more than one window
- `toggle=on` hides every border without losing the current colors or widths
- `apply-to=<window-id>` changes one window at a time from a script
- Adaptive corners: a detected radius of `0` or `1` stays perfectly square across both layers
- `blacklist` / `whitelist` filter by application, optionally with a window-title regex (`whitelist="kitty:^Work"`)

### Double borders

Draw two independent outlines with `double(outer,inner)`:

```bash
borders \
  'active_color=double(glow(gradient(top_left=0xffff2d55,bottom_right=0xffffcc00)),glow(0xffffffff))' \
  'inactive_color=double(gradient(top_right=0xff2c2c2e,bottom_left=0xff636366),0xff8e8e93)' \
  'width=double(4.0,2.0)' \
  double_gap=1.0
```

`double_gap` leaves transparent space between the layers. Each layer accepts any color style. `pulse` scales both layers together and keeps the gap; `ramp` runs each glow layer independently.

### Gradients and glow

- `gradient(top_left=...,top_right=...,bottom_left=...,bottom_right=...)` blends colors across the border
- `gradient(angle=45,0xAARRGGBB,0xAARRGGBB@0.5,...)` takes any angle and up to 16 stops; `@position` is optional
- `animate(gradient(...),spin,4)` rotates the angle, `cycle` shifts the hues; the last value is seconds per turn
- `glow(color)` adds an outer glow
- `multi(left=...,top=...,right=...,bottom=...)` colors every edge separately
- `0xff0000,0x0000ff` colors top and bottom; four comma-separated colors set top, right, bottom, and left. Omitted sides stay transparent, and `glow(...)` accepts the same list
- `glow(gradient(...))` glows in the border's own gradient colors, not one blended average

### Adaptive color

`adaptive_color=active` samples the pixels behind the focused window — the
display is captured with that window excluded — and picks black or white for
each edge. `adaptive_color=focus` picks one accent color for the whole border
instead. Parts of the frame outside the display are not sampled, so those edges
keep the fallback color; if no display intersects the window, sampling falls
back to the window's own pixels. The sample is taken when focus, size, or Space
changes, with debouncing and a retry for transient capture failures.

```bash
borders adaptive_color=active
borders adaptive_color=focus
```

Adaptive color needs Screen Recording permission for the terminal or service
that runs `borders`. It applies to the focused border only, disables glow while
active, does not apply to `apply-to` overrides, and has no effect on double
borders.

### Focus animations

```bash
borders animation=fade,slide animation_duration=0.35 animation_easing=ease_out_expo
```

- `fade` fades the new border in
- `ramp` grows the glow from zero to full
- `slide` moves the border from the previously focused window
- `pulse` briefly expands the border, more for thin borders than thick ones
- `inactive_animation=` animates a window as it loses focus

Modes are comma-separated and run together. `animation_duration` accepts 0.01 to 60 seconds (default 0.25). `animation_easing` applies to slide: `linear`, `ease_in_expo`, `ease_out_expo`, `ease_in_out_expo`. Focus changes made while the primary mouse button is held skip the animation.

### Background fill and blur

```bash
borders background_color=0x80000000 blur_radius=20
```

- Fill and blur can apply to all windows or only to active or inactive ones
- `background_host=auto|border|companion` chooses which overlay window owns them
- `inactive_foreground=on` moves the inactive fill and blur above inactive windows, which dims them
- Blur uses a private macOS API and is capped at 50 points; `0` disables it
- Hidden and minimized targets release their companion layers after a grace period

### Shimmer

```bash
borders shimmer=0xffff0000,0xffffff00,0xff00ff00 shimmer_duration=3 shimmer_fps=30
```

A native replacement for janky-shimmer. `inactive_shimmer=` takes its own palette. Palettes hold 2 to 16 solid colors. `shimmer_duration` is the time between adjacent colors (default 3, range 1/120 to 3600 seconds) and `shimmer_fps` is the redraw rate (default 30, range 0.1 to 120).

### yabai state colors

```bash
borders stack_color=0xffff00ff floating_color=0xffff9500 bsp_color=0xff00d4ff
borders apply-to="$YABAI_WINDOW_ID" state=stack
```

States are `stack`, `floating`, `bsp`, and `none`. State colors override normal and shimmer colors for that window, so a yabai signal is enough: no polling.

### Rendering

- `renderer=layer` (default) draws through CoreAnimation and needs no backing store
- `renderer=cg` falls back to CoreGraphics, and is used automatically where layer rendering is unavailable
- Mission Control and Exposé hide borders instead of letting them fly around with the thumbnails
- Coalesced focus and Space timers keep rapid Space switching cheap
- `hidpi=on` renders at native Retina resolution
- `ax_focus=on` resolves focus through the accessibility API when another tool rewrites window properties

---

## Installation

### Install with Homebrew

```bash
brew install wiggly-sheets/homebrew-tap/borders
```

This taps the repository and installs the latest release in one step. Homebrew checks the download against the published SHA-256 for you.

### Install manually

1. Download the build for your Mac from the [latest release](https://github.com/wiggly-sheets/JankyBorders/releases/latest): `borders-2.0.1-arm64-macos.gz` for Apple Silicon, `borders-2.0.1-x86_64-macos.gz` for Intel.
2. Verify it against `checksums.txt` from the same release:

```bash
shasum -a 256 -c checksums.txt
```

3. Unpack and install (the arm64 build is shown; use the x86_64 one on Intel):

```bash
gunzip borders-2.0.1-arm64-macos.gz
chmod +x borders-2.0.1-arm64-macos
sudo mv borders-2.0.1-arm64-macos /usr/local/bin/borders
```

> [!TIP]
> A binary downloaded through a browser carries the quarantine flag. If macOS refuses to run it, clear the flag with `xattr -d com.apple.quarantine /usr/local/bin/borders`. Homebrew installs never need this.

### Start it with your window manager

For yabai, add a line to `~/.yabairc`:

```bash
borders active_color=0xffe1e3e4 inactive_color=0xff494d64 width=5.0 &
```

For AeroSpace, add to `aerospace.toml`:

```toml
after-startup-command = [
  'exec-and-forget borders active_color=0xffe1e3e4 inactive_color=0xff494d64 width=5.0'
]
```

Or run it as a background service:

```bash
brew services start borders
```

The Homebrew formula ships the service definition. A checkout instead installs its own LaunchAgent with `make install-service`.

### Use a configuration file

Start `borders` with no arguments and it reads `~/.config/borders/bordersrc` with `/bin/sh`. The file does not need to be executable.

```bash
#!/bin/sh

borders \
	style=round \
	width=6.0 \
	hidpi=off \
	active_color=0xffe2e2e3 \
	inactive_color=0xff414550 \
	animation=fade,slide \
	animation_duration=0.25 \
	animation_easing=ease_out_expo
```

### Change settings at runtime

Run `borders` again with any option and the running instance adopts it:

```bash
borders active_color=0xffff2d55 width=4.0
```

---

## Updating

```bash
brew upgrade borders
```

For a manual install, download the new archive, replace the binary, and restart the process. A running instance picks up new settings from arguments, but a new build needs a restart.

---

## Build from source

```bash
git clone https://github.com/wiggly-sheets/JankyBorders.git
cd JankyBorders
make
```

The binary lands at `bin/borders`. Run it from there, or install it:

```bash
sudo install -m 755 bin/borders /usr/local/bin/borders
```

Other targets:

```bash
make debug    # -O0 build with DEBUG defined
make check    # compile with -Wall -Wextra, syntax only
make test     # build and run the test suite
make asan     # run the test suite under ASan and UBSan
make clean

# Run the checkout as a per-user LaunchAgent (development only;
# Homebrew installs use `brew services start borders`)
make install-service
make update-service
make service-status
make uninstall-service
```

The release asset is built with both architectures:

```bash
make CFLAGS="-std=c99 -O3 -g -arch arm64 -arch x86_64"
```

### Build troubleshooting

If the build fails with `unknown type name 'CFAttributedStringRef'` or an error mentioning `CF_BRIDGED_MUTABLE_TYPE(NSMutableString)`, an LLVM `clang` is shadowing Apple's compiler. Check that `which clang` prints `/usr/bin/clang`; if Homebrew `llvm` is installed, remove it with `brew uninstall llvm`.

---

## Requirements

- macOS 14.0 (Sonoma) or later
- Xcode command line tools to build from source
- No accessibility permission for normal operation; `ax_focus=on` uses one when granted
- yabai or AeroSpace are optional; JankyBorders works without either

---

## Documentation

- `man borders` after installing the man page, or read [docs/borders.1.scd](docs/borders.1.scd) in this repository
- [all-options-reference.md](all-options-reference.md) documents every option, including ones the man page does not cover yet
- `borders --version` and `borders --help` print version information and a pointer to the man page

---

## License

JankyBorders is released under the [GNU General Public License v3.0](LICENSE), the same license as upstream.

---

## Support

Upstream JankyBorders is written and maintained by [Felix Kratz](https://github.com/FelixKratz). If this fork is useful, consider supporting the original project through [felixkratz.com](https://felixkratz.com).

<div align="center">

<a href="https://github.com/wiggly-sheets/JankyBorders"><img src="https://img.shields.io/badge/GitHub-wiggly--sheets-181717?style=flat&logo=github&logoColor=white" alt="GitHub" /></a>

</div>
