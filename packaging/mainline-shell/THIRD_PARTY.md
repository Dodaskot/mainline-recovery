# Component notices

Mainline Shell reuses Mainline Recovery under the project's MIT license.
The bundled third-party components keep their own licenses:

- Embedded font glyphs: complete notices in LICENSE.fonts. This includes
  Adwaita/Inter, Noto Sans, JetBrains Mono and earlier DejaVu data.
- stb_image: the original MIT and public-domain alternatives are preserved
  in LICENSE.stb_image.
- Vendored Wayland protocol descriptions retain their copyright and license
  elements in the corresponding XML sources.
- The package icon in shell/session/mainline-shell.svg is new project artwork.

The shell binary and its scoped source archive exclude the installer
application's embedded third-party icon table. Installed applications are discovered from the user's system,
and their icons remain owned and licensed by those applications.

Private Windows font data (font_w7.h), firmware, Android binaries, recovery
root filesystems and device partition images are not part of this package.
System libraries, Mesa and Sway are distribution dependencies, not bundled
or relicensed copies. This package does not replace the system's Mesa.
