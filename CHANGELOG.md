# Changelog

What changed in each version of A22x Mainline Recovery, newest first. Every item
was checked on the phone unless it says otherwise. Before 0.6.124: [docs/CHANGELOG.md](docs/CHANGELOG.md);
day-by-day notes with every on-phone check: [docs/PROGRESS.md](docs/PROGRESS.md).

## 1.1.0-beta78 (2026-12-26)

The same kernel, modules and interface as beta77; only installer files changed. Checked with the real
installer in arm64 containers over each system's own Phosh, and back; not tried on a phone yet.

### Fixed

- **A clean Debian 13 or Mobian 13 takes the phone programs.** Until now it refused every set and stayed with Phosh 0.46: the new keyboard and GTK replace two older packages, which counted as a loss. A package may now go to its successor in the set, and nothing else may.
- **The way back to the distribution's programs works on Debian, Ubuntu and Fedora.** Before, it left all or some of the set in place. What the set had replaced comes back too, such as the keyboard on the screen.

### Changed

- **Phone programs a22x4**: Debian 13 and Mobian 13 get PipeWire 1.6.9 from Debian's own backports, and with it the call buttons of Bluetooth headsets.

## 1.1.0-beta77 (2026-12-26)

The same kernel, modules and interface as beta76; only installer files changed.

### Changed

- **Debian 13, Mobian 13, Ubuntu 26.04 and Fedora 45 get the current phone programs** (a22x3): Phosh 0.59 with Calls, Chatty and all of the Settings for two SIM cards, the sound of calls over Wi-Fi and the alarm that wakes the phone, as Arch Linux ARM has them.
- **Manjaro ARM is no longer offered**: it has had no support since 2023, and its Phosh 0.37 is too old for the phone programs. Systems that are installed stay as they are.

## 1.1.0-beta76 (2026-12-26)

The same kernel and modules as beta75; the recovery's own installer files and a few texts of the interface changed.
The installer changes below were tested on a PC only (an Arch Linux ARM system in emulation). The BOOT v149 and the
packages they install were checked on the phone.

### Changed

- **A new system starts with the modem driver**: a clean installation, and one over Android, writes the Linux BOOT v149, which brings the modem driver and its services, instead of v148. It is downloaded and checked before anything is erased. The BOOT there is kept on cache.
- **Your own BOOT stays**: a BOOT that brings its own kernel modules is replaced only when it is an earlier published release. beta75 replaced every one with v148, and the mobile network was gone.
- **Phosh comes as one set**: where Phosh is chosen, the A22x builds of Phosh, Calls, Chatty, Settings and Contacts are installed with it, together with the sound of calls over Wi-Fi, the call buttons of Bluetooth headsets, the alarm that wakes the phone and the colour emoji font. The recovery names the list of these packages by its SHA-256; every file is downloaded and checked before the system changes.
- **A lost Wi-Fi is tried again**: a package set that could not be downloaded no longer stays away for good. The retry timer installs it once the network is there; until then the distribution's own programs work.
- **A set that does not fit is taken back**: when a system upgrade removes a library the set needs, or a function in one, the distribution's programs come back by themselves.
- **Arch: the distribution's kernel stays out of upgrades**: the phone starts the kernel of its BOOT partition, yet `pacman -Syu` brought linux-aarch64 and built a start image nobody starts. Neither BOOT nor the phone's modules were touched by it.
- **More of what the modem needs is installed**, with any desktop and where it is missing: WirePlumber, PipeWire's PulseAudio server, BlueZ, iproute2, libsamplerate, and dnsmasq and nftables for the hotspot.
- **Phosh is marked as recommended**: the installer says which desktop calls, SMS and two SIM cards are made for on this phone. The other desktops stay available.

### Added

- **The phone's own voice settings for calls on the loudspeaker** (switched off: not tried on the phone yet): the recovery can copy them from this phone's vendor partition, read only, to its Linux systems. It does not carry them itself.
- **The result of the first start as a notification**: the mobile network is ready, no SIM card, a PIN is needed, or what is missing and what to do. English, Ukrainian and German.
- **Two buttons in Phosh**: *Update the phone programs* (takes only a list signed by this project; until a key is published it says so) and *Back to the system's phone programs*.

### Fixed

- **Bluetooth is switched on** wherever BlueZ is installed (Arch Linux ARM leaves it off).
- **A short press of the power key** no longer powers the phone off while the shell is not running.

## 1.1.0-beta75 (2026-12-19)

The same kernel, modules and interface as beta74; only the recovery's own installer files changed.

### Fixed

- **Linux installs beside any working A22x BOOT**: the recovery refused to start or install a second system when the BOOT already on the phone carried a kernel other than its own (`BOOT_PROFILE_MISMATCH`, then `POWER_REFUSED`). It now accepts any A22x Linux BOOT whose kernel and ramdisk it can read and keeps it. Checked on the phone with the kernel 7.2.0-a22x-camid-r1-e4bt: Debian, Arch Linux ARM, Mobian, Fedora, Ubuntu and Manjaro installed side by side.

### Changed

- **Ubuntu 24.04 is no longer offered**; Ubuntu 26.04 is.
- **The first start installs what the phone's modem stack needs**, mapped to each distribution's package: the nftables firewall (`iptables-nft` on Fedora), PipeWire's tools (`pipewire-bin`, `pipewire-utils`, `pipewire-tools`), ALSA's tools, the mobile access point catalogue (`mobile-broadband-provider-info`) and, on Fedora, NetworkManager's modem plugin. Without them calls had no sound (Manjaro), mobile data had no access point list (Ubuntu) or NetworkManager did not see the modem (Fedora). Checked on the phone on all six systems.
- **The first start tries again**: when a package cannot be downloaded (Wi-Fi without a name server, as on Manjaro), a timer retries 2 minutes after each start and every 10 minutes until the packages are in, then removes itself. Not yet checked on the phone.
- **Phosh with two SIM cards**: where Phosh is installed, the first start installs the multi-SIM build of Phosh, GNOME Calls, Chatty and GNOME Settings from this project's `phone-ui` release when one exists for the system; until then the distribution's own Phosh stays.

## 1.1.0-beta46 (2026-11-29)

### Changed

- **Bluetooth headphones get a volume of their own, and music only** (#19): in the tester's beta45 log the earbuds played SBC, the stream ran at full volume and still nothing was heard. BlueALSA's soft volume (its default for A2DP) scales the sound itself and never tells the headphones a volume, so theirs stays wherever it was. For the headphones chosen as the output it is now native: the full volume goes to them over AVRCP, and the recovery's own volume (the keys, Quick Settings) still sets how loud. BlueALSA also offers them music only (A2DP), not the call profile (HFP/HSP) the earbuds had open beside the music; the recovery has no use for call audio. Not yet tested with the tester's earbuds.

## 1.1.0-beta45 (2026-11-29)

### Fixed

- **The brightness slider no longer jumps back** (#21): after the finger let go, Quick Settings showed the last brightness the display helper had confirmed until it confirmed the new one, so its slider and percentage went back to the old value for a moment and forward again at every release (the Display page already showed the value asked for). Both sliders now show the value chosen until it is confirmed.
- **No flash of the old brightness on a quick second drag** (#21): the display helper started at each release wrote its value while a new drag could already have moved the light. The chosen brightness now goes to the helper once the finger has rested for 0.45 s, never during a drag, and the slider no longer writes the same value to the backlight again and again.

### Changed

- **Bluetooth headphones play SBC** (#19): the tester's earbuds chose AAC and stayed silent, from the browser and from the player alike, while BlueALSA had their stream at full volume. BlueALSA now offers SBC only, the codec every A2DP headphone must take (a BlueALSA that refuses the option starts with its own codecs). The media service logs when a stream to the headphones starts and stops playing, with its codec, and never the device's name or address. Not yet tested with the tester's earbuds.

## 1.1.0-beta44 (2026-11-29)

### Diagnostics

- **Bluetooth sound** (#19): BlueALSA's streams are read where bluez-alsa 4.3.1 keeps them (D-Bus's ObjectManager at /org/bluealsa; beta42 asked at / and was told UnknownMethod), so the log export lists them again: profile, codec, rate, its own volume and whether it plays. The media service logs the same for the chosen headphones when they connect or are chosen, and BlueALSA logs at the info level (the codec chosen, each stream opened). The tester's beta42 log showed the headphones' own volume already full, so that was not why they stayed silent.

## 1.1.0-beta43 (2026-11-29)

### Fixed

- **USB file sharing that would not stop no longer blocks a restart** (#15): stopping sharing first unbinds the USB controller from MTP, and that unbinding can wait for MTP's endpoints, which the MTP responder still holds; the responder was only stopped after it, so the stop could wait forever ("stopping" at usb-disconnect, in the tester's log) and its lease refused the restart. Now the unbinding gets five seconds; if it is still waiting, the responder is stopped first and the unbinding ten seconds more; if it never ends, the stop fails with USB_DISCONNECT_STUCK instead of hanging, and a restart can go ahead.

## 1.1.0-beta42 (2026-11-29)

### Fixed

- **Sound to Bluetooth earbuds** (#19): the headphones' own volume in BlueALSA is now really set. 1.1.0-beta41 asked BlueALSA for its streams the way bluez-alsa 3 answered (Manager1.GetPCMs); the phone's bluez-alsa 4.3.1 lists them through D-Bus's ObjectManager, so the request failed and nothing was set. Its log now says whether the volume was set or already full, and why not when it could not be read; the diagnostics list the streams again.

## 1.1.0-beta41 (2026-11-29)

### Fixed

- **Sound to Bluetooth earbuds** (#19): BlueALSA's own volume of the chosen headphones is now set full and unmuted when they are chosen and whenever they connect; the recovery's volume before it (the keys, Quick Settings, the sliders) is the one that changes. Earbuds with AVRCP's absolute volume kept the level they came with, and the browser played to them without a sound. The diagnostics report BlueALSA's PCMs (their codec and volume, no device names).
- **The sheet of where the sound goes no longer flickers** over a playing video in the browser (#19): the video's frames went to the screen under it and over it in turn.

### Windows 7's look (a theme with `"look": "aero"`)

Every other theme is drawn as before, pixel for pixel (217 of 218 screens identical in Graphite and Daylight, Balanced and Maximum; the other one shows the time).

- **The notification area at the top**, where the status row was: the taskbar's dark glass, the clock over the date, the battery, the volume, the network, Bluetooth when it is on, the Action Center's flag and the arrow of the hidden icons; a tap opens Quick Settings. No name of the recovery there.
- **The taskbar** shows its windows as icons only, side by side after the Start button.
- **The desktop's names** are white with a dark shadow, without the glass's glow.
- **Switching windows** shows the desktop and its icons behind the windows' cards, each a small window of glass with its title; no window under them.
- **Sliders** are Windows 7's trackbar: a thin channel and the thumb that points down, larger for a finger.
- **Smaller windows:** a restored window has Windows 7's size grip at its lower right corner; held and moved, the window is made smaller (to half) or larger again, its buttons with it, and the desktop shows around it.
- **Window Color** (Theme → Window Color): Windows 7's sixteen colours of the glass, Sky to Frost, with their intensity; the glass takes the colour as soon as it is chosen, and keeps it when it is saved.
- **The taskbar and the tray on Windows 7's glass**, not Vista's dark one: the glass a quarter darker, a dark and a light line at the edge, as Windows 7 draws its taskbar; a running window's button framed as Windows 7 frames it.
- **The tray keeps the camera's place empty:** its icons fill the bar from the right, and those that would reach the camera's notch go on at its left. **Show desktop** at its right end: a tap shows the desktop, another brings the window back.
- **The maximize sign is hollow**, the button's glass in its middle (it was dark inside); restore's front window likewise.
- **Icons of the theme's own:** a theme may bring a picture for each of the interface's icons (THEMES_API.md, `icons`); on a coloured tile, the picture takes the tile's place. Its own caption buttons, taskbar buttons, Show desktop and the hidden icons' arrow too.
- **The bars' glass as Windows 7's taskbar**: clear, a light blue (Windows 7's Sky unless a Window Color is chosen), the picture behind blurred only a little, no dark veil; only the edge's dark and light lines (measured on AeroThemePlasma's taskbar and Windows 7's screenshots).
- **The taskbar as thin as Windows 7's** when the navigation is off: at the screen's edge, its buttons in Windows 7's proportions, the windows taller by as much.
- **An icon of its own** for diagnostics, graphic effects, terminal colours, animations, installing Linux and Android, an installed Linux and "Install or change", where a theme draws them (`icons-2`); drawn as before otherwise. A card whose icon the theme draws shows no mascot beside it.
- A theme may bring pictures for all of it (THEMES_API.md: the tray's, the trackbar's, Window Color's swatches, the caption's, the taskbar's and the icons); at most 32 pictures and 4 MiB of them in a theme.

## 1.1.0-beta40 (2026-11-29)

### Fixes from testing

- **The browser plays to Bluetooth headphones (#19).** Found on the owner's phone: a browser opened before Bluetooth made its sandbox without BlueALSA's plugin and the bus, and stayed on the phone's speaker for good; with them, the plugin could not be loaded from a folder mounted *noexec*. Now every browser gets the Bluetooth service's bus and plugin folders at its start, made empty if the service has not started yet (the service fills them when it does), and the plugin's folder is mounted read-only but loadable. Checked on the owner's phone: the headphones' stream opens in the browser's sandbox as its user.

## 1.1.0-beta39 (2026-11-29)

### Fixes from testing

- **The volume keys reach Bluetooth headphones in the player (#19).** The player played to BlueALSA directly, past the recovery's volume that the keys, Quick Settings and the browser use; its sound to headphones now goes through the same volume (`a22x_bt`, as the browser's). The player's slider is that volume too, so the two no longer move apart; the player's own gain is used only on a phone without a sound card's volume.
- **No loop when the cable leaves during USB file sharing (#15).** With userdata shared, stopping takes a while; while it was *stopping*, the recovery asked to stop again every second and the screen flipped between the operation and USB files. The stop is asked once for the session; the page reads its state until it ends, and asks again only if the session is still active half a minute later.
- **Browser sound to headphones (#19):** ALSA's own errors from the browser now reach the log (each once, Bluetooth addresses masked), so the reason the headphones could not be opened shows in an exported log.

## 1.1.0-beta38 (2026-11-29)

### Fixes from testing

- **The browser stays open behind the catalog of systems (#6).** Going to the catalog ended the browser, and every tab loaded again when it came back; it now stays alive there as behind every other page, and gives memory back tab by tab when the phone runs short.
- **"Loading page" for a new tab (#6):** the ring says *Starting browser* only while the browser itself starts; a new tab, or one that loads again, says *Loading page*.
- **Quick Settings (#20):** the title is capitalized, and the slider is *Volume* (in the player too). Other languages keep their word for the sound's volume, as "Volume" alone is a storage volume there; in Ukrainian it is now *Гучність*.

### Windows 7's desktop

- A theme may bring the icons of the four windows (pictures `overview`, `systems`, `files` and `tools`): the taskbar, the desktop and the Start menu show them in place of the interface's own.
- *Invalid pictures* and *The pictures are too large*, the theme importer's refusals, are translated.

## 1.1.0-beta37 (2026-11-29)

### Fixes from testing

- **Sound to Bluetooth headphones (#19).** Alpine's BlueALSA 4.3 defines its PCM with a reference to a default of ALSA's main configuration (`defaults.namehint.extended`), which the player's own configuration did not carry, so ALSA did not know the PCM: *Cannot open the sound output bluealsa:…,PROFILE=a2dp*. The player's and the browser's configurations now define those defaults (checked with alsa-lib 1.2.16 and BlueALSA 4.3.1's own file).
- **A normal reboot no longer needs USB file sharing stopped by hand (#13).** A confirmed power action ends sharing before the checks of a normal boot, which had taken its storage lease for "a backup, restore or installation is still running".
- **The log collector `a22x-collect.sh` started on a computer** runs itself on the phone through adb and brings the archive back; before, it read the computer and found no `/dev/input` (#13).
- **Quick settings (#20):** the second way to Settings is gone (the gear above stays); its place is the Terminal.
- **Browser tabs (#6):** no fixed limit of two live tabs any more: every card (up to 12) stays live while the phone has the memory; the least recently used one is unloaded, one at a time, while less than 700 MiB is available, and loads again when opened.

### Windows 7's desktop for a theme with `"look": "aero"`

Only with that look (a light theme); every other theme is drawn as before, pixel for pixel (all 218 screens compared in Graphite, Aurora and Daylight, Balanced and Maximum).

- **One window:** a page is drawn in a window of Windows 7: a frame of glass holding the title, Back and the caption buttons (minimize, maximize or restore, close), and the page's white client area under them; the groups in it as Windows 7's group boxes.
- **The taskbar instead of the tabs:** the Start button at its left, then the four windows pinned, as Windows 7 pins its programs, so each stays one tap away: the one in use lit, the ones running framed. A tap on the one in use minimizes it, as on Windows 7.
- **Windows:** closing one shrinks it a little as it fades, minimizing one sends it into its taskbar button, opening one grows it into its place. With no window running, the desktop shows, with an icon for each window. A restored window is moved by its glass with a finger; two taps on the glass maximize or restore it.
- **Start menu:** the windows and the pages used most (Terminal, Wi-Fi, Browser, Player, Bluetooth, Backup), Windows 7's links to what they are here (Documents, Computer, Control Panel, Devices and Printers, Default Programs, Help and Support) and Shut down.
- **A theme's own pictures:** a theme file may carry `"pictures"` for parts of the interface (`THEMES_API.md`); the first is `"orb"`, the Start button, in three states. They stay through *Background from a photo* and the theme editor.

## 1.1.0-beta36 (2026-11-28)

Every item was checked on the developer's phone (A22 5G, JDI panel, Himax touch) with this build unless it says otherwise. Thank you, @erayrafet, for #18 and the diagnostic export that came with it.

### Defaults

- A new installation (or *Reset settings*) starts with the Graphite theme, no animations and Balanced graphic effects. Settings already saved are kept.

### Player, browser and Alpine's updates (#18)

- **The player and the browser no longer break when Alpine updates its packages.** Both download their runtime from Alpine v3.24 after each restart. Alpine had replaced zstd-libs, glib, libexpat and libffi, and the recovery asked the new packages for the old library file names, so neither could be prepared ("Browser component did not contain a required file", in the tester's log). The exFAT card was not the cause. Every package is now checked against Alpine's signed index before the download and taken in the branch's current version when it changed (all parts of one source together: Chromium no longer mixes 156 with 158); a library keeps the file name the runtime expects, a renamed package is found by the libraries it provides, and a library a new version needs is added. Without the index, the pinned packages as before. Checked on a computer against the branch of 2026-11-27 (engine, the player's own layer and the small layer over the engine prepare completely; beta35's code fails on two of them as in the report) and on the phone with the layer this code prepared.
- **Player:** MP3, FLAC, WAV, Opus, M4A and H.264 video play from exFAT, ext4 and FAT32, with long Unicode names and tags; a seek lands where it was asked (a video went back to the previous key frame and played its sound from there); the queue scrolls under a finger (Bluetooth's page too; that one checked on a computer only); a file only queued shows its name. Without internet the player says so in your language and starts by itself when a later try succeeds while it is open (before: unavailable until a restart).
- **Diagnostics:** *Export diagnostics* carries the media service's log, the player's own log with the cause of a failure ("open: Invalid data found when processing input"), the Bluetooth daemons' logs with device addresses shortened, a snapshot of the media state, and the interface's player events (volume, file system and kind of file, never a file name).

### Home and graphic effects

- **Graphic effects** (Tools → Settings): *Off* — the theme's own look; *Balanced* — translucent glass with light rims and shadows; *Maximum* — liquid glass (see below), presses that ease in and meters that move smoothly. Taken at once, kept across restarts, independent of the theme; every screen follows it (one engine draws every panel). AMOLED keeps its black.
- **Smoother everywhere:** frames are now copied to the panel by a thread of their own while the next one is drawn. Measured on the phone: scrolling the Tools tab went from 43.5 to 88–89 frames a second (90 Hz panel) in all three modes, tab transitions 88–91; idle on the home page about 1 % of one core; the interface takes 72 MB of RAM (67 MB in beta35). The interface is drawn by the CPU; Panfrost (Mali-G57) is used by the browser only.
- **Home:** the install, backup, systems and tools groups each on one glass container with icons by their heads; the phone's state on top with large readings (CPU load and clock, RAM in use, SoC temperature with Normal, Warm or Hot); Install Linux with Linux's penguin in his own colours (a thin light contour on dark themes) and Install Android with its robot; Backup and Restore smaller; tool tiles 10 % lower. The page no longer scrolls: two systems at most, the others counted beside the head (*+1*, which opens Systems), and with an operation running the tiles give way so all stays on one screen.
- Card titles have one size in every theme and language (Ukrainian showed "Резервна копія" larger than the cards above it); long translations wrap instead of running out of their tiles; the Spanish *Storage* tile reads *Unidades*.

### Liquid glass, light and Windows 7's look

Checked on the phone as a test build of the interface over the flashed beta36; the numbers are from that phone (Aurora, 90 Hz).

- **Panes of glass (Maximum):** every panel is a slab of clear, coloured glass over the theme's picture. What it holds, text and icons, lies under the glass and is a little larger, as under a flat magnifier (tiles by up to 7 %, wide rows not at all). The bevelled rim bends the picture behind it, each colour by its own index of refraction, and carries the light; letters that reach a rim stay straight.
- **Light and glass** (Tools → Graphic effects): two styles: *Realistic glass* (white highlights where the rim faces the light and opposite it, a thin fringe of colour) and *Rainbow* (the light that crosses the bevel drawn apart into a wide spectrum). The light's direction, height and strength and the rainbow's width can be set. *Reflection on the glass* lays a window's light as a soft band across each pane, made from the pane's own size and its place under the light. *Light follows the phone*: the accelerometer turns the light as the phone is tilted (lying flat, the light is as set), read a hundred times a second; the light sensor makes it stronger in a bright room. Everything is kept across restarts.
- **Speed:** a page that stands still costs what it did (its glass is kept from the frame before). A page in motion makes every pane's glass anew: scrolling Tools runs at 72 frames a second in Maximum (88–89 in Balanced and Off, and in Maximum before this glass). With the phone tilted, a frame of the home page takes 15 ms to draw and one of Tools 10.5 ms, so the light moves at about 60 to 80 frames a second, not 90. The interface is still drawn by the processor; the graphics processor serves only the browser.
- **Light themes:** the bottom bar's shadow follows its rounded ends (they looked crooked); floating windows, sheets and notes likewise.
- **Player:** the player stands still; only the queue under it scrolls. The cover or the video is as tall as leaves two songs in sight.
- **Windows 7's look for a theme** (a theme file's new `"look": "aero"`; `THEMES_API.md`), with Balanced and Maximum, every button and icon where it was (2026-11-29, the owner: «a straight copy of Windows 7 by its look, keeping where the buttons and icons are»): every panel a window of Windows 7, a frame of glass (the picture blurred and coloured by Windows 7's shares of picture, colour and afterglow, its streaks of light leaning as Windows 7's and sliding as the phone is tilted) around a white client area; what lies in it as Explorer's items; small round corners instead of pills; buttons grey in two parts, the primary one light blue as Windows 7's default button, what is on or chosen as a button held down, dark text on all of them; switches as Windows 7's check boxes, choices as its radio buttons; Back as Explorer's round blue button, Play as Media Player's; the scroll box, the tooltip and the group headers of Explorer; the tabs as Windows 7's taskbar down to the screen's edge, with an orb, the navigation buttons white on it; the home page's meters as its green progress bars; a white glow behind text that lies on the picture. Its colours were sampled from Windows 7's own pictures in AeroThemePlasma's Kvantum theme; none of its files is used.
- **Background from a photo:** Tools → Theme → *Background from a photo* opens Files; open a picture and choose *Set as background* (also in the picture's details in the viewer). The picture, turned as shown and cut to the screen's shape, becomes the background of the current theme when it is your own (made or imported), or of a copy named after a built-in theme; a veil keeps the titles readable.

### Pictures, sign-ins and the look

Pictures were checked on the phone; the browser's sign-ins on a computer only (see below).

- **Pictures:** a picture in Files opens in a viewer with the other pictures of its folder: it fits the screen, a double tap zooms in where it was tapped, a drag moves it or goes to the next one; buttons turn it, zoom, start a slideshow and show its details. JPEG, PNG, GIF, BMP, TGA, PSD and PNM open by themselves; WebP, HEIC (also the tiled ones phones save), AVIF and TIFF open with the player's parts, which need Wi-Fi once after a restart. A photo is shown upright as the camera recorded it (JPEG's EXIF, HEIC's rotation). The decoder runs in a separate process without network or root access.
- **The player's photos:** a third tab, *Photos*, next to Music and Video: the chosen photo large, a slideshow, the list; *Add to the player* on a picture's page adds it.
- **Music and videos** open in the player at a tap in Files; their page with *Add to queue* stays under the row's *...* button (now also while an operation runs).
- **The browser keeps sign-ins** (YouTube, Google and others) across restarts: the cookies of sites you are signed in to are kept on the phone's own storage (cache, else userdata), never on a card, and given back to the browser before its first page. *Keep sign-ins* in the browser's settings is on by default; turning it off or *Clear browsing data* forgets them at once. Like Chromium's own files on this phone, they are stored without encryption.
- **The accent as a gradient:** with graphic effects on, primary buttons, the chosen option of a list (animations, language, theme, storage), connected tiles of the quick settings and the current item of a queue take the gradient of About phone's card instead of a flat or dark accent; plain buttons are glass, icon squares glossy, the tiles inside a group lit from above, and *Balanced* shows the blur through its glass too. *Off* keeps the theme's own look; imported themes get a gradient from their own colours.
- **Animations:** each choice shows what it does to a page in a picture of its own colour, and the chosen one plays once.
- **Translations:** the Automount page, the sound and recents labels and the browser's settings (Spanish, French, Polish) were partly in English.

### Not yet checked on a phone

- The browser's sign-ins after a restart (checked with Chromium on a computer; the phone had no internet). Pictures: JPEG and PNG were opened on the phone in the viewer and in the player's Photos tab; WebP, HEIC (also tiled, 4032 × 3024 in 0.7 s), AVIF and TIFF were decoded on the phone by the player with its runtime copied over USB, not downloaded by the phone.
- The Rainbow style, Windows 7's look and the page of the light's settings were looked at on the phone by the owner during development; no pass through every page with them was made there (every page was rendered on a computer in both styles).
- Sound to Bluetooth headphones with this build; downloading the runtime over the phone's own Wi-Fi with this build (the phone had no internet; the same code downloaded and prepared it on a computer).
- Chinese characters and emoji in file names show as "�": the interface's font has no such glyphs.

## 1.1.0 betas (beta2–beta25, 2026-11-19 … 2026-11-22)

Test builds of the 1.1 line, not releases; each beta's own notes are on
[GitHub](https://github.com/Dodaskot/mainline-recovery/releases). This is the state as of beta25
(kernel #164, source `kernel-source-1.1.0-beta25.tar.gz`). Every item was checked on the developer's
phone (A22 5G, JDI panel, Himax touch) unless it says otherwise. Thank you, @erayrafet, for the
reports and tests behind many items (#3, #6, #7) and for trying the Tianma panel.

### Interface

- **Home and tabs:** Backup across the top row, Install and Restore below it; tabs Overview, Systems, Files and Tools. Home shows Linux in BOOT even while userdata is not mounted (that row was in English in every language in beta21), a long system name no longer runs under its badge, and an operation started during the page's background check no longer fails with "Storage is in use". **Recent screens** (swipe up and hold) switch between the browser, Files, the terminal and others.
- **Quick settings shade:** Wi-Fi and Bluetooth (their tiles fill only for a connection), brightness, volume, torch and a **Browser** tile. Over a playing video it is solid, and closing it brings the page back whole.
- **Status bar:** Bluetooth left of the camera (struck through when off, the sign when on, on a coloured pill when a device is connected); the charging bolt sits inside the battery and stays on while the phone is plugged in. A double tap on the bar turns the screen off; a short press on Power turns it on.
- **Themes:** an AMOLED theme (pure black; the volume number and the active tab's title are readable on its cyan accent). The theme's boot logo is kept in `misc` and drawn by the kernel right after the bootloader, without a black gap (JDI; on Tianma the recovery draws it at its start, as before).
- **Settings and languages:** the theme, language and password survive restarts also when `misc` holds another program's data, and a reset of damaged settings cannot bring an old password back. Holds of 2 or 3 seconds are one second now (erasing, formatting and installing take two). The sound, brightness and flashlight sliders take a touch or a drag anywhere. About phone refreshes every second (processor temperature and clocks, battery, refresh rate, time running). Why a card cannot hold backups is said in plain words, in all five languages.

### Browser and media

- **Browser:** Chromium runs entirely in RAM and writes nothing to the card (so exFAT and FAT cards work); its engine is prepared when Wi-Fi joins and stays in RAM until the recovery restarts. Tabs, toolbar and menu like Chrome on Android, search from the address bar, a desktop site on request, **Dark sites**, close to 90 frames a second (TestUFO 89–90). If the engine stops, **Try again** replaces a stuck spinner.
- **Sessions:** leaving and coming back keeps the page, and opening the browser again reopens the last one; cookies and logins stay in RAM, never on a card, until the recovery restarts. Removing the browser's card in recent screens, or *Clear all*, keeps its tabs; **Quit browser** in the menu ends it.
- **Sites and video:** YouTube plays past the first minute (the browser no longer marks itself as automated) and its full screen stays open; wide video turns to landscape; a video keeps playing under the menu; sites are not offered video above 1080p (a 4K YouTube stream ran out of memory). Cloudflare's "Verify you are human" passes; app links (`intent:`, `market:`, `tel:` …) no longer leave the tab under a dialog that cannot be closed.
- **Downloads:** a Downloads page; each finished download moves into `Download/` on the SD card or a USB drive mounted for writing (an existing file is never replaced), otherwise it stays in RAM until restart.
- **Player and floating window:** a media player for music and video with picture-in-picture and full screen. **Floating window** (browser menu): the page in a window you can drag, fold into a bubble at the edge, bring back, make full screen or close (playback pauses); resizing it is not yet tried.
- **Bluetooth** (scan, pair, connect, forget) and **sound:** the shade's volume card names the output (the phone's speaker or connected Bluetooth headphones); a tap opens the list over any page, and the choice moves the sound of the player and the browser. Headphones that connect take that sound at once, without restarting the video; when they go, it comes back to the phone and playback pauses (checked with the speaker, not yet with headphones). The volume is kept across restarts (it came back at 60 % every time).
- **Volume panel** with the volume keys on every screen: a touch beside it puts it away; in a landscape video it lies along the edge, shows its percent upright for the one holding the phone and stays out of screenshots.
- **Fixed:** beta20 and beta21 had no sound and no Bluetooth (kernel #164 without its modules). Since beta22 the modules are built from #164, and the image build stops when a module folder belongs to another kernel build.

### Operations

- A long operation folds into a small indicator above the tabs: from its page, the back gesture, Back or Home put it there. Beside a running operation the browser, the player and Files (read only) can be used; a finished download waits in memory until the operation ends (Files and downloads there are not yet tried).
- While a volume is shared with a computer over USB, the terminal, file copies, diagnostics export and screenshots work too. Mounting, formatting, flashing and offline backups still need the storage alone; the page then says what holds it and offers **Stop USB sharing** and/or **Close the terminal**.
- **Cancel and cleanup:** a cancelled Linux backup used to leave its unfinished data on the card, with no record of the failure; now a cancel cleans up, and a backup cut short by power or a crash gives its space back before the next one (checked: cancelled at 28 %, card space back). A refused Linux install no longer leaves its new user's folder in the shared `/home`.

### Backups and restore

- Backups go on every filesystem the kernel writes (ext4, exFAT, F2FS, Btrfs, UDF; FAT32 with its 4 GiB file limit) and on any partition of a card or a stick, the card's first (exFAT) partition included.
- Unencrypted Android data is copied as files beside the partitions (81 MB for LineageOS 20 instead of a 50 GB image); a restore formats userdata itself after the copy is checked.
- Right after a restart the card is the backup place at once (Backup read "unavailable" and Restore "no completed copies" until the Storage page had been opened). Putting Android's data back on a data partition not mounted for writing says so, instead of "encrypted".
- A full round, checked with beta24: Linux backed up → Android (LineageOS 20) restored from its copy and started with its data → Linux (Debian 13) restored from its copy and started with its sign-in screen, Wi-Fi and account.
- **Transfer to another Android** has a **Contents** page (root and adb, photos, videos, audio, documents, archives, APK files, other); on a phone without adb settings, adb keys or Magisk the copy goes on without *Root and adb* and says so.

### Android

- **Decryption is not part of the public betas:** encrypted Android data is skipped by the mounting at start. Data without encryption (One UI ports without it, LineageOS 20) is recognised before any mount and offered for writing.
- **No encryption from the install:** Samsung firmware and GSI installs offer *Android's data: No encryption* (the vendor's fstab asks for none, as in LineageOS 20 for this phone). With A226BXXSBDZC3, One UI started unencrypted, kept its data after a restart, and the recovery read it without a password.
- **Moving to another ROM:** the first start's preparation shows its stages, Android 16 ROMs work, restored app data keeps its SELinux categories, and the recovery's Wi-Fi networks go along. With KernelSU in the new kernel, the first start applies the apps, contacts, Wi-Fi and settings by itself, and `su` gives root to adb at once. Apps (an APK, the Magisk app, a root manager) can be queued for Android's next start.
- **An update that keeps the data** is offered only on the BOOT, vendor, verification and encryption it was checked with (crDroid 12.12 vanilla ↔ microG, also with KernelSU Next).
- **Root:** KernelSU Next is downloaded like Magisk (the project's own 4.14 kernel, release `kernelsu-next-a22x-v1`, and its manager). A Magisk module ZIP (Magisk 31.0/31.1) installs from its page after a review, as Magisk's own installer does for a simple module, without running `customize.sh` (tested on the host; on the phone, without root, only the review and its refusal); KernelSU and APatch are sent to their app. The review says when KernelSU Next will not mount a module's system files (it needs a metamodule); switching root (APatch → KernelSU) no longer locks the module manager.
- **Starting and partitions:** a normal restart no longer refuses an empty `vbmeta_system` when `vbmeta` turns verification off, and a refusal shows the check's own reason. A factory reset started in Android's Settings is carried out as Samsung's recovery does. Logical partitions take the size of their image, as with fastboot (odm shrunk and grown back byte for byte, LineageOS 20 started).

### Linux

- **Installing works again:** beta19 and beta20 stopped at `PLATFORM_BUNDLE_INVALID · opt/a22x-conn/btmtk_stp.ko` (a Bluetooth module changed without its sealed list of platform files). Checked with beta21: Arch Linux ARM with Phosh and Phrog installed from the interface in 9 minutes.
- **Phrog**, the touch sign-in screen, comes as a ready package ([phrog-0.53.0-a22x1](https://github.com/Dodaskot/mainline-recovery/releases/tag/phrog-0.53.0-a22x1)) for Debian 13, Mobian 13, Ubuntu 26.04, Fedora 45, Arch Linux ARM and Manjaro ARM instead of a 30–40 minute build on the phone; Ubuntu 24.04 cannot have it (its Phosh has no libphosh). Revision 2 has the keypad page's **Back** button again (checked with Debian 13, Phosh and Sxmo).
- **Systems beside each other:** a second Linux with a new user installs beside the first and shares `/home` with it (it was refused with `HOME_UNKNOWN_UID`); checked with Mobian beside Debian, Mobian's Wi-Fi joining by itself with the network passed from the recovery.
- **Switching after a recovery update:** each recovery build changes its device files a little, so other installed Linux systems could not be switched to ("set up for another kernel and firmware"). Before a switch the recovery now brings that system's device files up to date from its own verified copy (checked: Mobian → Debian installed with beta21).
- Fedora started "degraded" because two SSH key generators raced; ours now runs first. Installed Linux systems get **Restart into Recovery** among their apps (`sudo a22x-reboot recovery`). Neither is checked on the phone yet.

### Display and hardware

- **One image for every panel.** The Tianma NT36672C panel is driven natively: 60/90 Hz, brightness, real screen-off, touch and double tap to wake were confirmed on a Tianma phone with the earlier `-tianma-display` builds. beta15 lost touch on Tianma (built without the panel's kernel parameter); since beta16 the kernel drives it natively by default (not yet tried on a Tianma phone), and the recovery never blocks touch on a screen it cannot dim or turn off.
- **Truly panel with FocalTech FT8722 touch:** driven natively with its touch (YourLocalTechGuy's driver from the postmarketOS fork of this kernel, the FT8722 firmware of Samsung's sources); brightness and screen off go through the display service. Not tested on a Truly phone.
- **TXD panel with Ilitek ILI7807S:** a native panel driver (init sequence of Samsung's GPL sources, 60/90 Hz, brightness) and an SPI touch driver that loads Samsung's touch firmware into the chip's RAM, never its flash. The normal image keeps such a phone on the bootloader's picture (no touch), since the panel and touch are one chip and a wrong start could leave the screen dark; the drivers run in `recovery-a22x-1.1.0-beta25-ili7807s-test` (`mtk_a22x_display_select.ili_native=1`). If its screen stays dark, flash the normal beta25 back with Odin. Not tested on such a phone; the new drivers refuse other panels before touching the hardware.
- **Touch:** **Double tap to wake** is in Settings → Display, off by default (off, the touch sleeps fully), and works on JDI with Himax touch too. The Novatek touch takes a double tap only from frames that pass the watchdog, ESD and checksum checks, as Samsung's driver does, and is told when a charger is plugged in (the screen woke by itself with USB, #10); neither is tried on a Tianma phone yet. The interface no longer waits 10 s at every start for a Himax touchscreen on Tianma and Truly phones.
- **Kernel #164** since beta20. Along the line: compressed swap in RAM (zram, lz4, half of the RAM), the signed wireless regulatory database, the right date from the start (Samsung's form of the hardware clock read as the year 2086 before), no more "blocked for more than 120 seconds" noise from the TEE driver; adb over USB pushes about 12 MB/s and pulls about 9 MB/s.

### Privacy of the images

- The kernel carries neither the builder's name nor paths, and the image build stops if a text file names the builder's home. Betas 19–22 still had the builder's user name in the Wi-Fi modules inside the platform archives and in a kernel record; since beta23 it is nowhere (checked in every file and inside every archive).
- The browser's log leaves page addresses out; cookies and logins stay in RAM. The phone shows no wired network (RNDIS/NCM) to a computer unless SSH has a key.

### Files, storage and flashing

- **Mounting at start** (Settings): the SD card, USB drives and Android data are mounted for writing right after the start, like TWRP and OrangeFox. Each group or partition can be set to Don't mount, Read only or Read and write; `metadata` is mounted for writing only by its own choice.
- **exFAT** in full: format, check and repair; **Partition a card** makes its files partition exFAT, FAT32, ext4 or F2FS. External storage works with cards that are not ext4.
- **USB files (MTP):** the "Operation busy" lock-up is fixed (a kernel bug: the USB driver reused a buffer it had already given back), and **Stop sharing** answers even during a long stop. Checked with libmtp on a Linux PC.
- **Files:** a file's page offers **Install...** with the ways that fit it (flash an `.img`, run a ZIP's installer, Samsung firmware, Linux, a root module, a `.sh` in the terminal), each refusing what it is not. Rows show permissions, owner and date modified; sorting by date; **Internal storage** one tap away; archives open with **Extract here**; pickers have Search and filters.
- **Flash a partition:** recovery betas can be flashed from a card or a USB stick without a PC (the current one kept as a copy, the new one read back). Partitions are listed alphabetically with their `mmcblk0pN`, the terminal has `/dev/block/by-name`, and on a card the newest three copies of each partition stay.

### Known limits; not yet checked on a phone

- adb in every beta answers without approval and without the recovery password (`adbd-test-no-auth.patch`), so logs can be taken with a dark screen; flash a normal recovery after testing.
- The browser's sound moving to Bluetooth headphones was checked with the speaker only; it is still to be confirmed with real headphones (reports welcome).
- Not yet tried: resizing the floating window; Files and downloads beside a running operation.
- No tester yet for the ILI7807S test image or the Truly panel (its touch, brightness and screen off); reports welcome. On a Tianma phone, the native display by default (beta16), the Novatek double-tap checks and the charger notice are not yet tried.
- Not yet checked on the phone: the Fedora SSH key fix and **Restart into Recovery** in installed Linux. Magisk module installs were tested on the host; on the phone (no root on it) only the review and its refusal.
- In ChromeOS the phone shows up as "Pro 5 Ubuntu Phone" (libmtp's name for the USB ID 18d1:d001, kept because adb drivers know it); the developer could not try ChromeOS.
- Now and then YouTube sends the first video of a freshly started browser for one minute only ("Something went wrong"); reloading the page helped (beta13: not solved yet).
- Decryption of encrypted Android data is not included.

## 1.1.0-dev-evox-rw-ui1 (qualified development build, 2026-11-17)

- Qualified Evolution X 16 password userdata can be opened for reading or writing.
  Files shows the actual mode; a repeated same-mode request reuses the session,
  and changing modes explicitly requires normal unmount and a fresh recovery boot.
- Formatting protected userdata requires a fresh native Android password check and
  a separate 5-second hold. The 120-second, one-use authorization is bound to the
  boot, physical volume, session and intended operation; cancellation revokes it.
- Expected mount/format states have readable UI messages. Busy/unknown outcomes
  preserve or refresh actual state without automatically repeating authentication.
- On-phone validation: RECOVERY backup/full readback, fresh password RW, 64 KiB
  Files create/read/rename/read/delete, fresh-boot absence, native format authorization
  and cancellation, normal cleanup, and final fresh idle readiness. BOOT was unchanged.
- Offline validation: 317 backend tests, UI unlock/format scenarios, 106 UI self-tests,
  3 Files workflows, rendered screens and 24 image audit checks. Actual data erasure,
  a physical busy experiment and a touchscreen walkthrough were not performed.
  [Evidence scope and usage](docs/permanent-rw-ui-20261116.uk.md).

## 1.0.2 (2026-11-14)

- **The app writes into the recovery's settings in `misc`, and no password undoes another.**
  The Android app (1.0.2) writes the language, the time zone and Wi-Fi networks straight into
  the recovery's records in `misc` (`MiscRecords.java`, the format of `misc_store.py`: both
  copies, the older first, each read back from the eMMC). It changes only records the recovery
  made: before the recovery's first start, which copies an older release's settings and their
  password, and with an older recovery, it writes the hand-over file on cache as before. In the
  settings it changes the language and time zone only; the password and everything else stay.
  The app and the recovery keep one list of networks, and for a network the newer entry wins
  wherever it was made: a password changed in the recovery is no longer replaced by an older
  one from the app, also not from a hand-over file written before it (`wifi.remember(when=…)`).
  Tests: 913 Python (`tests/test_apk_misc.py`: what the app's Java code writes, read by the
  recovery, and the other way round), 110 backend; the app's build runs 68 checks and
  `MiscRecordsTest` (24, the WPA key against the IEEE 802.11i vector). On the phone: 1.0.2
  written to RECOVERY, read back, started; an older hand-over kept a password saved later, a newer
  one replaced it; the app's misc scripts run in the recovery against the real misc (the area read
  as it is; a slot written with its own bytes, read back the same, misc unchanged). Then a clean installation without a PC, done by the owner: stock firmware BDZC3 and Magisk installed from the recovery, the stock recovery flashed back, cache wiped and the recovery's area of misc zeroed; then in Android the app 1.0.2 got root, a Wi-Fi network was entered and the app installed the recovery. At its first start the language, the time and the network came over; the theme and the animations started at their defaults, as on a new phone.

## 1.0.1 (2026-11-14)

- **The settings, the password and the saved Wi-Fi networks are kept in `misc`**, not in a file
  on cache or userdata (`misc_store.py`). Twelve rounds of review found, one after another, ways
  for a filesystem to show an older state: a volume that would not mount, a card removed at the
  start, a journal not yet replayed, an older release that saved to userdata. Each could read a
  password as none or lock a phone without one. They are now kept as U-Boot keeps its redundant
  environment: two copies of each record on the raw partition, each with a generation and a
  SHA-256, in the last 128 KiB of `misc`. A read takes the newest whole copy; a write replaces
  both copies one after the other, so a save that stops halfway leaves a whole state before or
  after it, and damage to one copy, or a copy that cannot be read, leaves the other (review of
  review-33: with one copy per save, damage to it brought back the state before). That area was checked
  free first:
  - the Samsung kernel never touches `misc`;
  - the LK writes only its bootloader message (the first 2 KiB);
  - Android (`init`, `uncrypt`, `libbootloader_message`, `mtectrl`) uses only the first 64 KiB;
  - MediaTek's sysenv writes `para` at 128 to 160 KiB, and `misc` only when `para` is missing;
  - backups of `misc` from 2026-10-07 and the partition now hold zeros beyond 64 KiB.

  Bytes in the area that are not this recovery's are never written over; once a record of this
  recovery's is there, they are damage to it and read as damaged settings, never as none (before
  that, as no record: a stray byte on a phone that never had a password asks for nothing, and
  the area is not taken while such bytes are in it: the settings then stay in the older store).
  A copy missing after a save that stopped between the two is written again by the next read,
  never past a copy that cannot be read. The file of an older release is read once, while `misc` holds
  no record, copied, and then removed with its marks once `misc` holds both copies and the Wi-Fi
  list too, on every volume, until the record says it is done; the reset of damaged settings
  writes an empty record, so the older store is never read again and no volume but userdata is
  needed for it. The boot splash takes its theme from `misc`. Themes stay on cache. The journal replay added in the reviews before (by a mount, by `e2fsck`, by `debugfs`)
  is gone again: nothing reads the settings from a filesystem after that first copy. What stays
  of those reviews: `sync()` before a save of the older store is said done, a card removed at
  the start is "cannot be read now", a command that does not come back is a failed look, and
  the check of cache in `ramdisk/init` has a limit of 120 s.
  Tests: 909 Python, 110 backend, 106 UI self-tests, 23 of 23 UI targets (every stop of a write,
  a cut header, damage to either copy, a copy that cannot be read, another program's bytes,
  nothing outside the record's 64 KiB ever written). On the phone: 1.0.15 and then 1.0.16
  written to recovery, read back and started. At the first start the 16 settings and 5
  saved networks were copied from cache to `misc`, the interface opened and Wi-Fi joined from
  the list in `misc`; at the next the boot splash took its theme from `misc`, the older settings
  file on cache was removed, and a save left both copies equal. The removal of the older Wi-Fi
  list was run on the phone from RAM. In a RAM run before, the first 384 KiB of `misc` stayed
  the same byte for byte.

- **A save of the settings survives a reset, and a card removed at the start locks nothing**
  (the focused reviews of review-23 and review-24, all in `settings.py`):
  - the list of volumes failing with a bare `OSError` (a card or a stick removed while sysfs is
    read) locked a phone with no password the same way; it is "cannot be read now" for that
    volume only, as the other failures of the list are;
  - a save was said done when it had reached only the journal of a cache that was already
    mounted, and read-only looks do not replay a journal: a hard reset seconds after a password
    was set could show the state before it. `sync()` now writes it in place before the save is
    said done (the replay of the journal tried after it is gone again: see the entry above).
  One finding is left as it was, on purpose: a recovery that has never saved settings stays
  locked with "Try again" while a userdata it recognizes cannot be mounted (with `misc`, only
  until the first start that reads the older store, which copies it). Passing such a
  userdata over was tried and taken back after the review of review-24: releases 0.6.180 to
  0.6.206 saved to userdata whenever cache could not be written at that moment, so a password
  may be there beside a cache that is whole and empty, and it would have read as none. The walk
  now starts from that state too.
  Tests: 885 Python, 110 backend. On the phone (1.0.14, the new
  `settings.py` run from RAM): 16 fields read from cache, the same record saved and read back.
  The journal replay itself was not provoked on the phone (it needs a reset in the middle of a
  write).

- **The boot splash and the interface use the same lettering** (recovery kernel `#139`): the
  kernel drew the splash generated on 2026-11-10, whose title has changed since, so the text
  changed when the interface took the screen over. The splash was generated again from the
  interface (`ui/tools/generate_boot_splash.py`) and the kernel rebuilt with it alone changed
  (source: linux-a22x, branch `a22x-recovery`, `cf097a32`). Checked on the phone: no change of
  lettering at the handover; Wi-Fi and modules as before.
- **Fixes from five code reviews** (the changes since 0.6.235, `zip_install.py` and the interface
  whole, the build tools, themes and the terminal: 116 findings, all checked; 2 rejected with
  evidence, the rest fixed; tested on the computer, the main paths again on the phone):
  - **ZIP ROMs**: the recovery writes a block ROM's images itself only when the ROM's own installer
    stopped without changing anything; otherwise the failure is reported with what it changed, and
    the keep-recovery mark and the checks of protected partitions always run. The installer run is
    the one reviewed (its SHA-256 is checked again); super's new layout is tried with its metadata
    serialized; what was written is read back from the eMMC, not the page cache.
  - **Archives and Linux data**: a link named home can no longer move where homes go; a link
    beside an existing one is judged where it is made; device nodes are left out (counted), not a
    reason to stop; a card that is only inserted restores too; restore.sh upgrades Arch once
    (`pacman -Syu`), then installs with `-S --needed`; the real cause of a failed encrypted write
    (a full card, FAT32's 4 GiB) is reported; caches are skipped while a home is walked, and a home
    too large to count still shows its system.
  - **128 GB phones**: one rule for userdata, in backend/storage.py, with room for another eMMC's
    stock end; a whole userdata of a 128 GB phone can be flashed; the eMMC register and the block
    device must give the same size.
  - **Settings and themes** go where the next start reads them; a theme that cannot be copied no
    longer locks the phone; saved BOOT copies are removed as duplicates only after the one that
    stays is checked; cut downloads leave nothing on cache.
  - **Wi-Fi**: a failed join says the old network is gone; auto never switches away from a joined
    network; a busy or damaged saved list is never replaced; a driver that stays busy is a failed
    search. **Updates**: a failed check is never "up to date"; versions compare as numbers in any
    form; an unreadable BOOT is shown as such. **USB files**: a signal during start-up cleans up;
    stopping and status answer while it stops.
  - **Interface**: no screenshot while a password is on screen; a typed secret is cleared when
    leaving; time zone, settings, Power and the Updates and Linux data pages fixed; the terminal
    keeps scroll margins and ends a broken OSC as xterm does.
  - **Build**: a public build is checked for the phone's identity by PUBLIC=1; build records are
    scrubbed only for real folders and never in sealed ones; no duplicate entries in the ramdisk.

- **Fixes from the review of those fixes** (27 findings, all fixed): a ZIP changed after its review,
  or an installer room that could not be made, is reported and never written by the recovery itself;
  a second stop signal no longer leaves USB networking down, and stopping waits as long as before;
  128 GB phones' snapshots are accepted on a computer too; files on FAT and exFAT are no longer
  "changed" while archived; a full card, FAT32's 4 GiB and an I/O error are each said as such; device
  nodes left out of an archive are counted on screen; Arch is upgraded only when a package has to be
  installed, and a failed upgrade is said; the saved Wi-Fi list is read and written on one volume, a
  network that could not be saved is said, and the start waits 20 s at most for it; a damaged saved
  BOOT is never taken for the good one; cursor up and down stop at the scroll margins as in xterm; a
  job started during a screenshot waits for it instead of failing; a pre-release is older than its
  version; settings and themes open their volume once.

- **Fixes from the third review** (14 findings, all fixed): settings, themes and saved Wi-Fi
  networks are saved again on a phone whose userdata is Android's (a regression of the round
  before); a network list that could not be written changes nothing, in RAM neither; pre-release
  kinds are ordered (alpha, beta, rc); an updater that cannot run is an installer that stopped, not a
  room that failed; a card full at zstd's last block is said as full; homes and settings are counted
  apart, and a part comes back once it can be counted again; missing packages are named when Arch
  could not be upgraded; the hand-off waits about 20 s in all; smaller fixes (descriptors closed on
  every path, one drop_cached at the bottom, one read of each saved BOOT).

- **Fixes from the fourth review** (13 findings, all fixed, and one found on the phone): where the
  settings, themes and saved Wi-Fi list are written is one table for every state of cache and
  userdata, each row tested, and the next start reads where the write went (a busy cache no longer
  moves them to userdata for good); the owner's choice of Linux data parts is kept, and only parts
  that can be backed up now are taken; the file limit holds for each part in the review and the
  backup alike; packages left out by a failed Arch upgrade are counted apart, not as missing; a
  script whose room shell cannot run is a room failure, a binary updater that cannot run keeps its
  reason in the log; the saved Wi-Fi list in RAM follows the disk under its lock; BLKFLSBUF failing
  on a block device fails the readback instead of passing it from the cache; the check for a plan
  from the Android app is asked again when storage is busy at the start (seen on the phone).

- **Fixes from the fifth review** (17 findings): where settings, themes and the saved Wi-Fi list
  go is one rule, `settings.choose`, a pure function: settings are written only when they can be
  read now, where the next start reads them; a volume this recovery never writes (Android's
  encryption, erofs) is told apart from one that cannot be written at this moment (busy, mounted by
  another owner, checked on the phone), which keeps a save in RAM and is tried again ever less
  often; every pair of states of both volumes is tested against what the next start reads. The
  Wi-Fi list is changed in one locked read and write, and a busy list is retried by the hand-off. A
  failed Arch upgrade no longer ends the Linux data helper with a traceback; its skipped packages are
  shown. One limit holds for a Linux data archive, and a home is offered only when it fits beside
  the settings. Every writer drops the page cache through one helper.

- **Fixes from the sixth review** (13 findings): settings and the saved Wi-Fi list that cannot be
  looked at (a failed stat: EIO, EACCES) are never taken for none, so the phone never opens
  without its password and a save never replaces them (Path.is_file() answers False to any error);
  the start reads the settings by the same rule as every write; a new change is saved at once even
  after a save had to wait; a Wi-Fi list already written is not written again because closing the
  volume failed, and forgetting a network not saved needs no volume; homes and settings that each
  fit are offered, and the backup button says when the chosen parts together are too many.

- **Fixes from the seventh review** (13 findings): the settings file is opened as a regular file
  is proven on its descriptor; anything else where it should be (a folder, a link) is damaged
  settings, never none; the themes of every volume looked at are copied again; reading and writing
  choose the same volume when no settings exist yet; a volume that fails to close after the work no
  longer undoes it; forgetting a Wi-Fi network asks the disk, not the copy in RAM; the installer
  pages take a saved network's key by the same rule as Wi-Fi.

- **Fixes from the eighth review** (15 findings): a helper that already holds the storage lease
  lends it to the steps it runs (the installer's saved Wi-Fi key was never read from disk); the
  reset of damaged settings removes whatever stands where they should be (a folder, a link, a file
  where their folder should be) instead of failing after userdata was erased; damaged settings stay
  damaged when a volume fails to close; settings that are there but cannot be opened are never
  none; one reader serves the settings and the saved Wi-Fi list; a Wi-Fi list that is no file holds
  no network and is replaced; forgetting a network reads the disk first and keeps RAM in step;
  themes come from the volume that keeps the settings only.

- **Fixes from the ninth review** (9 findings), and a lock that fails closed: once a password is
  set, a mark at the root of the settings volume says so; settings found nowhere while it is there
  are damaged, never "no password", so the next unforeseen way of losing them keeps the phone
  locked until they are reset. A lease is lent only within the thread that holds it; a link where
  the settings folder should be is damaged; the saved Wi-Fi list never removes the folder that also
  holds the settings; a RAM copy of the list that cannot be read is set right from the disk.

- **Fixes from the tenth review** (19 findings): only a regular file counts as settings, and the
  mark of a password decides what anything else means (no reset of userdata for a link a Linux
  system made); settings without a password beside a mark on the other volume are damaged; the
  mark is written before a password and removed after one, from every volume, survives Wipe cache
  and firmware installs, is added at the start for passwords set by an older release, and a FIFO
  there no longer hangs a save; an inherited lease is lent to one thread only; the reset opens
  every volume it must change before userdata is erased.

- **Fixes from the eleventh review** (16 findings), checked by a walk over every state: every
  volume is read in one pass, so a mark after the volume holding the settings is seen; one rule
  (verdict, settled) says when "no password" holds; a password is written before its mark and a
  clear removes the other volumes' marks first, so a stop at any step neither opens the phone nor
  asks for userdata; settings behind a link are read as older releases wrote them; a mark that
  cannot be looked at is never "no mark"; the saved Wi-Fi list lives beside the settings. A new test
  walks the start states, both operations stopped at every step (a crash or an I/O error), the
  states of both volumes and outside events, and checks the two promises after each.

- **Fixes from the twelfth review** (21 findings): a list of volumes that fails for a moment (a
  card or a stick coming or going), block holders, or a mountpoint that shows another filesystem
  is "cannot be read now", never "the volume is gone": only a partition without a filesystem counts
  as empty; a phone with no password is no longer locked by a userdata that will not mount; the
  settings folder may be a link only to a folder of the same volume, read and written through it,
  and the settings file itself is never a link; a save is done only when the password's mark agrees
  with the settings; forgetting a Wi-Fi network no longer reports one still saved as forgotten. The
  walk over all states now covers failing volume lists, saves of what was read, and more outside
  events, with a third promise: no password and readable settings always open.

- **Updates** (README, limitations): a download needs 40 MiB on cache; with cache full of saved
  BOOT copies it stops with CACHE_FULL (found updating 0.6.206 to 1.0.0 on the phone).

## 1.0.0 (2026-11-13)

The first release for every SM-A226B, after 0.6.206. In short:

- **Every SM-A226B**: the 128 GB phone as well as the 64 GB one (userdata and the eMMC are sized
  from the phone, by the rule of Samsung's PIT; tested on a 64 GB phone only).
- **Linux snapshots** restore and wipe on any SM-A226B, without a capsule made for one phone.
- **Linux data**: homes, accounts, settings and packages into another distribution or onto
  another Linux device, with `restore.sh`.
- **Copies protected with a password**, opened with `openssl` on any computer.
- **Files**: several entries at once, archives in and out, check and repair of F2FS and FAT.
- **Android**: Samsung firmware straight from its ZIP; LineageOS 20, AnyKernel3 and block-based ROMs;
  an offer to reset Android's data after a ZIP changed BOOT.
- **Code reviews** of the access gate and adb, flashing and installation, `distro.py` and
  `filesystem.py`, Linux backups, `platform/` with settings and saved BOOTs, and of everything new
  since 0.6.206: every finding fixed.

In detail, newest first:

### Fixes from code reviews

Found by automated code reviews (the changes of 0.6.198–0.6.206, and `distro.py`,
`filesystem.py`, `dm_linear.py`), checked in the code and fixed; tested on the computer, the app's
BOOT copy also on the phone.

- **Flashing**: a write cut short is undone at the next start only when the partition is a mix of
  that very image and its saved copy (page by page); a partition written another way since (Odin,
  a second flash) is left alone. A journal that cannot be read no longer hides the others.
- **Cache**: copies a write still needs count as the newest, so older ones go; with a wrong clock
  nothing is removed; only the newest downloaded recovery stays.
- **Settings**: a change no longer lands on userdata while cache was mounted read-only (it was lost
  at the next start); a read error is no longer taken for damaged settings.
- **Updates**: a public build (`0.6.NN-public`) sees newer releases.
- **UART console**: the settings are read only when someone presses Enter, not at every start.
- **Storage**: two USB drives, an empty card reader and a microSD card pulled out while mounted no
  longer stop every command; Cancel during a copy removes the half-copied files.
- **Linux systems**: a system is removed in one rename first, so a cut removal leaves no broken
  entry; a clean install keeps every file of the image store; a dd copy of userdata can be installed
  and switched to; the new account's home goes to the shared /home; saved Wi-Fi networks (also with
  a 64-character key) reach a system installed beside; the start check replays the ext4 journal;
  network and decompression errors give an answer instead of a traceback; pax rootfs archives of
  any size and Python 3.14's tar bounds.
- **App**: one copy of BOOT at a time; room is checked before the copy.
- **Found on the phone** (0.6.208): with cache and the card mounted read-only by the recovery,
  no copy was kept before a write, so a cut write of BOOT had no way back. The copy now opens them
  for writing, and a write with no room for any copy is refused. Checked on the phone: a write of
  the stock BOOT killed after its first MiB was put back to the Magisk BOOT by resume. The tidy at
  start removes descriptions of saved BOOTs whose image is gone.
- **Samsung firmware ZIP without room beside it** (0.6.218): when the card holding a samfw.com ZIP
  has no room for its tars (5.8 GB ZIP, 7.2 GB unpacked, on a 16 GB card), they are unpacked to
  userdata (A22xFirmware/), which the installation formats for Android at its end anyway. Userdata
  encrypted by Android cannot take them: the page says to format it in Wipe first. Checked on the
  phone: A226BXXSBDZC3 from the ZIP on the card, unpacked in 2 minutes, MD5-checked, 7 partitions
  written and read back in 5 minutes; stock Android started.
- **Fixes from the review of `platform/`, settings and saved BOOTs** (1.0.0), 15 findings:
  - **the password**: a cache that failed to mount was passed over like one without settings, and
    userdata without them opened the phone without its password; it now stays locked;
  - **root**: a vbmeta that could not be read counted as verification off, and a patched BOOT went
    in while it was on (Android then cannot open its data); it now stops. A reset of Android's data
    done in Wipe or by an installation counts as the one root needs;
  - **sound** in installed systems: the phone's ALSA profile entry is a link again (in the public
    sources it had become a plain file, and PipeWire found no speaker or microphone);
  - the first start of a system no longer leaves `policy-rc.d` behind (apt never started a service
    afterwards), keeps the resolver link across a retry, and makes launcher shims only where
    programs live (a launcher in a home could have root write into /etc);
  - a screenshot mounts a volume only under the operation lock; a BOOT kept on cache is written
    under a temporary name, so a cut write leaves nothing behind; cache is tidied from the copies'
    descriptions instead of reading every image, after the restart check at the start;
  - a damaged 7z says so instead of a traceback; Samsung's boot.img.lz4 is unpacked with a size and
    time limit; whole partitions are read in a loop that refuses a short read.
- **The 128 GB SM-A226B** (1.0.0): the recovery took the size of the eMMC and of userdata from
  the 64 GB phone and refused a 128 GB one before any installation. Samsung's PIT for this model
  gives every partition before userdata a fixed place and userdata the rest of the device, so
  only these two sizes differ: the eMMC is admitted from 64 to 128 GB and userdata's sizes follow
  it (stock: 8192 sectors short of the end; grown by a Linux image: 33). Tested on the computer;
  the 64 GB phone keeps its sizes. **Not tested on a 128 GB phone.**
- **Copies of Android protected with a password, on the phone** (0.6.236): five partitions saved
  encrypted (opens with openssl on a computer), shown closed after a restart, a wrong password
  refused, verified, and restored: a damaged vbmeta_system was written back and read back.
  An archive of /home/user (402 files) made in Files with the password and extracted again,
  identical; a Linux data backup with the password restored by hand on Ubuntu with `restore.sh`
  (the password, with a space in it, typed at its prompt).
- **Fixes from the review of 0.6.207–0.6.235** (0.6.236), 15 findings, all confirmed and fixed:
  - archives extracted in Files and Linux data no longer follow a hard link out of their folder or
    make device nodes, and a part of Linux data stays in its own folder (checked on the phone: an
    archive that wrote through a hard link is refused, the file outside unchanged);
  - packing keeps one chain of folders open at a time (1100 folders packed on the phone under a
    limit of 256 descriptors; before, about 1000 folders ran out);
  - a ROM's own installer runs first; the recovery writes a block-based ROM's images itself only
    when that installer fails, and names what it did not write (dtbo, vbmeta);
  - super is laid out for a ROM in one write, tried first on a copy of its metadata, so a failure
    leaves it as it was; a ZIP without logical partitions no longer reads super at all;
  - a partition image is read back from the storage, not from the page cache;
  - an encrypted copy on a full card stops at once instead of compressing the rest;
  - Linux data: a card that is only inserted is offered as a destination; more than three backups
    are reached on further pages; a failed restore removes its staging folder (password hashes,
    keys) at once; `restore.sh` keeps spaces in a typed password and upgrades Arch whole
    (`pacman -Syu`), never partially;
  - Delete in Files leaves a folder that is itself a mount point;
  - the Brotli decoder refuses bytes after the end of its stream (checked on the phone);
  - the Backup page says which copies the password protects; EFS and IMEI copies say they are
    saved without it.
- **Linux snapshots on every SM-A226B** (0.6.234): restoring and wiping no longer need a
  qualification capsule made for one phone's eMMC. That rule dates from when the recovery could
  hardly do anything; the build now admits these itself by the model, the partitions (number,
  name, internal eMMC, admitted size) and the hash of every pinned tool, while every archive is
  still read whole before a write, BOOT is admitted by its contents and every write is read back.
  A snapshot from another A226B with the same layout is accepted. Checked on the phone without a
  capsule: userdata erased, an Ubuntu snapshot restored and verified, Ubuntu started with its
  /home (402 files) and network.
- **A card open in Files becomes the backup store** (0.6.235): the Storage page failed with
  SD_ALREADY_MOUNTED_ELSEWHERE; it now lists such a card as not mounted, and Mount lets Files'
  mount go first. Restore reads its list again when you come back from Storage. Checked on the
  phone.
- **Copies protected with a password** (0.6.231, Backup > "Protect copies with a password"): the
  password is typed once and kept in RAM until the recovery restarts. Copies of Android's
  partitions, Linux data and archives made in Files are then encrypted (`NAME.tar.zst.enc`:
  AES-256-CTR, key from PBKDF2-HMAC-SHA-256 with 600 000 rounds, an HMAC-SHA-256 over the whole
  file). A protected copy is listed closed, with a lock; a tap asks for the password and opens it;
  a wrong password is said at once; one changed byte is found before anything is restored. The
  format is the one `openssl enc -aes-256-ctr -pbkdf2` writes, so a copy opens without this recovery:
  `head -c -56 NAME.tar.zst.enc | openssl enc -d -aes-256-ctr -pbkdf2 -iter 600000 -md sha256 | tar --zstd -x`,
  and `restore.sh` of Linux data asks for the password by itself. Not encrypted: copies of the
  identity partitions (EFS) and Linux boot + rootfs snapshots. Checked on the phone: a protected
  Linux data copy made, opened on a computer with openssl, listed closed after a restart, opened
  with the password and restored.
- **A password is typed as dots** (0.6.232): the character just typed is seen for a moment, then
  becomes a dot that springs in. A new password for copies and APatch's SuperKey have "Show".
- **Check and repair for F2FS and FAT** (0.6.231): `fsck.f2fs` and `fsck.fat` from Arch Linux
  ARM's signed packages (`tools/fetch-fsck-tools.sh` fetches and verifies them). Android's
  encrypted data is left to Android. A FAT repair is confirmed by a second pass that changes
  nothing. Checked on the phone on scratch filesystems.
- **Linux data: package lists of Fedora and Alpine** (0.6.231): dnf5's own record of what was
  asked for, and apk's world. openSUSE and dnf4 keep theirs in SQLite, which the recovery cannot
  read. Not yet run against a real Fedora or Alpine system.
- **Linux data** (0.6.226, Backup > Linux data): what is one's own in a Linux system, without the
  system: home folders, accounts (with passwords and admin right), settings (host name, language,
  time zone, Wi-Fi and Bluetooth, SSH host keys) and the list of packages, each chosen by itself,
  into one archive on a card or stick (A22xDataBackups). It restores into whatever Linux is
  installed next: missing accounts are made, homes go to the account of the same name, packages
  are installed under the names the new distribution gives them and the ones it lacks are named.
  The archive carries its own restore.sh, so it restores on any other Linux device as well
  (`sudo sh restore.sh ARCHIVE`). An account that is already there keeps its password; installing
  packages never removes one that is installed; the kernel, firmware, base and network plumbing of
  the source system are not carried over.
  On the phone (0.6.227 to 0.6.230): the Arch Linux ARM of 2026-11-03 restored to userdata; its
  data saved from the menu (2 accounts, 1.4 GiB of homes, 5 Wi-Fi networks, 49 packages: 886 MiB
  in 40 s); userdata formatted; Ubuntu 26.04 with Phosh installed from a file and started; the data
  restored into it in 2 minutes: all 372 files of the homes byte for byte, owners moved to the
  accounts of the same name (the UIDs were the other way round), the missing account made, host
  name, Wi-Fi networks and SSH key in place, 38 packages there and 3 Arch-only ones named; Ubuntu
  started again with it all.
- **Files and folders into an archive, and out again** (0.6.225): in Files, a long press, the
  entries chosen, "Archive" puts them into A22xArchives/FOLDER-DATE.tar.zst on an SD card or a stick
  (tap the destination to change it); owners, permissions, times and links are kept. "Extract here"
  on such an archive (or any .tar, .tar.gz, .tar.xz) unpacks it into a new folder beside it, never
  outside that folder. The archive is portable: it opens on another A22x the same way, or with
  `tar --zstd -xf` on a computer; a short manifest after the zstd stream says what is inside.
  Checked on the phone: two folders archived on the card and extracted, every file identical.
- **Several files at once in Files** (0.6.222): a long press on a file or folder selects it;
  taps add and remove more; "Select all" / "Select none"; "Delete selected" deletes the files and
  the folders with everything in them (removed by descriptor: a symlink is removed, never
  followed; a folder holding another mount stays), after a 3-second hold, and names what could not
  be deleted. Checked on the phone on the SD card.
- **A hold acts as soon as it is full** (0.6.222): every "hold N seconds" button starts its action
  with the finger still down, instead of waiting for the lift. Checked on the phone: the delete ran
  at 4.3 s of a 6-second touch.
- **A ROM's BOOT changed after it was signed** (0.6.221): LineageOS 20 for A226B ships a boot.img
  whose AVB hash no longer fits its contents. The recovery took it for no BOOT of this phone: no
  keep-recovery mark, no format advice, and the restart into the system was refused ("no bootable
  system on userdata"). Such a BOOT is now read as changed after signing; its kernel and ramdisk
  are still checked by decoding them, and the vbmeta partition itself stays strictly checked.
- **A ZIP's own installer shows its progress in percent** (0.6.221), not as "200 B / 1000 B", and
  no speed is made up from it.
- **LineageOS 20 for A226B installed by its own update-binary** (edify, raw images into
  system, vendor, odm, product and boot): the whole ROM in 80 seconds, `script succeeded`.
- **After a ZIP changed Android's BOOT** (0.6.220): on this Samsung Android starts with a changed
  BOOT (a kernel, Magisk or APatch) only after its data is formatted. The result page says so,
  offers "Format data for Android" in place of the restart, and a restart asked for before is not
  started. Checked on the phone with an AnyKernel3 kernel ZIP for SM-A226B (BakaSU + SUSFS
  v1.4.0): the device check passed, only boot changed, its kernel is the release's Image.gz byte
  for byte; after the format stock Android A226BXXSBDZC3 started with `4.14.186 (A226B@a22x)`.
- Under a minute left, the progress page shows seconds ("About 25 s", rounded up to 5 s).
- The native ROM installation shows real sizes and speed per partition, not a fraction as bytes.
- The note after a firmware installation names the kept BOOT "the previous BOOT", Linux or not.
- **Block-based ROMs installed by the recovery itself** (0.6.217): a ZIP with full block OTA images
  (`*.new.dat` or Brotli `*.new.dat.br` with transfer lists) is written by the recovery, image by
  image into its logical partitions laid out for the ROM, each read back, then the ROM's boot.img
  when it is a BOOT of this phone; the ZIP's own updater is not run. A static Brotli decoder
  (tools/brotli_dec.c on google/brotli 1.1.0) comes with the image. Checked on the phone with the
  KKRT One UI 6.1 port: 5.5 GB written and read back; it then stopped at Samsung's Secure OS, which
  refuses its trusted apps on this phone's bootloader (binary 11).
- **What is inside an archive** (0.6.215): Flash a partition opens a ZIP, a Samsung tar or a 7z and
  lists its images with the partition each is for (a ROM's boot.img goes to boot, vendor.img to
  super/vendor), and says when the ZIP installs itself as a whole ROM; the review names the image
  inside and its own size. Checked on the phone with the KKRT ROM.
- **Linux backup on a grown userdata, and Samsung-style block ROMs** (0.6.213): a userdata grown
  to the end of the eMMC by a Linux installation is admitted by the Linux backup (on the owner's
  phone it was refused); restore and wipe need a new qualification capsule. A ROM ZIP whose
  installer writes block OTA images (transfer lists) gets super laid out for it first, when a
  partition is too small (a One UI 6 port made from the A06 has a 263 MB odm, this phone 4.3 MB),
  and the review says how; the installer writes the logical partitions through exact device-mapper
  mappings (the loop devices before ran to the end of super, so a write past a partition's end
  overwrote the next ones).
- **From the review of Linux backups, the display and the clock** (0.6.211): the Linux wipe could
  never format userdata (it held the device exclusively while mke2fs needed it too; reproduced and
  fixed on the phone); Linux snapshots are offered only on the userdata geometry they were qualified
  for (a userdata grown by a Linux installation is not, so they are not offered there); bootimage.py
  is part of what the qualification pins; plans are timed by the boot clock; archives on exFAT are
  not taken for changed; a mount hidden under another is not taken for the card; the display comes
  back when its crash guard died while dark; time servers' answers are bound to the request (checked
  on the phone); only the phone's own misc is read and cleared; a damaged BOOT in a copy gives an
  answer instead of a traceback.
- **From the review of access, adb and Android installs** (0.6.210): an installed image's links
  can no longer lead the adapter, which runs as root, to empty or write the recovery's own files
  (every path is resolved inside the image, as the system itself sees it); adb always asks the
  recovery password; approved computers are never dropped from cache and are loaded before the
  first connection; data from the computer is acknowledged when taken (a 300 MB push kept adbd at
  25 MB on the phone); a computer that vanishes ends its connection within a minute; a cut push
  leaves no open file or part file; USB endpoints are never closed under another thread; OTA
  payloads are read with the right protobuf fields; the app's hold-to-confirm is timed by the clock
  and its root commands really time out.
- **From the review of flashing, installation and copies** (0.6.209): a tar image can no longer
  write outside its folder (absolute names, `..`, a file over a link); another phone's Android data
  is never restored here; an old Android copy in a folder follows the archive's rules (locked
  partitions left, BOOT kept); a failed write inside super puts its copy back; progress output that
  nobody reads no longer stops a write (checked on the phone); old installation journals are pruned;
  an unreadable plan from the app can be forgotten; a non-list "wifi" in the app's handoff no longer
  loses the language and time zone; a tar with a folder beside its disk image imports; diagnostics
  with long logs are trimmed instead of failing.
- **Switching systems**: an account made in one system (a "New user" of a system installed
  beside the others) is added to the system switched to, when its name, UID and group are free
  there, so it no longer locks the others out; the shared /home is checked when an installation
  beside the others is planned, not at its end.
- **More from the review of `distro.py` and `filesystem.py`**: file modes despite the recovery's
  umask (new folders, `resolv.conf`), FAT32's 4 GiB limit checked before a copy or sideload, a
  download stays on the card that holds the images, status reads BOOT once and answers for
  Android's data, a system's platform files are compared as the final check compares them, a failed
  import leaves no unpacked tree, a daemon of the setup no longer holds the installation, and Files
  formats Android's userdata with the stock f2fs features.

## 0.6.198 to 0.6.206

- **Android keeps its data across restarts after a reset** (0.6.206). The reset of Android's data
  left zeros on `metadata`, and Android was trusted to make its filesystem again. A Treble GSI did
  not: it put a RAM disk on `/metadata` instead, so the key of the encrypted data lived in RAM, and
  after the next restart Android found no key and asked for a reset again (seen with Evolution X
  11.11, with and without root). The reset now leaves an empty ext4 there, as the phone's fstab
  describes it. A phone set up by an older build needs one more reset.
- **The installer app is small** (0.6.206): about 0.4 MB instead of 64 MB. It downloads the
  recovery from its release here and the Linux BOOT from the catalog's address, each checked
  against the SHA-256 written into the app, and only when it is about to install them.
- **The app updates itself** from the newest release on GitHub (checked, installed with root), and
  **keeps Android's BOOT on cache** by itself whenever it opens and Android starts: Magisk's copy
  of the original BOOT when there is one, else the BOOT there, marked with its root.
- **The app's home page fits one screen**; its six small tiles are of one size.
- **Evolution X 11.11** (without Google services) started on the phone; the catalog says so.
- **Mount userdata from an Android image's page** (0.6.204): reached through Install > Android,
  the button stayed off because the state of userdata was never read there.
- **Updates in Settings** (0.6.201): one page says which recovery is installed and which is
  published on GitHub, and whether BOOT holds the current Linux release. An update is downloaded,
  its SHA-256 and contents checked, and then written through Flash a partition: reviewed, the old
  content saved first, a hold to write.
- **Cache tidies itself at every start** (0.6.201): older copies of recovery and BOOT, BOOTs kept
  twice, older rooted BOOTs and older published Linux BOOTs go. The settings, the stock BOOT and
  the newest copies of recovery and BOOT stay.
- **ZIP installers are held tighter** (0.6.201, audit): the room is entered by `pivot_root`
  instead of `chroot`, without network, and without the rights to make device nodes, load kernel
  modules, raw I/O, ptrace or restart the phone; the bootloader chain, the modem, the identity
  partitions and the recovery are compared before and after, and a change fails the run.
- **adb over USB comes back by itself** (0.6.201): after a refused connection or a restart of the
  computer's adb server, the phone stayed "offline" until the cable was pulled.
- **Android's partitions inside super in Files** (0.6.199): `system`, `vendor`, `product`
  and `odm` are volumes of their own, opened read-only through a read-only
  device-mapper table, as Android itself maps them. While one is open the kernel holds
  super, so nothing writes super under it; an installation that needs super closes them
  first. On the phone: crDroid's system opened from Files, its `build.prop` read.
- **Cache is checked at every start** (0.6.198), as Android does: it had been mounted
  187 times without a check.
- **Audit fixes** (0.6.200):
  - The password could be passed: when the settings that hold it were not in RAM
    within 30 s, or were damaged, SSH, UART and adb were let in, and the interface
    showed itself unlocked. Now the recovery and the gate stay locked; damaged
    settings can be erased only together with userdata, as Android's reset does.
  - A BOOT or recovery image that named only the MT6833 chip was accepted, so one
    for another phone with the same chip could be flashed. Now it must name the
    SM-A226B.
  - A failed write puts the saved copy back at once, and a write cut short by a
    power loss is finished or undone at the next start.
  - `tools/build-image.sh` checks the build number before it removes its folder.
  - `FLASH_API.md` describes writing the recovery itself.

## 0.6.182 to 0.6.197

- **Why Android did not start** (0.6.183). The log of Android's kernel
  outlives a restart in the phone's memory. The recovery reads it at its start
  and, when Android's last start ended by itself, opens a page that says why,
  with the kernel's own lines: an Android that needs a newer kernel than the
  phone's (Google's Android 15 image asks for 4.19, this phone's Android
  kernel is 4.14), Android's init giving up, or a kernel panic. The page opens
  once for each such start, and the whole log goes with Export diagnostics.
  Before this the reason could only be read over a serial cable.
- **The right Linux BOOT for a new system** (0.6.182). An installation takes
  the BOOT release this recovery was made for: kept on cache, else downloaded.
  An older Linux BOOT that the phone keeps is used only when the release cannot
  be had, and a clean installation replaces an older Linux BOOT that is there.
  Before, the newest BOOT on cache won, and that could be one from an old test.
- **One battery percent for the recovery and the installed systems** (0.6.196,
  recovery kernel #137, BOOT v147 with kernel #138). The kernel's gauge keeps
  the percent it shows in the PMIC, in the byte where Android's gauge keeps its
  own, and starts its count from there while the measured voltage does not
  contradict it; the interface shows that number as it is. On the phone the
  recovery kept 94 %, Debian started from 94 %, went to 93 % under load, and
  the recovery started from 93 %. Builds 0.6.182 to 0.6.193 had the wrong
  register and showed a number of their own; 0.6.192 and 0.6.193 said the
  register could not be written, which was a mistake of the test.
- **The Linux BOOT a new system gets is v147** (0.6.196), whose kernel has that
  gauge.
- **A system that has started is no longer called untested** (0.6.196). The
  list of systems said "boot not yet tested" of every system for ever. A
  system installed by this build notes its own start, and the list reads it.
- **Wi-Fi with IPv4 in a system set up "as in the image"** (0.6.197). A system
  without NetworkManager whose setup needed no network (Debian 13 from the
  catalog, "as in the image") joined Wi-Fi at its start but got only IPv6:
  the script that applies a DHCP lease was written only when the setup itself
  used the network.
- **A full cache gives up older published Linux BOOTs** (0.6.197). Every
  installation keeps the BOOT it replaces on cache, and three Linux BOOTs, the
  stock BOOT and a rooted one filled 160 of its 200 MiB. When room is needed,
  a kept Linux BOOT that is an older release of the mainline project goes, as
  it can be downloaded again; the current release and a BOOT of one's own
  build stay.
- **A pushed file is flushed** (0.6.185). `adb push` to the recovery says
  "pushed" only after the file is on the storage.
- **An image that brings its own Phosh** (0.6.186 to 0.6.188), found with
  Manjaro ARM Phosh on the phone. Such an image has no greetd, which the
  recovery uses for the automatic sign-in, so Phosh stayed disabled and the
  phone stopped at a text login: the image's own `phosh.service` is now used
  for the chosen account. Its Mesa (24.0) keeps this phone's GPU path under the
  name `mediatek`, not `kmsro`: asked for the wrong name it drew in software,
  and Phosh's buttons answered late or not at all. Every session now asks the
  installed Mesa for the name at its start. And phoc's wlroots fix for this
  phone, which was built only where the recovery installed the desktop, is
  now built for such an image too when its phoc needs it.
- **Catalog.** Google's Android 15 images are gone from it: they cannot start
  on this phone's Android kernel.
- **A warning for Android 15 and newer** (0.6.193). The review of an Android
  image or ROM file now says when it holds Android 15 or newer: Google's own
  builds need kernel 4.19 and restart for ever on this phone's Android kernel
  4.14, while ROMs made for older phones (Treble GSIs) start. It is a warning,
  not a refusal.
- **Refusals in your language** (0.6.191). The 33 reasons for which an image
  is refused before anything is written (a damaged or cut-short image, one for
  another phone, a broken device tree or vbmeta) were shown in English only.
- **Plasma Mobile's keyboard on Debian and Ubuntu** (0.6.191). The keyboard is
  still a Qt 5 program there and needs Qt 5's Wayland plugin, which is only
  recommended: it now comes with Plasma Mobile.

## 0.6.176 to 0.6.181

- **Screenshot** (0.6.176): Volume down and Power together, in either order.
  The PNG is packed and goes to `A22xScreenshots` on a USB drive or an SD
  card, else to cache, else to RAM until the restart.
- **Flashlight** (0.6.176, brightness in 0.6.177): the camera's LED from the
  home page, the power menu and Settings, in every level the LED has (13, up
  to 175 mA, the current of Samsung's own factory torch). The level is kept;
  a power action switches the light off first.
- **Battery level** (0.6.178): the interface keeps its own estimate. The
  kernel's gauge starts from one voltage reading taken under load, which can
  be 30 points off in the flat middle of the curve; the estimate takes the
  changes from the kernel's charge counter and its position from the voltage
  corrected for the current, and learns the phone's real series resistance.
- **A copy of Android says how much room it needs** (0.6.178) before the
  first byte is written: samples of each large partition are packed the way
  the archive packs them. Too little room is refused at once, with numbers.
- **Android's data without decryption** (0.6.178): `metadata` and `userdata`
  can go into a copy as they lie on the phone, encrypted, only together and
  only when chosen. What the cell erased reads as zeros, so a copy takes
  about what the data takes. A restore zeroes ranges through the kernel.
  Android opens restored data only while the phone's secure hardware still
  holds the keys it was made with; a start of Android has not proved this yet.
- **The Linux BOOT comes by itself** (0.6.178): a new system on a phone whose
  BOOT holds Android's kernel takes a Linux BOOT kept on cache, else the
  mainline project's release, checked before anything is erased and written
  once the system is in place.
- **What started on this phone** (0.6.178): catalog entries of GSIs carry the
  result of a start on an SM-A226B where one was made.
- **A factory reset asked for in Android's settings** (0.6.179) opens the
  page that erases Android's data by itself; before, the request stayed in
  `misc` and the bootloader came back to the recovery at every start. BOOT is
  not touched, so a root in it stays for the fresh Android.
- **Several ZIPs in one go** (0.6.181), as TWRP adds more ZIPs: each is
  reviewed when it is chosen and joins a list of up to six; one hold runs
  their installers in order and stops at the first that fails, and the result
  says what became of each. A restart of the system afterwards can be asked
  for; it counts down ten seconds and can be stopped.

## 0.6.124 to 0.6.175

### Flashing

- **Flash a partition**: BOOT, RECOVERY, DTBO, vbmeta, vbmeta_system,
  vbmeta_vendor, super, prism and optics, from microSD, a USB stick or
  `userdata`; raw, sparse, gzip, LZ4, XZ or ZSTD. The old content is saved
  first (on the SD card, or in `userdata`'s image store), and the partition is
  read back after writing. RECOVERY and BOOT were flashed this way on the
  phone (2026-11-10).
- **Logical partitions inside super** (`system`, `odm`, `product`, `vendor`):
  an image (a GSI's `system.img`, raw or sparse) goes into one of them; a
  larger image makes the partition grow into super's free space within its
  group, every copy of super's metadata is rewritten and read back. A small
  partition's content is saved first, and the same image is recognised as
  already there. Checked on the phone on `odm`: written, read back, restored
  from the saved copy, super's metadata unchanged (2026-11-10).
- **Wipe** (Install → Wipe), as in TWRP: cache without the recovery's own
  folder (its settings, keys, Wi-Fi networks, plans and scripts stay), or a
  whole volume in Files. Checked on the phone (2026-11-10).
- Images are judged by their **contents**, not by a list of approved hashes
  (`bootimage.py`): a BOOT or recovery image must be complete (the kernel
  unpacks to its end, or its AVB hash matches) and made for this phone (the
  header board `SRPTL28A011`, the device tree, or the ramdisk's
  `ro.product.bootimage.device=a22x`); the check page shows what is inside,
  for example `Linux 7.2.0-a22x+ / Samsung Galaxy A22 5G (SM-A226B)`. A DTBO
  must be a valid DT table and a vbmeta a valid AVB image. An image for another
  phone, or a damaged one, is refused before anything is written.
- **Restart into the system** checks a changed BOOT, DTBO or vbmeta the same
  way, so a stock Android BOOT, a Magisk-patched one or a new Linux kernel needs
  no update of the recovery. A write that stopped part way is caught by the
  kernel stream or the AVB hash. Linux installations accept any complete Linux
  BOOT for this phone whose kernel release matches the platform modules
  (`7.2.0-a22x+`).

### Android

- **Images from archives.** An image is flashed straight from a ZIP
  (`system.img`, its only image, or one chosen by name, its CRC checked) and
  from Samsung's firmware tars (`AP_….tar.md5`: read in place through lz4);
  nothing is unpacked beside it.
- **Samsung firmware** (Install → Android), the way Odin flashes it: the AP
  file is chosen, and the CSC (or HOME_CSC), BL and CP beside it are found.
  Every file's MD5 is checked; `super`, `boot`, `dtbo`, `vbmeta` and
  `vbmeta_system` are written from the AP and `prism`, `optics` from the CSC,
  each image checked as it is read and read back after writing. This recovery
  stays; the bootloader chain (BL, `*-verified`, `tzar`), the modem and the PIT
  are never written. Then, as stock recovery does after Odin, `userdata` is
  formatted for Android (f2fs with the features of Samsung's own
  `userdata.img`: encrypt, extra_attr, project_quota, quota, verity,
  compression, checked after formatting), the start of `metadata` is erased
  (Android creates it again) and cache is wiped but for the recovery's folder.
  A Linux BOOT is saved on cache first.
- **The image catalog has filters**: category (Linux / Android), Android
  version, type (AOSP / Google apps), region (when there are several) and "For
  this phone / All phones". It lists Google's GSIs for Android 13 to 17; 13 to
  15 support this phone's vendor (Samsung's Android 12 vendor, FCM level 5), 16
  and 17 are made for newer vendors and are marked "May not start". An image is
  downloaded into the store, its SHA-256 checked.
- **GSI installation**: `system.img` from the ZIP goes into `super/system`,
  `vbmeta.img` (verification disabled, as Google flashes it) into `vbmeta`, and
  `userdata` is formatted for Android. A GSI starts with Samsung's BOOT and
  vendor, so Samsung's firmware comes first; otherwise the installation does
  not start.
- **`android_rom.py`** reads ROM packages as data, never running update-binary:
  `payload.bin` (full OTAs: REPLACE, REPLACE_XZ, REPLACE_BZ, ZERO, DISCARD, every
  operation's and partition's SHA-256 checked), block-based OTAs, image ZIPs and
  GSIs; the bootloader chain and the modem are refused.
- **Root** (Android → Root, 0.6.158): the recovery asks GitHub for the newest
  Magisk release, downloads the APK checked against the SHA-256 GitHub states,
  and patches the BOOT on the phone with Magisk's own `boot_patch.sh`, its
  `magiskboot` and `busybox` (as in a recovery: `BOOTMODE=false`, `KEEPVERITY`
  and `KEEPFORCEENCRYPT` on; `abort` only reports and unmounts nothing) in a
  private tmpfs. The patched BOOT is checked (same phone and kernel,
  `.backup/.magisk` in the ramdisk), kept on cache and written as any BOOT; the
  BOOT that was there is kept on cache first, so "Remove root" flashes the stock
  one back. Magisk 31 puts no app into BOOT: the Magisk app is installed in
  Android, and Magisk modules in it. KernelSU and KernelSU Next are not offered:
  their modules load only into GKI kernels (5.10+), and this phone's Android
  kernel is 4.14.

- **On the phone (2026-11-11):** Magisk 31.1 installed from Root; Android
  started and `su` gave a root shell. On this Samsung the first root needs
  verification off in vbmeta and Android's data erased once (shown before the
  hold). After that one reset BOOT went Magisk, stock, APatch, stock, Magisk
  and Android kept its data every time.
- **APatch** (0.6.162): KernelPatch goes into the kernel inside BOOT, by the
  steps of the APatch app's own `boot_patch.sh`. The APK's `kptools` needs
  Android's linker, so the recovery carries `kptools` built from KernelPatch's
  source (`apatch/build-kptools.sh`, inputs pinned by SHA-256) and its `kpimg`;
  nothing is downloaded. The SuperKey is typed on the phone, reaches the
  helper in a file of the private RAM folder and is kept nowhere. Checked on
  the phone: KernelPatch 0.13.9 answered from the running Android kernel and
  accepted only the right SuperKey.
- **ZIP with an installer** (0.6.164, TWRP's Install): a flashable ZIP's own
  `update-binary` runs as root in a room of its own (new mount and process
  spaces, a tmpfs root, a busybox shell with `getprop`). Its `/dev` holds only
  boot, dtbo, the vbmeta partitions, super, prism, optics and super's logical
  partitions; the bootloader chain, the modem, this recovery, `userdata` and
  the recovery's folder on cache are out of its reach. The BOOT there is kept
  on cache first, and the result names the partitions that changed. Checked on
  the phone with Magisk's ZIP. For an installer that is a program (edify) the
  room holds Android's property area at `/dev/__properties__` (0.6.167), with
  the phone's names and what the installed Android's `build.prop` files say;
  a ROM package that maps super's partitions itself (edify's
  `map_partition`, `update_dynamic_partitions`) finds the device mapper and
  the nodes it waits for (0.6.172), and what it leaves mapped is removed
  afterwards. Checked on the phone with the updater of a LineageOS 23.2
  package and scripts of our own that write nothing; a whole ROM package has
  not been installed this way yet.
- **The catalog lists LineageOS** 22.2 (plain and with Google apps) and 23.2,
  the GSIs AndyYan publishes, each pinned by SHA-256.
- **Cache looks after itself** (0.6.162): when room is needed, the second copy
  of the same BOOT, older copies of a partition kept before a write and older
  BOOTs with root are removed; the stock BOOT, a Linux BOOT, settings, keys
  and Wi-Fi networks stay.
- **Back returns to the page before** (0.6.161), from every page: the pages
  passed are remembered, a Back pressed while a page is still being read is
  made after the read, and a read that ends for a page already left opens
  nothing.

- **Restore and Verify have two categories, Linux and Android** (0.6.174).
  Copies of Android's partitions are looked for on every mounted SD card and
  USB drive; a card that is not mounted is a row of its own, and a tap mounts
  it read-only and searches it. Without storage for Linux snapshots the page
  opens on Android. The page of a copy shows its partitions (a tap leaves one
  out), checks the copy, restores it by a hold and deletes it.
- **A copy of Android is one compressed archive** (0.6.174): `NAME.tar.zst`
  in `A22xAndroidBackups`, a tar of the partition images and a manifest,
  packed by zstd on every core. A skippable frame after the zstd stream holds
  the manifest again, so a list of copies reads a few kilobytes, and on a
  computer plain `tar --zstd -xf` unpacks the archive. A restore checks the
  whole archive first, writes only the pieces that differ and reads each
  partition back. Recovery and cache are in no copy. The BOOT that was on the
  phone is kept on cache, and a restored Android BOOT gets the mark that
  keeps this recovery. The bootloader locks dtbo and vbmeta while the phone
  runs: when they differ they are left as they are (and with verification on
  in vbmeta the restore refuses before it writes). Folder copies made before
  stay readable. On the phone: super, 6.9 GiB, became 2.93 GiB in about two
  minutes; the seven other partitions, 768 MiB, became 410 MiB; restoring an
  identical copy wrote nothing (the partitions' write counters did not move);
  after the stock BOOT was flashed, a restore rewrote 15 MiB of 32 and the
  SHA-256 of BOOT matched the copy again.
- **"From a file" opens a sheet that asks where the file is** (0.6.174): the
  SD card and USB drives; a tap mounts the one chosen read-only and opens its
  folders, and Back from its top folder returns to the sheet. On a phone whose
  userdata holds Android nothing needs mounting: a clean Linux installation
  is planned on the partition as it will be once formatted, and the format
  itself waits for the confirmed start of the installation. When BOOT holds
  Android's kernel, the New system page says so at once and leads to Flash a
  partition (0.6.175): Linux starts with its own BOOT. Since 0.6.178 the
  installation takes that BOOT with it (see below).
- **"ROM from a file"** in the Android menu (0.6.174): the file is chosen on
  a card, a stick or cache, and the recovery opens the review that installs
  it: a ZIP with an installer, a system image (raw, sparse, xz, gz, or a ZIP
  or 7z that holds one) or Samsung's firmware; a `payload.bin` update for
  phones with two slots is refused with an explanation. Checked on the phone
  up to the review pages.
- **The catalog shows the category of what is being installed** (0.6.174):
  only Linux from New system, only Android from the Android menu, both from
  Home.
- **`adb sideload` also works with Android on userdata** (0.6.173): the file
  goes to the store on a card (or to `cache:/sideload` without one), and a ZIP
  opens its review at once, as TWRP's sideload does. Checked on the phone to
  the end of a test installer.
- **An Android image is downloaded on a phone that runs Android** (0.6.170).
  Saved images lived only beside the Linux systems on userdata, so a phone
  with Android there had no place for a download. Now the store is the same
  folder, `.a22x-images`, on an SD card or a USB drive when userdata holds no
  Linux: the page says "Download to the card", the helper mounts the card for
  the download and leaves it read-only, and the installation is reviewed from
  that card. Linux images keep their place on userdata. Checked on the phone:
  LineageOS 22.2 downloaded to the SD card, its SHA-256 equal to the
  catalog's, and the review of its installation opened; the installation
  itself, which erases Android's data, has not been run.
- **A backup is renamed and deleted on its page** (0.6.167, as on TWRP's
  Restore page): Restore > a backup > Rename, or hold Delete for 3 seconds. The
  backend touches only a folder that loads as a finished backup, and deletes
  it only under its own name. A copy of phone partitions is deleted the same
  way from its list. Checked on the phone on the SD card.
- **Settings are reset** (0.6.167, TWRP's Restore defaults) by a hold at the
  end of Settings: theme, terminal colours, animation, navigation, vibration,
  screen timeout, brightness and refresh rate. The language, the time zone,
  the password with its lock mode, Wi-Fi networks and keys stay.
- **A card is partitioned** (0.6.167, TWRP's Partition SD card): Install >
  Wipe > Partition a card. `sdcard.py` writes a new MBR table with a FAT32
  partition for files and, on request, ext4 for Linux and swap, on 4 MiB
  borders, and makes the filesystems with the tools in the image. Only the
  card in the slot and USB drives are offered; a card that is mounted, held,
  shared over USB or write-protected is refused, and the apply is bound to the
  card as it was shown. On the phone the whole path was run on a loop device
  over a file in RAM (table, kernel reread, `mkdosfs`, `mkfs.ext4`, `mkswap`,
  then `blkid`, mounts and `fdisk -l`); no real card has been erased yet.
