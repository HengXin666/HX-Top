# HX-Top agent notes

HX-Top is a standalone GPL-3.0-or-later task manager by HengXin666: processes grouped by origin, a problem list, storage cleanup and device pages, with the HXLoLi blog mascot (看板娘).

## C++20 / Qt6 layout (the Rust + GTK tree is being replaced, #23 #24)
The app is moving to C++20 + Qt6/QML, built with CMake. Until #24 lands, `src/hx`, `src/ui`, `src/utils`, Cargo and meson still build v0.2.1; new work goes only into the tree below.

- `CMakeLists.txt`: `hxcore` (static library) + `hx-top` (executable that also hosts the QML module `HXTop`) + `tests/`.
- `src/core/`: everything the CLI and the GUI share. Links QtCore (and QtDBus / QtNetwork when a module needs them), never QtGui or QtQuick, so `hx-top --json ...` runs without a display. One area per file pair, under 500 lines each (`machine.{h,cpp}` is the small example). Namespaces `hx::<area>`.
- `src/core/json.h`: the only way to write CLI JSON. `hx::json::Writer` keeps key order as written and prints numbers like serde_json (ryu), so outputs stay byte-compatible with v0.2.1. Do not use QJsonDocument for CLI output: it sorts keys and formats doubles differently.
- `src/core/cli.{h,cpp}` + `src/core/commands.cpp`: `hx::cli::tryRun` runs before any GUI object. A command is one line in the `kCommands` table in `commands.cpp`: `{name, usage lines, int run(Args args, bool json)}`; table order is usage order. Throw `hx::cli::UsageError` for a bad invocation (prints the message and the usage, exit 2); print results with `hx::cli::print(writer.str())`. Use the `"schema": "hx-top/1"` field like the other commands.
- `src/app/`: QML-facing C++ (QObject types registered with `QML_ELEMENT` / `QML_SINGLETON`, listed under `SOURCES` of `qt_add_qml_module` in `CMakeLists.txt`). They call into `hxcore`; no parsing or business logic here.
- `src/app/PollingService.h`: base for a service a page drives. Subclass it, implement `QVariant gather()` (runs on the service's own thread, returns plain QVariantMap/QVariantList data), and in QML bind `active: page.shown`. While active it gathers every `intervalMs` (0 = only on `refresh()`); inactive it does nothing. Results arrive in `data` on the GUI thread; errors thrown as std::exception arrive in `error`. Call `stopWorker()` first thing in the subclass destructor.
- `qml/`: `Main.qml` (frameless window, sidebar, sheet, one `Loader` for the current page, edge resize), `TitleBar.qml`, `Sidebar.qml`, `Theme.qml` (singleton: colours, sizes, icon paths; follows the system light/dark scheme), `PageRegistry.qml` (singleton), `components/` (our own controls: `Card`, `HxButton`, `PageHeader`; only QtQuick Controls `Basic` style is ever loaded, set in `main.cpp`).
- Adding a page: put `qml/pages/<Name>Page.qml` in `QML_FILES` in `CMakeLists.txt` and add one entry to `PageRegistry.pages` (`id`, `title`, `en`, `kana`, `group`, `file`, `badge`). The page root declares `property var entry` and `property bool shown`; `Main.qml` sets both. Only the current page is instantiated, so a page that is not shown costs nothing. A sidebar count is `Main.badges[entry.badge]`.
- Colours: never hard-code; use `Theme` (pink primary, violet, sky, polka blue, brown, cream; `Theme.series` gives one hue per device kind). Buttons are `HxButton` (`primary` filled pink with dark text, `secondary` outlined, `danger`). No emoji, glow or gradients.
- Mascot heads: `data/mascot/head-<mood>.png` served as `qrc:/assets/head-<mood>.png` (calm, busy, happy, alert, concerned, sleepy). The sidebar avatar is always calm.
- Build: `cmake -S . -B /tmp/hxtop-build -G Ninja && cmake --build /tmp/hxtop-build && ctest --test-dir /tmp/hxtop-build`. Tests are Qt Test files in `tests/` registered with `hx_test(<name>)`. Format with `clang-format -i` (repo `.clang-format`).

## Blacklist (red line)
Never reintroduce upstream Resources UI, its components or its patterns. This covers ResPage-style pages and `.ui`/blueprint page templates, the stock `StackSidebar`, `ResGraph`/`GraphBox`/`DoubleGraphBox`, `PreferencesGroup`/`ActionRow`/`ExpanderRow` lists, the upstream app and process tables and dialogs (process info, process options, settings), its icons and screenshots. Every widget on screen is built in `src/ui/` from `kit.rs`, `chart.rs` and `mascot.rs` and styled by `data/resources/style.css`. Reusing upstream data collectors in `src/utils/` is fine; copying upstream widget code is not.

## Architecture
- `src/hx/`: GTK-free core (procfs sampling, origin attribution, rules, problems, kill, JSON views, storage, updater). `devices.rs` samples CPU, memory, GPUs, disks, network and batteries into plain numbers with rates; `frame.rs` is one refresh (devices every tick, the process analysis when asked); `procs_model.rs` is what the process tree lists; `desktop.rs` maps programs to .desktop icons.
- `src/bin/hx-top.rs`: `hx::cli::try_run` handles `--json ...` and `update` before any GTK init; the GUI starts only otherwise.
- `src/ui/window.rs`: dotted window, profile sidebar, the sheet with header and pages, and the refresh loop. A `hx-gather` thread produces one `Frame` per tick; the process analysis runs every tick while a page that lists processes is shown, else every 5th tick for the sidebar counts.
- `src/ui/model.rs`: the latest frame, the series history (`chart::History`, 85 points per key) and the mood; `Ctx` is what pages may ask the window for (navigate, refresh, toast).
- `src/ui/pages/`: one file per page, each implements `Page`. Device pages are tables (`devices.rs`) rendered by one `DevicePage` (`device.rs`).
- `src/ui/dialogs.rs`: dialogs are drawn on the window overlay (scrim, 18 px card, the mascot peeking over the top edge), not AdwDialog; `update.rs` holds the update dialogs wired to `hx::update`.

## Processes page
- Built from the same `Analysis` as the overview and origins, so group totals and the Firefox grouping match.
- `proc_rows.rs`: one `GtkListView` over a `gio::ListStore` of `BoxedAnyObject<Row>`; heads, members and "more" rows share one row widget. Rows whose content did not change are left alone, so scrolling stays put; groups keep their order for 15 s.
- The header search routes to this page; it matches name, command line, pid and listening port. Ctrl K or Ctrl F focuses it.

## Storage
- `src/hx/storage/`: GTK-free scan, tree queries, the cleanup rule table and removal (trash by default, safety re-checked right before each item, a log of every removal). Tests build their own temp trees, never touch real user files.
- The page scans only when asked; leaving it cancels a scan and frees the result.

## Mascot
- The HXLoLi blog's 看板娘 (brown-haired chibi girl in a lab coat), no invented name in the UI. `data/resources/mascot/<mood>.png` (bust, 400 px tall) and `<mood>-head.png` (224 px square), 6 moods, 256-colour PNGs written by `tools/mascot-art.py <source dir>`; the app icon PNGs in `data/icons/hicolor/` come from the same script. `mascot.rs` decodes a picture only when shown, at twice its size (capped at the stored size), and caches it.
- Mood: idle normal, busy CPU over 80 % for 10 s or downloading, happy all clear, worried problems / a filesystem over 90 % / confirm, annoyed refused or failed (kill refused, update failed), sleep window in the background for 60 s or no data.
- Values: show concrete units (cores, GB used / free, W, MHz, Wh, time left); a percent only as a secondary hint (`hx::format::cores`, `hours_min`).

## Demo switches for headless screenshots (never answered)
`HX_TOP_STORAGE_DEMO=scan|confirm`, `HX_TOP_UPDATE_DEMO=available|downloading|done` (a made-up release), `HX_TOP_DIALOG_DEMO=kill|about`.

## Perf red lines
No resident daemon; no subprocess polling; main-thread tick target < 4 ms; RSS/CPU are measured, not guessed. Background: 3x slower unfocused, 10x when hidden; hidden windows skip page updates. Charts redraw only while mapped; lists rebuild only when their keys change or every 5 to 15 s.

## Testing headless
Never open windows on the real desktop. Use a private nested KWin:
`kwin_wayland --virtual --no-lockscreen --width 1440 --height 900 --socket hxtop-wl` inside `dbus-run-session`, then run hx-top with `WAYLAND_DISPLAY=hxtop-wl`.
Screenshots: `spectacle -b -n -f -o out.png` inside that session. When copying ~/.config/gtk-4.0 into a private XDG_CONFIG_HOME, set gtk-xft-dpi=98304. Kill only the nested fcitx5 that the session started.
Unit tests: `cargo test` (after `meson setup`, which generates `src/config.rs`).

## Styling
v7 "HXLoLi sheet", see docs/design.md: dotted page (a tiled SVG, not a gradient), a 22 px sheet, a profile card, TOC-line nav, pink #ff88ff as the single accent, no emoji, glow or gradients, light and dark. Change a color in the table in tools/hx-tokens.py and rerun it (it writes data/resources/hx-tokens.css, style-dark.css and src/ui/palette.rs); never hand-edit those three. Component rules live in data/resources/style.css.
