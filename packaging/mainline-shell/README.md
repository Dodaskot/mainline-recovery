# Mainline Shell 0.1 — development preview

This is the existing Mainline Recovery interface adapted for a normal user
Wayland session. The renderer, themes, glass effects, text, controls and
internal application interfaces are reused. The separate Sway session
provides window management for external applications.

It is not yet a complete Plasma Mobile or Android replacement. In particular,
a recovery lock screen is not a verified Wayland session lock. See the UI
audit and capability matrix shipped in this directory.

## Start

`mainline-shell` opens a window in an existing Wayland desktop.
The **Mainline Shell (Development)** entry in your login screen starts the
separate session. Installing the package adds that entry; it does not select
it, change automatic login, or replace your current desktop.

The development session has a bottom workspace bar: **Home** shows the shell,
and **Apps** shows external applications. Keyboard shortcuts are **Super+H**
(Home), **Super+A** (Apps), **Super+Tab** (next application),
**Super+Shift+Tab** (previous), **Super+F** (fullscreen), and **Super+Return**
(an external Foot terminal, if installed). A fullscreen application can hide
the bar; **Super+F** returns it to the normal layout.

## Package formats and installation

A matching, built package can be installed with:

```sh
sudo apt install ./mainline-shell_VERSION_ARCH.deb
sudo pacman -U ./mainline-shell-VERSION-ARCH.pkg.tar.zst
sudo dnf install ./mainline-shell-VERSION.ARCH.rpm
```

These show the native package-manager syntax. Use the actual file name of a
release asset for your distribution and architecture. A file built on
Arch is not a Debian or Fedora binary merely because it was rewrapped.

There is currently no Mainline Shell APT/DNF/pacman repository configured by
this project and no claim that `apt install mainline-shell` or
`pacman -S mainline-shell` works from default distribution repositories.
The AUR recipe in `aur/` is prepared for `mainline-shell-git`; it is not
published to AUR by being present on GitHub, so `yay -S mainline-shell-git`
must not be advertised as available until the AUR publication is verified.

## Build and stage

Development dependencies:

- Debian/Ubuntu/Mobian: build-essential, pkg-config, libwayland-dev,
  libxkbcommon-dev, libdrm-dev, wayland-protocols; packaging also needs debhelper and dpkg-dev.
- Fedora: gcc, make, pkgconf-pkg-config, wayland-devel, libxkbcommon-devel,
  libdrm-devel, wayland-protocols-devel; packaging also needs rpm-build.
- Arch/Manjaro: base-devel, wayland, libxkbcommon, wayland-protocols, libdrm, python.

```sh
make -C ui wayland
sh packaging/mainline-shell/stage.sh "$PWD/out/stage"
python3 packaging/mainline-shell/source-archive.py "$PWD/out"
sh packaging/mainline-shell/build-package.sh "$PWD/out"
```

The staging command requires an explicit staging root and never installs into
the running host. The last command builds the native package for the current
distribution. It does not install build dependencies or the resulting package.
Build ARM64 packages in an ARM64 target distribution. CI builds each target
against its own libraries.

Binary packages contain only the desktop helpers, renderer, GPU helper,
session files and notices. No firmware, recovery image, partition writer or
recovery root service is installed. The GPU helper uses the target
distribution's EGL/GLES/Mesa libraries. Application discovery and launch use
GIO through the distribution's Python GObject package (python3-gi on Debian
families, python3-gobject on Fedora, python-gobject on Arch).

## Distribution scope

The recovery catalogue contains Debian 13, Ubuntu 24.04 and 26.04, Fedora 45,
Arch Linux ARM, Manjaro ARM Minimal/Phosh/Plasma, and Mobian 13 Phosh/Plasma.
The defined native package targets are:

| Target | Build userspace | Architectures |
| --- | --- | --- |
| Debian 13 | Debian trixie | amd64, arm64 |
| Mobian 13 | Debian trixie base | arm64 |
| Ubuntu 24.04 | Ubuntu 24.04 | amd64, arm64 |
| Ubuntu 26.04 | Ubuntu 26.04 | arm64 |
| Fedora 45 | Fedora 45 | amd64, arm64 |
| Arch Linux | Arch rolling | amd64 |
| Arch Linux ARM | Arch Linux ARM aarch64 | arm64 |
| Manjaro ARM | Manjaro ARM aarch64 | arm64 |

Release assets become available only after successful native package builds,
container installation checks and the separate regression gate. The Mobian
label uses Debian 13's userspace; it does not certify Mobian hardware, modem
or session integration. Catalogue availability and successful package builds
are separate from testing the shell on the actual device.

The README also records a prior imported postmarketOS image. It is not a
catalogue entry; generic Alpine/OpenRC or APK packaging is not implemented
by this preview. Existing zypper mappings for recovery provisioning likewise
do not establish an openSUSE qualification for Mainline Shell.

## Package repositories and updates

A future named-package repository requires hosted metadata and signing:
APT Packages/Release/InRelease, pacman repository databases and package
signatures, or DNF repodata and RPM signatures. GitHub source publication
alone provides none of these. CI publishes a clearly marked prerelease with
native package files only after
all required native builds and the separate desktop-policy/input regression
job succeed. The regression job exercises the real user PTY, staged file
transactions and Wayland input callbacks without connecting to a compositor
or opening devices. The initial publication of the feature branch
is a release request. Later branch commits publish only when their commit
message contains `[shell-release]`; ordinary changes run build checks. Explicit
`shell-v*` tags and manual dispatch with `publish=true` can also request a
prerelease. Branch release tags include the source version and commit prefix,
for example `shell-v0.1.0-preview-1234abcd`. Existing release assets are never
replaced. Package-manager repositories and AUR remain separate publication work.
