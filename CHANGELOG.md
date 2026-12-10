# Changelog

All notable changes to borders are recorded here, following Keep a Changelog.

## [Unreleased]

<!-- pre-versioning -->

## 1.0.0 - 2023-11-02

### Changed

- Create LICENSE
- initial push

## 1.0.1 - 2023-11-02

### Changed

- better tracing performance (#1)
- remove event_watcher for all events
- add disclaimer for windows prior to launching the borders process
- add details how to bootstrap the process

## 1.0.2 - 2023-11-02

### Changed

- #2 janky way to draw border for existing windows (#5)
- more robust install command

## 1.0.3 - 2023-11-03

### Changed

- fix obscure bug (#6)
- cleanup

## 1.1.0 - 2023-11-03

### Changed

- Use hashtable for storage (#7)
- properly handle hidden windows on startup
- ..

## 1.1.1 - 2023-11-03

### Changed

- fix instant abort

## 1.2.0 - 2023-11-04

### Changed

- add note for man pages in README
- add man page
- add client-server capabilities throug mach ipc
- ..
- improve parsing (make it independent on position)
- add note about square borders only being available on current master
- add style option for square borders (#11)
- imply cause in message on lock-file acquire fail
- #4 add lockfile (#12)
- only print event details in debug binary
- cleanup

## 1.2.1 - 2023-11-08

### Changed

- timing problems
- implement proper consistency check on space change
- only consider windows on the active display for front window (#14)
- update window focus on any window destroy or create event
- fix quirks with window focus when no window is focused (#4)
- refactoring, properly handle minimized windows and native-fullscreen windows

## 1.2.2 - 2023-11-09

### Changed

- fix border deactivate on attached window creation
- better screenshot
- add screenshot to README

## 1.2.3 - 2023-11-11

### Changed

- only consider suitable windows for front window (#16)
- minimal overlap
- ..
- improve border rendering (dont render overlap below window)
- typo in man page

## 1.2.4 - 2023-11-11

### Changed

- ..
- ..

## 1.2.5 - 2023-11-16

### Changed

- protect against windows which break the rounded rect
- update docs
- window query function signature

## 1.3.0 - 2023-11-28

### Added

- feat: Add gradient borders (#22)

### Changed

- add help option to binary
- add version argument to binary
- fix trbl gradient being flipped
- update docs and readme for v1.3.0
- execute config file if invoked without arguments (#17)
- add hidpi option (#24)
- update bootstrap command
- disable border shadow (#23)
- cleanup
- disable border if the target window is too small

## 1.3.1 - 2023-12-13

### Changed

- push version to 1.3.1
- update README
- update README
- update docs
- ..
- add blacklist hashtable (#26)
- add color argument glow (#32)
- more modular argument parser
- use onscreen window bounds for border
- default to inactive window borders being transparent
- improve README
- improve README

## 1.3.2 - 2023-12-20

### Changed

- push version to 1.3.2
- dont order windows if space is not actually shown (#39)
- ..
- fix typos

## 1.3.3 - 2023-12-25

### Changed

- push version to 1.3.3
- update docs
- print chmod failure in all modes
- add error message if config file could not be made executable (#43)
- add whitelist (#41)

## 1.4.0 - 2024-01-25

### Changed

- push version to 1.4.0
- slight hack to get the sub level of a window
- fix SubLevel and add note for future considerations
- cleanup
- make the borders transparent to mouse events
- make border square on the inside if order=above and width=8.0 and up (#44)
- add experimental option for border ordering (#37)

## 1.4.1 - 2024-01-31

### Changed

- push version to 1.4.1
- improve window focus detection
- add proper checking for connection message as well
- proper checking of the window server message

## 1.4.2 - 2024-02-06

### Changed

- push version to 1.4.2
- fix memory leak
- ignore all windows with an the attached window tag bit set (#55)

## 1.5.0 - 2024-02-10

### Changed

- push version to 1.5.0
- update docs for new version
- ..
- attach display link only to proxy window display
- concatenate proxy transforms
- ..
- dont draw background twice
- try to perform frame as late as possible
- ...
- poc
- disable window on creation if proxy was created before we known of window
- improve yabai animation handling as suggested in #62
- hide border during yabai window animations (needs yabai update) (#62)
- limit blur radius for performance reasons
- switch background drawing with alpha channel
- add background_color property (#48)
- cleanup
- Feat: Add backgrounds and blur radius (#60)
- add donation button
- proper connection message structure

## 1.5.1 - 2024-02-20

### Changed

- push version to 1.5.1
- cleanup
- cleanup
- enable overriding ax_focus option on startup
- optionally expose window focus through AX api for compatibility with certain yabai features (#66)
- ..
- ..
- ..
- better handling of sticky windows (#67)

## 1.6.0 - 2024-03-14

### Changed

- push version to 1.6.0
- .
- ..
- cleanup
- avoid sleeping on the main thread
- update coalescing conditions
- improve connection management
- bundle coalescing data in event buffer
- improve proxy begin latency
- update yabai integration data format
- use main connection for all operations
- further improve coalescing
- ..
- improve coalescing logic
- ..
- use border/proxy connection in proxy handling
- memory safety or whatever
- cleanup cid mess
- ..
- refactor the border_draw function to be more intuitive
- only access global settings from main thread and make border settings overridable on a per border basis (preparation for #57)
- improve event coalescing and use QLIMIT 1 for yabai port to eliminate flickering
- move proxy message handling to separate port
- transactional border update and move-resize event coalescing to avoid flicker
- ..
- lock the border mutex for all operations to keep the SLSWMBridge from segfaulting
- fix memory problems
- create proxy window on main thread to avoid the SLSWMBridge to segfault
- limit blur radius to 25 for performance reasons
- parallelize the update calls if possible; handle yabai proxy messages async (#62)
- reduce proxy end order flicker by making the transformed managed border visible before re-rendering it
- remove proxy lookup table due to new proxy book keeping design (#62)
- improve yabai animation integration (#62)
- refactoring
- fix borders being always below yabai window proxies during animations (#62)
- new yabai animation integration
- prepare event message passing
- formatting
- only use ko-fi for donations
- update docs

## 1.7.0 - 2024-11-18

### Changed

- push version to 1.7.0
- use window close event as redundancy
- ignore CVDisplayLink messages
- formattin
- add: Bootstrap with AeroSpace section
- improve window specific properties (#57)
- fix occasional flashing when resizing windows
- flush window content region after redraw
- transaction cleanup
- return early from event handler if we own the window
- remove background blur radius feature because of performance issues (#78)
- expose per window border config (#57)
- signal handlers

## 1.8.0 - 2025-09-14

### Changed

- macOS 26 fixes
- adapt sublevel message handling for macOS 26
- automatically adapt corner radius for macOS 26 (#160)
- fix for border not resizing properly on macOS 26 (#160)
- fix problems with logout (#118)
- properly order proxy windows
- defer window destroy
- change transaction mode

## 1.8.1 - 2025-09-18

### Changed

- push version to 1.8.1
- update docs
- add style 'uniform' to have an outer corner radius of 9.0 on all windows instead of the inconsistent corner radii
- always stop the proxy animation on proxy end message

## 1.8.2 - 2025-09-18

### Changed

- push version to 1.8.2
- properly fix SubLevel handling for macOS 26

## 1.8.3 - 2025-09-18

### Changed

- push version to 1.8.3
- fix typo

## 1.8.4 - 2025-09-24

### Changed

- push version to 1.8.4
- use dlsym to link radii function to avoid upgrade issues

## 1.9.0 - 2026-05-14

### Changed

- push version to 1.9.0
- fix flickering on window resize

### Fixed

- fix: ignore windows that ignore window cycling (#178)

## 2.0.0 - 2026-12-01

### Added

- feat: fade_duration transition support
- feat: Mission Control border hiding
- feat: dim inactive windows in foreground
- feat: animate windows losing focus
- feat: add none border style
- feat: add active-only border mode
- feat: add yabai window state colors
- feat: add native border shimmer
- feat: add border toggle command
- feat: support inside-window borders
- feat: keep borders visible during space switches
- feat: add per-edge border colors
- feat: add independently styled double borders
- feat: add configurable window backgrounds and blur
- feat(animation): add border focus-change animation with fade, ramp, slide, and pulse modes

### Changed

- test: delete dead focus/space recovery headers and their tests
- Hide borders while Mission Control is open
- test: align suite with testing standards
- better mission control border hiding contd.
- better misson control border hiding
- test: add focus/space recovery tests + config execution test
- codex audit and fix
- render borders with CoreAnimation layers; nine-slice CG fallback
- coalesce focus and space-change timers
- Revert "feat: keep borders visible during space switches"
- Revert "fix: avoid off-space border creation for persistence"
- Revert "fix: keep blur off persistent neighbouring borders"
- Revert "fix: retain persistent borders through yabai space hides"
- Revert "fix: reconcile borders to adjacent spaces"
- Revert "fix: isolate persistent border blur in companion host"
- Revert "fix: contain border-host blur below windows"
- fix stray bracket
- WIP: merge background-blur changes (excluding .plist)
- add combined glow and gradient border styles

### Fixed

- fix: read window corner radius as float64 for macOS 27
- fix: symmetric focus teardown - all border_update calls now sync (false)
- fix: merge fallout - invisible background+blur, new-window flash, yabai swap slide
- fix: isolate persistent border blur in companion host
- fix: reconcile borders to adjacent spaces
- fix: retain persistent borders through yabai space hides
- fix: keep blur off persistent neighbouring borders
- fix: avoid off-space border creation for persistence
- fix: use precise clock for shimmer colors
- fix: start shimmer redraws from startup config
- fix: map multi colors to border edges
- fix: restore auto background host mapping
- fix: contain border-host blur below windows
- fix: contain below-order blur in companion
- fix: resolve focus before autoraise border ordering
- fix: refresh border space before placement
- fix: order out stale background companions
- fix: keep blur companion ordered on focus
- fix: move borders with windows across spaces
- fix: retain borders through debounce window
- fix: debounce border redraws during space changes
- fix: square borders for nearly square windows
- fix(animation): handle slide bounds failures
- fix(animation): normalize interrupted focus state
- fix(animation): stabilize focus transitions and easing
- fix: harden combined glow gradient rendering

## 2.0.1 - 2026-12-01

### Added

- feat(filters): match blacklist and whitelist by window title regex

### Changed

- docs(filters): note the accessibility requirement for title rules

### Fixed

- fix(filters): skip title rules when accessibility is unavailable

## 2.1.0 - 2026-12-02

### Added

- feat(windows): let single-window hiding work with active-only
- feat(build): install the checkout as a LaunchAgent
- feat(border): add adaptive color and per-display positioning
- feat(glow): trace gradient glow colors

### Changed

- ci(release): keep adaptive color in release builds
- docs: document the new border features
- ci(release): store no filename in the arch archives

### Fixed

- fix(render): apply adaptive and auto styles in the CG path
- fix(events): parse packed window spawn payloads

## 2.1.1 - 2026-12-02

### Fixed

- fix(windows): keep single-window borders hidden in active-only mode

## 2.1.2 - 2026-12-02

### Added

- feat(gradient): support multi-stop angles and gradient animations
- feat(filters): match apps case-insensitively and by display name

### Changed

- docs: point Homebrew users at the brew service

### Fixed

- fix(config): give launchd a usable PATH for the config rc
- fix(gradient): animate every double-border layer
- fix(render): keep inside borders at the window edge

## 2.1.3 - 2026-12-02

### Fixed

- fix(service): fall back when ax_focus lacks accessibility

## 2.1.4 - 2026-12-02

### Fixed

- fix(windows): hide single-window borders before first draw
