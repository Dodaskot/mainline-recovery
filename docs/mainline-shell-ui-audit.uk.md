# Аудит Recovery UI і перенесення у Mainline Shell

Дата: **1 грудня 2026**. Базовий код: `e245af36260c588338debaebdff7b7cb007ec496` (`e245af3`).

Це доказова інвентаризація наявного Recovery UI та меж його повторного використання. Вона не стверджує, що всі компоненти вже працюють у Linux-сесії. Усі 101 значення `enum Screen` збережені у [машинному реєстрі](mainline-shell-components.json); нижче є повна таблиця, щоб під час перенесення не втратити жоден екран.

## Висновок

Наявний Recovery UI вже містить дизайн і значну частину поведінки мобільної оболонки: головний екран, жести, шторку, recent cards, lockscreen, файловий менеджер, термінал, браузер, плеєр, фото, теми та апаратні налаштування. Переписувати ці компоненти з нуля не потрібно. Потрібно відокремити їх від recovery runtime і додати системні можливості звичайної користувацької сесії.

На baseline основний інтерфейс — один C-процес із внутрішніми екранами. Він відкриває framebuffer/DRM та evdev, запускає Python-помічники і використовує root-owned runtime. Наявний browser Wayland compositor є вузьким мостом для Chromium, а не готовим менеджером вікон. Для оболонки доцільно використати підтримуваний Wayland compositor і перенести чинний UI в клієнтський backend, залишивши primitives, shaders, навігацію й моделі стану спільними з recovery.

## Як читати докази

- **Код є:** прочитано renderer, обробники та/або backend. Це не автоматичне підтвердження сценарію на телефоні.
- **Host-tested:** є конкретний результат тесту на комп'ютері; він не підтверджує роботу hardware або user session на телефоні.
- **Device-verified:** є конкретний телефонний receipt, версія і сценарій. Старий звіт не доводить сьогоднішній стан усіх функцій.
- Baseline-інвентаризацію виконано читанням коду; функції recovery на телефоні повторно не перевірялися, телефон не змінювався. Нижче окремо наведено власні host-тести нових desktop adapters. Їхні результати не поширюються автоматично на 101 recovery-екран.

`ui/README.md` описує старий стан v0.5 і частково застарів. Наприклад, там написано про відсутність input hotplug і DRM; чинний `recovery_ui.c` уже робить input rescan, має DRM presentation і окремий GPU scanout path. Інвентаризація спирається на код, а не лише README.

## Масштаб і компоненти

У `ui/recovery_ui.c` на baseline 15 400 рядків і 101 значення `enum Screen`. Безпосередньо у `ui/` — 108 `.c`/`.h` файлів; окремо розташований `ui/gpu/`. Логічне полотно `CW=720`, `CH=1600`; багато координат фіксовані. Масштабування кадру саме по собі не замінює responsive layout.

Публічні вбудовані теми: **Graphite, Daylight, Aurora, AMOLED** (`ui/theme.h`). Є імпорт, власний редактор і фон із фото; десять схем кольорів термінала. Мови: **en, uk, de, es, fr, pl** (`ui/i18n_data.h`). Приватна тема Windows 7/Aero не є п'ятою публічною темою.

| Підсистема | Що вже є в recovery | Що треба для user session | Джерело |
|---|---|---|---|
| Головний екран | Картки систем/інструментів, CPU/RAM/status, стилі, іконки | Каталог і запуск програм поточної Linux-сесії | `ui/shell_ui.h`, `ui/recovery_ui.c` |
| Навігація | Жести, нижні кнопки або off, історія, анімації, інерція | Зв'язати з зовнішніми вікнами й compositor focus | `ui/shell_ui.h`, `ui/kinetic_scroll.h`, `ui/test_nav_ui.c` |
| Recents | Знімки, гортання, swipe-up close, Clear all, повернення стану | Реальні toplevels, activation/close/minimize; поточні 8 cards є внутрішніми екранами | `ui/recents_ui.h` |
| Шторка | Часткове/повне розгортання, Wi-Fi/BT, звук, яскравість, ліхтарик, media/progress card | Системні адаптери; Notification D-Bus service окремо | `ui/shade_ui.h`, `ui/media_ui.h` |
| Lockscreen | Час/дата, frosted backdrop, swipe, пароль/PIN-режим, policies | PAM і compositor session lock; crash-safe блокування | `render_lockscreen`, `settings.py:derive/matches` |
| Теми | Чотири вбудовані, імпорт/видалення, редактор, шпалери, палітри термінала | XDG storage; публічні licensed assets | `ui/theme.h`, `ui/theme_editor.h`, `themes.py` |
| Скло | Shader/material, заломлення, тіні, спектральні краї, налаштування, GPU helper/fallback | Wayland presentation замість recovery scanout service; вимірювання end-to-end | `ui/gpu/`, `ui/glass_*`, `gg_device_start`, `present` |
| Нахил/світло | IIO discovery, mount matrix, фільтр, 100 Hz buffer, replay/trace | Дозволений sensor access, співіснування з sensor service | `ui/motion_ui.h`, `ui/motion_sample.h` |
| Файли | Томи/теки, RO/RW, copy/tree, rename/delete, multiselect, symlink/metadata, архіви | HOME/XDG directories, UDisks2; recovery tokens не є user filesystem API | `filesystem.py`, `file_archive.py`, файлові екрани |
| Редактор | UTF-8, cursor, scroll, screen keyboard, save/discard, stale hash protection | Desktop clipboard/selection, shaping/fallback; поточний ліміт 64 KiB | `FILE_TEXT`, `FILE_EDIT`, `TEXT_LIMIT` |
| Термінал | Справжній PTY, інтерактивний shell, ANSI/UTF-8, scrollback, themes | PTY поточного користувача; terminal model лишається VT100 subset | `terminal.py`, `ui/terminal_ui.h`, `ui/terminal_model.h` |
| Браузер | Chromium, до 12 вкладок, URL/search, downloads, fullscreen/floating, cookie persistence | Native runtime або адаптований bridge; не root chroot startup | `ui/web_ui.h`, `web_session.py`, `web_launch.py`, `web_signins.py` |
| Медіа | FFmpeg, music/video queue, seek, PiP, media card, outputs | Native dependencies, PipeWire/PulseAudio, MPRIS, системний BlueZ | `ui/player_ui.h`, `media/`, `media_service.py` |
| Фото | Fit, double-tap zoom, pan/swipe, rotate, slideshow, details, wallpaper | User-compatible sandbox; decoder libraries | `ui/photo_ui.h`, `media/` |
| Wi-Fi | Scan, hidden SSID, connect/forget/saved networks, status | NetworkManager; не запускати другий supplicant/DHCP | `wifi.py`, `ui/wifi_ui.h` |
| Bluetooth | Scan/pair/PIN/confirmation/connect/forget, type/battery, audio outputs | Системний BlueZ; без власного recovery daemon/chroot | `ui/bluetooth_ui.h`, `media_service.py`, `bt_pairings.py` |
| Звук | Volume/mute, speaker/wired/Bluetooth routes, hardware keys, floating panel | PipeWire/WirePlumber або PulseAudio adapter | `sound.py`, `ui/sound_ui.h` |
| Дисплей/живлення | Brightness, 60/90 Hz, timeout, blank/wake, haptics, torch, battery, power menu | Compositor, logind/UPower, backlight/LED capability | `display.py`, `display_scanout.py`, `ui/battery_probe.h` |
| Screenshot | Power+VolumeDown, запис на SD/USB/cache | User screenshots dir, compositor/portal для інших вікон | `screenshot.py`, `ui/screenshot_ui.h` |
| Налаштування | Мова, час/зона, ефекти, навігація, пароль, auto-mount, updates | XDG config/state; окремо від recovery misc | `settings.py`, `misc_store.py`, `render_tools` |
| Linux provisioning | Образи, import, setup user/network/desktop/greeter, switch/restore, package search | Зберегти окремим maintenance frontend; це не готовий app store user session | `distro.py`, `ui/systems_ui.h`, `ui/packages_ui.h` |
| Recovery maintenance | Backup/restore/verify, Android/GSI/ZIP/BOOT, root/modules, migrations, SD, SSH/ADB/MTP | Зберегти capability boundary, не запускати звичайну оболонку root | `backend/`, відповідні Python та `*_ui.h` |

### Важливі обмеження окремих компонентів

`ui/recents_ui.h` зберігає до восьми внутрішніх `Screen`. Browser card може зникнути, але browser session лишається; terminal card закриває PTY. Це зручна модель для вбудованих програм, але не каталог усіх процесів чи compositor windows.

`ui/terminal_model.h` прямо визначає VT100 subset: немає mouse reporting, clipboard/OSC actions, sixel, printer або reflow. Це не перешкоджає збереженню термінала, але не слід називати його повним xterm.

Фото JPEG/PNG/GIF first frame/BMP/TGA/PSD/PNM декодує окремий процес зі stb_image. WebP/HEIC/AVIF/TIFF/JXL ідуть через player FFmpeg. Поточний sandbox виходить із root→nobody; у user session потрібен окремий безпечний шлях без припущення root.

100 Hz IIO означає частоту відліків акселерометра, а не гарантовані 100 FPS. Старі результати CPU-скла у звіті beta36 не можна переносити на дорожчий нинішній GPU material.

## Чому browser compositor не є готовою основою desktop compositor

`ui/web_compositor.c` підтримує `wl_compositor`, `wl_output`, xdg-shell, linux-dmabuf і presentation-time для конкретного browser contract. У ньому seat capabilities дорівнюють нулю; input передається через DevTools. Popups приймаються і відразу закриваються. Subsurfaces приймаються, але лишаються невидимими. Публікується лише fullscreen toplevel. Немає general multi-client focus/stacking, popup grabs, session lock, desktop integration.

Тому повторне використання цього коду як browser bridge виправдане. Розбудова його до рівня KWin/Phoc означала б новий compositor project і значно збільшила б роботу. Практична архітектура — підтримуваний compositor, чинний UI як shell client, системні адаптери і окремий privileged maintenance backend.

## Межа recovery та користувацької сесії

| Зараз у recovery | Потрібно для оболонки |
|---|---|
| `/dev/fb0`, direct DRM/DSI, власний display service | Wayland surface/output, frame callback, buffer lifecycle |
| `/dev/input/event*`, прямий input grab/force feedback | Wayland keyboard/touch/pointer; окремий дозволений haptic service |
| `/run/a22x-recovery`, root-owned sockets/records | `$XDG_RUNTIME_DIR/mainline-shell`, owner/mode checks |
| `misc`, cache, userdata для налаштувань | `$XDG_CONFIG_HOME`, `$XDG_STATE_HOME`, `$XDG_DATA_HOME` |
| Власні `wpa_supplicant`, DHCP, interface bring-up | NetworkManager або узгоджений системний networking backend |
| Alpine chroot із власними BlueZ/D-Bus/BlueALSA | Native distro packages, системний BlueZ/PipeWire |
| Direct ALSA mixer routes для a22x | System audio adapter з повідомленою capability |
| Root→nobody decoder | Sandbox, придатний для процесу користувача |
| Recovery password PBKDF2 | PAM + справжнє compositor session lock |
| Supervisor exit 200–203 | logind/session lifecycle |
| Raw block/flash/mount operations | Recovery application або вузький policy broker |

Не можна просто змінити framebuffer на Wayland і запускати всі попередні helpers: вони можуть конфліктувати із системними службами або вимагати прав, яких user session не має. Неактивна capability повинна бути чесно позначена, а не вдавати успіх чи підміняти результат fixture-даними.

## Пріоритети до повноцінного mobile GUI

### P0 — працездатна і чесна user-session основа

1. Wayland configure/resize, buffers/release, frame pacing, keyboard keymap/repeat, touch cancel, pointer/wheel, disconnect handling.
2. Сесія без root, XDG state/runtime, process lifecycle, graceful logout і compositor handoff.
3. Реальне читання/запис файлів користувача й PTY; жодного fallback до recovery root helpers.
4. `.desktop` discovery, icons і запуск застосунків; відокремити launcher від recovery package provisioning.
5. Відтворювана збірка, пакети, install manifests і smoke tests для підтримуваних distro families.
6. Чіткий capability/status UI: fullscreen client чи developer preview не видавати за Plasma-class desktop.

### P1 — повсякденна мобільна оболонка

1. Реальні зовнішні toplevels: focus, overview, close, activation, return-to-home, fullscreen.
2. PAM + session-lock із crash-safe блокуванням. До цього recovery lockscreen не є security boundary desktop-сесії.
3. `org.freedesktop.Notifications`, actions/history/DND і lockscreen policy.
4. Загальна screen keyboard через text-input/input-method або інтеграцію з наявною OSK.
5. NetworkManager, системний BlueZ, PipeWire/WirePlumber, MPRIS, UPower/logind, UDisks2.
6. Clipboard/selection, desktop portals, file chooser, OpenURI, screenshot/screencast.
7. Rotation, scaling, screen insets, font fallback/emoji/complex scripts, accessibility semantics.
8. Перевірка touch, suspend/resume, reconnect, audio, battery drain, memory і end-to-end frame latency на телефоні.

### P2 — ширша платформа телефона

Calls/SMS/SIM, camera, location/GPS, NFC, contacts/calendar та integration з mobile applications. Наявність драйвера або backend у mainline Linux не означає наявності цієї функції в Recovery UI. Android APK у recovery ставиться або переноситься для Android; це не Android runtime в Linux. За потреби Waydroid має бути окремим integration project.

## Дистрибутиви з каталогу recovery

Базовий `catalog.json` містить 10 Linux image entries у шести families. Це знімок репозиторію, а не перевірка актуальності download URL або гарантія, що Mainline Shell уже протестовано на кожному образі.

| Каталог | Family | Пакетний менеджер | Статус оболонки в цьому аудиті |
|---|---|---|---|
| Debian 13 | debian | apt / DEB | Потребує package build і runtime acceptance |
| Ubuntu Server 24.04, 26.04 | ubuntu | apt / DEB | Те саме |
| Fedora 45 | fedora | dnf / RPM | Те саме |
| Arch Linux ARM aarch64 | arch | pacman | Те саме |
| Manjaro ARM Minimal 20261012, Phosh beta37, Plasma Mobile beta16 | manjaro | pacman | Те саме |
| Mobian 13 Phosh, Plasma Mobile | mobian | apt / DEB | Те саме |

`yay` — клієнт AUR; PKGBUILD у GitHub сам по собі не робить пакет доступним як `yay -S mainline-shell`. Так само DEB/RPM/Arch build recipes не означають існування APT/DNF/pacman repository. Для встановлення за назвою потрібні опубліковані пакети й налаштований repository, а для AUR — реальна публікація AUR package.

`platform/a22x-firstboot.sh` має також zypper mappings, але openSUSE entry у цьому каталозі немає. Документація згадує локальний postmarketOS image поза каталогом; це не підстава автоматично заявляти Alpine/apk підтримку оболонки. Наявні desktops для provisioning: image, console, Phosh, GNOME, Plasma, Xfce, Sxmo, Lomiri; останні два пропонуються Debian/Ubuntu/Mobian families.

## Тести й межі доказів

Поточні точки входу у тести: `ui/Makefile` (`test`, `touch-input-test`, `nav-ui-test`, terminal/display/files integration, `web-compositor-test`, glass DMA/scanout та motion тести) і `tests/test_wifi.py`, `test_media_service.py`, `test_sound.py`, `test_web_*`, `test_themes.py`, `test_settings_*`, filesystem тести. Наявність тестового файла не є його успішним результатом.

Історичний [звіт beta36](ui-audit-20261127/REPORT.uk.md) відрізняє phone verification від host-only checks. Він містить телефонні player tests MP3/FLAC/WAV/video зі exFAT/ext4/FAT32, seek та speaker ALSA; низку host-only photo/browser cookie tests; старі CPU-glass performance measurements. У ньому також задокументовано чотири integration targets, які падали на baseline. Це не універсальний «усі тести зелені» для нового shell.

Актуальні результати оптимізації `e245af3` беруться з окремого optimization handoff/receipts. Перенесення на Wayland потребує нових вимірів; сам зміст базового commit не є результатом Wayland benchmark.

### Нове перенесення: окремий статус

Стан нової гілки `feature/mainline-shell-wayland-20261201` нижче відділений від immutable baseline `e245af3`. Це початкова робоча реалізація user-session основи. Вона ще не є завершеною оболонкою класу Plasma Mobile.

| Уже перенесений шар | Реальна межа реалізації | Доказ |
|---|---|---|
| Спільний renderer | `MAINLINE_SHELL` компілює чинний `recovery_ui.c`, а не новий mockup. Wayland presentation/input розташовані в `ui/wayland_backend.h`; recovery build зберігається | Прочитано код; shared C translation unit успішно скомпільовано й запущено в policy test |
| Wayland surfaces | xdg-shell preview; layer-shell на compositor, який підтримує протокол; shm buffers/frame callbacks; xkb keyboard, pointer/touch; ціле масштабування із збереженням пропорцій | Код і input tests відокремлені від реального compositor smoke. Телефонний Wayland runtime цим аудитом не перевірений |
| Desktop home/app list/tasks | Каталог `.desktop` через GIO, запуск current-user applications; зовнішні toplevel activation/close через optional compositor protocol | `shell/desktop.py`, `ui/desktop_ui.h`; тести GIO adapter використовують контрольований app object. Реальний запуск усіх програм не перевірений |
| Files + editor | HOME RW, системне дерево RO, уже змонтовані user media; UTF-8 read/edit до 64 KiB, mkdir/rename/copy, delete файлів/посилань/порожніх тек, symlink resolve, metadata, search/type/date/sort | Реальні тимчасові файли, stale hashes/tokens, copy RO→RW, no-overwrite, failure cleanup і SIGTERM cleanup перевірені. Немає mount/format/UDisks, recursive copy, archives, multi-delete |
| Terminal | Канонічний `terminal.py` і existing VT100 model у desktop mode; current-user PTY без recovery storage lease | Реальний isolated `/bin/sh`, CLI/IPC output, resize/stop/cleanup; JSON перевіряє сам C UI parser. Не запускаються startup files справжнього shell користувача |
| Themes/settings | Чотири built-in themes, glass/effects/language/navigation/animations, terminal palette; user XDG JSON | Реальний private settings roundtrip; dirty/new-empty editor повертається через Files без заміни буфера. Imported theme editor/wallpaper workflows ще не перенесені |
| Browser/media/system panels | Відкриття встановленого native desktop application через GIO, включно з regular media/photo files; Network/BT/Sound відкривають наявні системні налаштування | Embedded recovery Chromium/player/photo/BlueZ/audio adapters ще не мають функціонального паритету в user session |
| Lock | Зовнішній `swaylock` за наявності; його результат перевіряється | Recovery password UI не використовується як desktop security lock. Автоматичний idle lock, lockscreen notifications та mobile lock UX ще не перенесені |
| Packages/session | DEB, PKGBUILD, RPM recipes, source whitelist і окрема Sway session без зміни display-manager config | Результати native builds/CI/release публікуються окремо. Recipes не означають існування AUR/APT/DNF/pacman repository |

**Підсумкова власна квитанція перевірки, 2026-12-01, host `archlinux`, user `akisha`:**

- `python3 -B shell/tests/run_desktop_policy.py` — exit **0**, remote job `ui-shell-longpress-policy-write-20261201-01`.
- C policy: **32** маршрути існуючого dirty або нового порожнього файла через справжній `tap_action()` Home/Apps/Tasks/Tools і повернення через обидва Files controls. Перевірено правильний desktop view, збереження тексту/шляху/cursor/scroll, private XDG file mode, theme/terminal-palette persistence, recovery action/job refusal, selected entry identity та long-press → File Info.
- Python services: **21/21**. Справжні CLI `status/write/read/resize/stop` відповіді перевіряють `terminal_common()` і `terminal_accept_output()`. Помилкові `mode=fixture` та `storage_lease_held=true` відхиляються.
- Lifecycle: desktop `shutdown` без сесії, з реальною isolated PTY без переданого UI token і повторне idempotent shutdown; process exit, clean receipt та видалений control socket. Non-desktop `shutdown` відхиляється до створення `Context`.
- File cancellation: справжній SIGTERM після створення temporary editor/copy output. Оригінал залишається, temporary/partial destination відсутні, CLI повертає `CANCELLED`. Сигнал після atomic commit не гарантує rollback; повідомлення просить оновити стан перед повтором.
- Identity: rename/copy/delete без selected entry token відхиляються; C переносить token від обраного рядка до helper. Stale token/hash, no-overwrite, RO→RW copy, metadata ownership/group bounds і source-change-during-copy перевірені окремими сценаріями.
- Усі записи/процеси — у власних тимчасових каталогах із окремим XDG runtime. Ці перевірки не під'єднувалися до live compositor і не змінювали телефон. Production `desktop_shutdown()` додатково drain/reap поточний helper перед закриттям PTY; PID, який уже reaped, не сигналізується.

Власні phone verification, end-to-end frame latency, suspend/resume, hardware audio/network/sensor acceptance та native package install на кожному distro залишаються окремими gates. Жоден `adapt` чи `reuse` у реєстрі не означає, що весь recovery workflow вже реалізовано в оболонці.

## Публічні й приватні активи

`ui/recovery_ui.c` умовно включає `ui/font_w7.h`, прямо описаний як приватний Segoe UI із Windows користувача, який не повинен потрапляти в репозиторій. Приватна тема Windows 7/Aero, її фон і screenshots також не публікуються за попереднім прямим побажанням власника, задокументованим у звіті beta36. Generic engine support `look:aero` не означає дозвіл оприлюднити ці активи. Публічний build має використовувати open-font fallback.

## Повний реєстр екранів

`reuse` — повторне використання графічної/станної логіки, не автоматично готова desktop feature. `adapt` — зберегти екран, змінити recovery integration. `recovery-only` — зберегти у maintenance mode; це не вилучення коду і не пропуск функції.

| Screen | Група | Рішення |
|---|---|---|
| `HOME` | `shell` | `adapt` |
| `SPLASH` | `shell` | `adapt` |
| `FLASH` | `flash_maintenance` | `recovery-only` |
| `FLASH_REVIEW` | `flash_maintenance` | `recovery-only` |
| `LANGUAGE` | `appearance` | `reuse` |
| `THEME` | `appearance` | `reuse` |
| `TERMINAL_THEME` | `appearance` | `reuse` |
| `ANIMATIONS` | `appearance` | `reuse` |
| `LOCKSCREEN` | `lock` | `adapt` |
| `ACCESS_REQUEST` | `access_recovery` | `recovery-only` |
| `OS_MENU` | `linux_maintenance` | `recovery-only` |
| `SYSTEMS_SETUP` | `linux_maintenance` | `recovery-only` |
| `BACKUP` | `backup_maintenance` | `recovery-only` |
| `LIST` | `backup_maintenance` | `recovery-only` |
| `DETAIL` | `backup_maintenance` | `recovery-only` |
| `PLAN` | `backup_maintenance` | `recovery-only` |
| `PROGRESS` | `jobs` | `reuse` |
| `RESULT` | `jobs` | `reuse` |
| `STORAGE` | `files` | `adapt` |
| `SYSTEM` | `system` | `adapt` |
| `POWER` | `power_display` | `adapt` |
| `POWER_CONFIRM` | `power_display` | `adapt` |
| `POWER_MENU` | `power_display` | `adapt` |
| `TOOLS` | `shell` | `adapt` |
| `TOOLS_EXPORT` | `system` | `adapt` |
| `DISPLAY_SETTINGS` | `power_display` | `adapt` |
| `PREPARE_FILESYSTEM` | `backup_maintenance` | `recovery-only` |
| `USB_FILES` | `usb` | `adapt` |
| `TERMINAL` | `terminal` | `adapt` |
| `SYSTEMS` | `linux_maintenance` | `recovery-only` |
| `SYSTEMS_PLAN` | `linux_maintenance` | `recovery-only` |
| `SYSTEMS_RECOVER` | `linux_maintenance` | `recovery-only` |
| `INSTALL` | `flash_maintenance` | `recovery-only` |
| `INSTALL_PLAN` | `flash_maintenance` | `recovery-only` |
| `INSTALL_RESULT` | `flash_maintenance` | `recovery-only` |
| `FILE_VOLUMES` | `files` | `adapt` |
| `FILE_VOLUME` | `files` | `adapt` |
| `FILE_BROWSER` | `files` | `adapt` |
| `FILE_INFO` | `files` | `adapt` |
| `FILE_TEXT` | `files` | `adapt` |
| `FILE_EDIT` | `files` | `adapt` |
| `FILE_PROMPT` | `file_dialogs` | `reuse` |
| `FILE_CONFIRM` | `file_dialogs` | `reuse` |
| `FILE_DISCARD` | `file_dialogs` | `reuse` |
| `SYSTEMS_EXTRAS` | `linux_maintenance` | `recovery-only` |
| `SYSTEMS_DONE` | `linux_maintenance` | `recovery-only` |
| `WIFI` | `network` | `adapt` |
| `SYSTEMS_NEW` | `linux_maintenance` | `recovery-only` |
| `SYSTEMS_CATALOG` | `linux_maintenance` | `recovery-only` |
| `SYSTEMS_APP_LIST` | `app_packages` | `adapt` |
| `SYSTEMS_SEARCH` | `app_packages` | `adapt` |
| `IDENTITY` | `backup_maintenance` | `recovery-only` |
| `IDENTITY_RESTORE` | `backup_maintenance` | `recovery-only` |
| `SYSTEMS_SHELLS` | `linux_maintenance` | `recovery-only` |
| `SYSTEMS_LOCALE` | `linux_maintenance` | `recovery-only` |
| `SYSTEMS_TIMEZONE` | `linux_maintenance` | `recovery-only` |
| `SYSTEMS_REMOVE` | `linux_maintenance` | `recovery-only` |
| `SYSTEMS_IMAGES` | `linux_maintenance` | `recovery-only` |
| `ADB_REQUEST` | `access_recovery` | `recovery-only` |
| `APLAN` | `flash_maintenance` | `recovery-only` |
| `FLASH_SUPER` | `flash_maintenance` | `recovery-only` |
| `ICON_SHEET` | `appearance` | `reuse` |
| `WIPE` | `wipe_maintenance` | `recovery-only` |
| `WIPE_REVIEW` | `wipe_maintenance` | `recovery-only` |
| `ANDROID_MENU` | `android_maintenance` | `recovery-only` |
| `SAMSUNG_REVIEW` | `flash_maintenance` | `recovery-only` |
| `ANDROID_IMAGE` | `flash_maintenance` | `recovery-only` |
| `LINUX_DATA` | `linux_maintenance` | `recovery-only` |
| `LINUX_DATA_RESTORE` | `linux_maintenance` | `recovery-only` |
| `ROOT_PAGE` | `flash_maintenance` | `recovery-only` |
| `ZIP_REVIEW` | `flash_maintenance` | `recovery-only` |
| `CARD_PAGE` | `flash_maintenance` | `recovery-only` |
| `COPY_DETAIL` | `backup_maintenance` | `recovery-only` |
| `ANDROID_LOG` | `android_maintenance` | `recovery-only` |
| `UPDATES` | `flash_maintenance` | `recovery-only` |
| `FLASH_MEMBERS` | `flash_maintenance` | `recovery-only` |
| `ANDROID_BACKUP_CHOICE` | `android_maintenance` | `recovery-only` |
| `ANDROID_DATA_BACKUP` | `android_maintenance` | `recovery-only` |
| `ANDROID_PASSWORD_SETTINGS` | `android_maintenance` | `recovery-only` |
| `ANDROID_COMPAT` | `android_maintenance` | `recovery-only` |
| `ANDROID_MODULES` | `android_maintenance` | `recovery-only` |
| `ANDROID_MODULE_DETAIL` | `android_maintenance` | `recovery-only` |
| `ANDROID_MODULE_CONFIRM` | `android_maintenance` | `recovery-only` |
| `ANDROID_MEDIA_BACKUP` | `android_maintenance` | `recovery-only` |
| `ANDROID_MEDIA_RESTORE` | `android_maintenance` | `recovery-only` |
| `ANDROID_TWRP_REVIEW` | `android_maintenance` | `recovery-only` |
| `WIPE_VOLUMES` | `wipe_maintenance` | `recovery-only` |
| `WIPE_VOLUME` | `wipe_maintenance` | `recovery-only` |
| `WIPE_DALVIK` | `wipe_maintenance` | `recovery-only` |
| `WEB_BROWSER` | `browser` | `adapt` |
| `THEME_EDITOR` | `appearance` | `reuse` |
| `ANDROID_APP_BACKUP_PICK` | `android_maintenance` | `recovery-only` |
| `ANDROID_MIGRATE_OPTIONS` | `android_maintenance` | `recovery-only` |
| `ANDROID_SWITCH` | `android_maintenance` | `recovery-only` |
| `AUTOMOUNT_SETTINGS` | `files` | `adapt` |
| `RECENTS` | `recents` | `adapt` |
| `PLAYER` | `media` | `adapt` |
| `BT_PAGE` | `network` | `adapt` |
| `PHOTO_VIEW` | `media` | `adapt` |
| `GLASS_SETTINGS` | `appearance` | `reuse` |
| `WINDOW_COLOR` | `appearance` | `reuse` |

Підсумок класифікації: `reuse`: **13**, `adapt`: **28**, `recovery-only`: **60**. Разом **101**, без пропущених або зайвих значень enum.

Машинний файл містить source paths, вимоги інтеграції та явні прапорці `host_tested_in_this_audit=false`, `device_verified_in_this_audit=false` для кожного екрана.
