# Mainline Shell — Wayland development preview

Mainline Shell reuses the C renderer, visual components, themes, glass shaders,
file browser/editor and PTY model from Mainline Recovery. It is a new user
session target in the same source tree. The recovery image remains a separate
build target.

The migration register covers 101 screens. It identifies 13 reusable pages,
28 pages that need desktop adapters and 60 maintenance screens. Each entry
tracks the available desktop evidence. [Component register](../docs/mainline-shell-components.json)

## Desktop features in the working tree

- A real `xdg-shell` client for testing inside an existing Wayland desktop and a
  `wlr-layer-shell` desktop surface for the separate session.
- Frame callbacks, three released-before-reuse SHM buffers, configure/resize,
  pointer, touch, wheel, xkbcommon keyboard layout/compose/repeat and clean exit.
- The existing renderer and public Graphite, Daylight, Aurora and AMOLED themes.
  The existing surfaceless EGL/GLES helper runs without recovery DRM or module
  setup. GPU output currently reaches Wayland through a CPU-visible SHM copy.
- A searchable, paginated XDG application launcher using GIO. Desktop `Exec=` is not parsed
  as shell code by this project.
- Real external-window listing, activation and closing on compositors that
  implement `wlr-foreign-toplevel-management`, with stable window IDs.
- XDG user preferences, a separate user runtime, and no root requirement.
- The existing file browser, text editor, search/sort controls and basic file
  operations backed by Home, the system tree (read-only), and mounted user
  media. Volume/entry identities and stale text checks remain explicit.
- The existing terminal UI and supervisor, now with `--mode desktop`: current
  user shell, private IPC, bounded output ring, PTY resize and descendant
  cleanup, without a recovery storage lease.
- The shared photo viewer decodes files from the selected directory, supports
  zoom and rotation and saves an image as wallpaper. The theme editor and
  importer use the current user's XDG configuration. The shared Player
  opens local media through FFmpeg and the shade controls MPRIS players.
- Quick Settings reads NetworkManager, BlueZ, UPower and WirePlumber state and
  sends supported control changes to the corresponding service. The file
  browser uses UDisks2 for removable volumes.
- Optional session locking through the installed compositor-aware `swaylock`.
  The recovery password screen is not presented as a secure desktop lock.
- An isolated Sway session entry and native package recipes for DEB, RPM and
  pacman. Installation adds a selectable session; it does not change the
  existing login choice.

The dedicated session provides a system keyboard through Squeekboard or wvkbd.
The shared editor exchanges UTF-8 through the Wayland clipboard. Existing internal
recent-page cards and external toplevel windows are different data sources.

## Native packages

The 0.1.0 preview is available through signed APT, DNF and pacman channels.
The readiness matrix identifies the tested targets and the capabilities added
after that release. [Installation instructions](https://github.com/Dodaskot/mainline-recovery/tree/mainline-shell-packages) · [Verification matrix](../docs/mainline-shell-readiness.uk.md)

## Build and run

See [package documentation](../packaging/mainline-shell/README.md) for native
build dependencies, package names, session controls and release provenance.

```fish
make -C ui wayland
set -lx MAINLINE_SHELL_LIBDIR "$PWD/shell"
set -lx MAINLINE_SHELL_HELPER "$PWD/shell/desktop.py"
./ui/mainline-shell --wayland --terminal-helper "$PWD/terminal.py" --gpu "$PWD/ui/mainline-shell-glass-gpu"
```

Run from an existing **unprivileged Wayland session**. Do not pass `--device`,
`--fixture-root`, `--allow-power-actions` or framebuffer/evdev paths to the
shell. These are recovery controls and are rejected by the desktop target.
The ordinary `make -C ui` recovery target retains its existing device mode.

After installing a matching native package, `mainline-shell` opens the desktop
preview. Select **Mainline Shell (Development)** at the login screen for the
separate session. Touch navigation between Home and external applications is
provided by the session's workspace bar while global mobile gestures are
being integrated.

## System integration still required

NetworkManager, system BlueZ, PipeWire/WirePlumber/MPRIS, UPower/logind,
UDisks2/Polkit, sensor-proxy and timedated need adapters that drive the existing
widgets. Current network/Bluetooth/sound settings shortcuts open installed
system tools. They are not a claim that the original recovery radio/audio
backend is desktop-compatible.

A complete mobile shell also needs notifications/history/DND, clipboard and
selection, portals, a system input method/keyboard, secure custom lock-screen
integration, application search/icons/thumbnails, global gestures, responsive
landscape/fractional scaling and accessibility. Calls/SMS/camera/GPS depend on
separate applications and hardware support. This UI port does not implement a
modem driver or make a device's missing hardware features work.

The first presentation path intentionally keeps the existing renderer intact.
Removing SHM copies through EGL or DMA-BUF, compositor frame feedback,
background-idle power policy and measurements on the A22x Linux session remain
required before claiming mobile performance. The previous recovery shader
optimization is not a measurement of this new Wayland session.

## Evidence and retained functionality

- [Full recovery UI audit](../docs/mainline-shell-ui-audit.uk.md)
- [Machine-readable screen register](../docs/mainline-shell-components.json)
- [Service tests](tests/test_services.py)
- [Package recipes and CI](../packaging/mainline-shell/README.md)

Code presence, host tests, compositor smoke tests and device qualification are
reported separately. A successful package build does not qualify every feature
on that distribution or on the phone.
