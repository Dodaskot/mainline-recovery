Name:           mainline-shell
Version:        0.1.7
Release:        1%{?dist}
Summary:        Recovery UI adapted to Wayland (development preview)
License:        MIT AND OFL-1.1 AND Apache-2.0 AND Bitstream-Vera
URL:            https://github.com/Dodaskot/mainline-recovery
Source0:        mainline-shell-%{version}.tar.xz
BuildRequires:  pkgconfig(gtk-layer-shell-0) pkgconfig(gtk+-3.0) pkgconfig(pangocairo) pkgconfig(atk-bridge-2.0)
BuildRequires:  gcc
BuildRequires:  make
BuildRequires:  pkgconfig(libavformat) pkgconfig(libavcodec) pkgconfig(libavutil) pkgconfig(libswscale) pkgconfig(libswresample) pkgconfig(alsa)
BuildRequires:  pkgconfig(wayland-client)
BuildRequires:  pkgconfig(xkbcommon)
BuildRequires:  pkgconfig(libdrm)
BuildRequires:  wayland-protocols-devel
BuildRequires:  python3
Requires:       at-spi2-core
Requires:       python3
Requires:       python3-gobject
Requires:       /usr/bin/gio
Requires:       /usr/bin/dbus-run-session
Requires:       sway
Requires:       swayidle
Requires:       swaylock
Requires:       zstd
Requires:       wl-clipboard
Requires:       webkit2gtk4.1
Requires:       python3-gobject-base
Requires:       python3-cairo
Requires:       gtk3
Requires:       gtk-layer-shell
Requires:       libglvnd-egl
Requires:       libglvnd-gles
Recommends:     mesa-dri-drivers
Recommends:     udisks2
Recommends:     upower
Recommends:     iio-sensor-proxy
Recommends:     polkit-kde
Recommends:     xdg-desktop-portal-gtk
Recommends:     xdg-desktop-portal-wlr
Recommends:     foot
Suggests:       gtklock >= 4
Suggests:       NetworkManager-wifi
Suggests:       bluez
Suggests:       pipewire-alsa
Suggests:       wireplumber

%description
Reuses Mainline Recovery's drawing code, themes and widgets in an ordinary
user Wayland session. Includes a separate Sway session entry. This is a
development preview, not a feature-complete mobile environment. Recovery
flashing and disk-formatting services are not installed.

%prep
%autosetup

%build
%make_build -C ui wayland

%check
./ui/mainline-shell --help

%install
sh packaging/mainline-shell/stage.sh "%{buildroot}" /usr

%files
%{_bindir}/mainline-shell
%{_bindir}/mainline-shell-session
/usr/lib/mainline-shell/
%{_datadir}/mainline-shell/
%{_datadir}/xdg-desktop-portal/mainline-portals.conf
%{_datadir}/applications/org.dodaskot.MainlineShell.desktop
%{_datadir}/wayland-sessions/mainline-shell.desktop
%{_datadir}/icons/hicolor/scalable/apps/mainline-shell.svg
%{_datadir}/doc/mainline-shell/
%license %{_datadir}/licenses/mainline-shell/

%changelog
* Wed Dec 02 2026 Dodaskot <86083703+Dodaskot@users.noreply.github.com> - 0.1.7-1
- Filter idle IIO noise and keep configured glass lighting when IIO is busy.
- Expose reflection and tilt preferences to desktop accessibility clients.
- Add keyboard shortcuts for browser history, reload, and tabs.
- Fit the translated touch keyboard to the locked output after rotation.

* Wed Dec 02 2026 Dodaskot <86083703+Dodaskot@users.noreply.github.com> - 0.1.6-1
- Support the touch keyboard in gtklock 4 as well as gtklock 5.
- Add adaptive notification history and expose its messages and actions to AT-SPI.
- Start UPower on the first battery query and declare optional hardware providers.
- Keep local IPv6 URLs in Browser and expose the desktop glass effect levels.

* Wed Dec 02 2026 Dodaskot <86083703+Dodaskot@users.noreply.github.com> - 0.1.5-1
- Add optional tilt-responsive glass for Wayland sessions with a readable accelerometer.
- Let desktop users switch between the software and GPU glass renderers in Settings.
- Isolate nested accessibility buses and identify mounted Home and root directories in Files.

* Wed Dec 02 2026 Dodaskot <86083703+Dodaskot@users.noreply.github.com> - 0.1.4-1
- Save edited text to a new file and verify its contents on readback.
- Localize launcher controls and preserve desktop application names.

* Wed Dec 02 2026 Dodaskot <86083703+Dodaskot@users.noreply.github.com> - 0.1.3-1
- Add display mode selection and scale previews with rollback.
- Update application icons, session navigation and rendering.

* Wed Dec 02 2026 Dodaskot <86083703+Dodaskot@users.noreply.github.com> - 0.1.2-1
- Add native downloads, desktop power actions, display information and adaptive pages.

* Wed Dec 02 2026 Dodaskot <86083703+Dodaskot@users.noreply.github.com> - 0.1.1-1
- Add session navigation, idle locking and desktop controls.

* Tue Dec 01 2026 Dodaskot <86083703+Dodaskot@users.noreply.github.com> - 0.1.0-1
- Initial development preview.
