# Themes from a file

A theme is one `.a22xtheme` file. It can come from any volume the file manager sees. Choose it in
Settings → Theme → Add a theme from a file, in Settings → Terminal colors → Add colors from a file, or
tap it in Files and press Use this theme.

The file is JSON. `themes.py` checks it and compiles it into `a22x-recovery/themes/<code>.theme` on the
volume that keeps the settings, with a copy in RAM. The interface reads only the compiled form.

```json
{
  "format": 1,
  "code": "my-theme",
  "name": "My theme",
  "note": "Shown under the name",
  "dark": true,
  "layout": "tiles",
  "glass": {"surface_alpha": 176, "edge_alpha": 84, "shadow_strength": 84},
  "colors": {"bg": "#1b120c", "panel": "#2d1f15", "text": "#f8f0e5", "muted": "#d2bea8", "accent": "#f2a53c", "on_accent": "#2a1603"},
  "terminal": {"background": "#17100b", "foreground": "#eee2d2", "palette": ["16 colors, black to bright white"]},
  "image": {"width": 540, "height": 1204, "data": "base64 of zlib of RGB rows"}
}
```

| Field | Meaning |
|---|---|
| `format` | Always 1. |
| `code` | 3 to 23 of `a-z`, `0-9`, `-`. Without it the file name is used. Names of built-in themes are refused. |
| `name`, `note` | Plain text, under 48 and 80 bytes. |
| `dark` | Picks the default status colors. Without it the background decides. |
| `layout` | `tiles` for the large home page, `list` for the plain one. |
| `glass` | Card opacity, edge opacity and shadow strength range from 0 to 255, with a minimum of 96 for `surface_alpha`. Optional `blur` (0–100, default 0) softens the wallpaper and leaves text sharp. |
| `look` | `liquid` (default) or `aero`. With graphic effects on, `aero` draws the interface as Windows 7 does, its layout unchanged: every panel a window, a frame of glass (the picture blurred and coloured by Windows 7's shares of picture, colour and afterglow, from `surface_alpha` as the colour's intensity and `panel` as the colour, with streaks of light) around a white client area; Explorer's items, selection and group headers; small round corners; grey two-part buttons, the primary one light blue, what is on or chosen as a button held down, all with `text` as their ink; check boxes for switches, Windows 7's radio buttons; Explorer's round Back, Media Player's round Play; Windows 7's scroll box and tooltip; the tabs as its taskbar with an orb; green meters; a white glow behind text that lies on the picture. Meant for a light theme (`dark: false`). |
| `pictures` | Optional pictures of the theme's own for parts of the interface, as `{"name": {"width": W, "height": H, "data": "…"}}`, the data RGBA (four bytes a pixel) packed with zlib and written in base64, at most 512 × 512 each and 2 MiB in all. Known names: `orb`, the Start button of the `aero` look (three states one above the other: normal, lit, pressed); `overview`, `systems`, `files` and `tools`, the icons of its four windows on the taskbar, the desktop and the Start menu (square; without one, the interface's own icon); for its notification area at the top, square frames side by side: `tray-network` (not connected, then one to five bars), `tray-volume` (muted, then four levels), `tray-battery` (two rows: discharging in nine levels over charging in eleven), `tray-bluetooth` and `tray-flag` (one each); for its sliders, `trackbar-thumb` (five states one above the other: normal, hot, pressed, focused, disabled) and `trackbar-track` (a nine-slice with one-pixel edges); for Window Color, `palette` (its sixteen swatches, four by four, in Windows 7's order). At most 32 pictures. Kept when the theme is edited on the phone. |
| `colors` | `bg`, `panel`, `text`, `muted`, `accent` and `on_accent` are required. Any other name from `COLORS` in `themes.py`, `tile_fill`, `tile_ink` (six colors each), `terminal_bg` and `terminal_fg` may be added; the rest is derived. |
| `terminal` | Colors for the terminal. A file with only this section adds terminal colors and no theme. |
| `image` | The background, at most 540 x 1204. It is stretched to the panel. |

A theme that nobody could read would stay after every reboot, so contrast is checked and such a file
is refused with `THEME_UNREADABLE`. Eight themes can be imported.

Every theme from a file has a bin on its card, in the theme list and in the terminal list: the first
tap asks, the second removes. A theme in use gives way to the first built-in one. A theme that comes
with the image is only hidden, by a `<code>.hidden` note beside the imported themes; Return removed
themes brings it back, and so does importing a file with the same code.

To put a picture into a theme, on a computer with Pillow:

```
tools/pack_theme.py theme.json --image picture.png --output my.a22xtheme
```

`themes/beaver.json` is a complete example. `themes/draw_beaver.py` draws its picture. The compiled
Beaver theme comes with the image, in `/opt/a22x-recovery/themes`.
