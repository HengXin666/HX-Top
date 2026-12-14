# HX-Top agent notes

HX-Top is a standalone GPL-3.0-or-later task manager by HengXin666: processes grouped by origin, a problem list, storage cleanup and device pages, with the HXLoLi blog mascot (看板娘).

## Layout (C++20 + Qt6/QML, CMake)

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
- Storage (#26): `src/core/storage_health/` reads SMART through UDisks2 on the system bus (NVMe.Controller SmartUpdate/SmartGetAttributes, Drive.Ata SmartGetAttributes), no root, only when the page opens or a button asks; `pkexec smartctl -j -a` only behind its button. Parsing and the verdict (`assess`) are pure and tested; the serial is always masked. `src/core/disk_map/` is the parallel one-filesystem scan (files under 256 KiB folded into their directory) and the sunburst/treemap layouts; `src/app/StorageHealthService` and `src/app/DiskMapModel` expose them to `qml/pages/StoragePage.qml` (健康 / 空间地图 / 磁盘与清理); `storage health` and `storage map` are subcommands of the one `storage` CLI command. Leaving the page cancels a scan. Headless switches: `--page <id>` opens a page, `--storage-map` opens 空间地图 and scans.
- Network chains (`src/core/netchain/`, #25): `netlink` dumps every TCP/UDP socket with tcp_info through sock_diag and the ip rules/routes; `procmap` maps socket inodes to pids from /proc/*/fd, rescanning only pids that could own a missing inode (unreadable root sockets are retried every 15 refreshes); `mihomo` finds mihomo/clash cores, their controller (`-ext-ctl-unix`, config `external-controller`) and reads `/configs`, `/connections`, `/rules` read-only; `sampler` is one refresh with rates; `analyze` is pure (snapshot -> chains, hosts, plain-Chinese warnings) and is what the fixtures in `tests/fixtures/netchain/` test. CLI `hx-top --json net chains [--pid N]`; the 网络 page (`NetworkPage.qml` + `NetChainService`) shows the same JSON, 链路 and 网卡 tabs, every 2 s only while shown. `--snapshot-out F` records a fixture, `--snapshot-in F` replays one.
- Network topology (#36): `netchain/topology.cpp` is pure (Snapshot + Report + interfaces + default routes -> nodes and wires, each wire with link state and a rate); `topology_layout.cpp` gives columns (longest path from the programs, interfaces / gateway / internet pinned to the last three) and rows (barycenter sweeps); `topology_json.cpp` writes it. Local connections run through `lo`; Docker's `br-*`/`docker0` share one node; bridge ports are never nodes; idle bridges fold into one. CLI `hx-top --json net topology` (alias `network topology`). The 拓扑 tab (`qml/pages/network/TopologyView.qml`, `TopoNode.qml`, `TopoWire.qml`, `NetTopologyService`) gathers every 1 s only while that tab is shown (the 链路 service pauses meanwhile); its models are keyed and updated role by role so delegates and dot animations survive refreshes. Tested in `tests/tst_topology.cpp` on the netchain fixtures.
- Build: `cmake -S . -B /tmp/hxtop-build -G Ninja && cmake --build /tmp/hxtop-build && ctest --test-dir /tmp/hxtop-build`. Tests are Qt Test files in `tests/` registered with `hx_test(<name>)`. Format with `clang-format -i` (repo `.clang-format`).

## Blacklist (red line)
No emoji, glow or gradients; no stock-looking QtQuick Controls (only `Basic` style, restyled by our own components). HX-Top is a standalone project: no fork or upstream wording anywhere.

## Overview and problems
- Everything on 总览 leads somewhere: a problem row opens `ProblemDialog` (`Dialogs.problem(key)`, data from `Hx.problemDetail`), stat tiles open their device page, the chart 处理器, top users 来源.
- `Problem.why` holds one line per check with the measured value and the threshold (CPU in cores, sizes in bytes, never a bare percent); `Problem.pids` lists every process behind it. Neither is in the CLI JSON.

## Processes page
- Built from the same analysis as the overview and origins, so group totals match. Rows come from `RowModel` (keyed, updated in place, so scrolling stays put); groups keep their order for 15 s.
- The header search routes to this page; it matches name, command line, pid and listening port.

## Storage
- `src/core/storage/`: scan, tree queries, the cleanup rule table and removal (trash by default, safety re-checked right before each item, a log of every removal). Tests build their own temp trees, never touch real user files.
- The page scans only when asked; leaving it cancels a scan and frees the result.
- Cleanup review (#35): `storage/selection.{h,cpp}` groups suggestions by category then rule (totals, largest first) and holds the picked ids (`Selection`, info-only never picked, none/some/all per group). The page shows categories folded with a group check box, a rule line when a rule has several places, and 全选 / 全不选.
- Cleaning runs on its own thread: `clean(items, mode, env, CleanControl)` reports a `CleanProgress` before each item and at the end and stops between items when `cancel` is set (`Report.cancelled` / `skipped`, written to JSON only when cancelled, so `hx-top storage clean` output is unchanged). `StorageService` throttles progress to ~12 updates a second.

## Mascot
- The HXLoLi blog's 看板娘 (brown-haired chibi girl in a lab coat), no invented name in the UI. Heads are `data/mascot/head-<mood>.png`, written by `tools/mascot-art.py`; the app icon PNGs in `data/icons/hicolor/` come from the same art.
- Mood: idle normal, busy CPU over 80 % for 10 s or downloading, happy all clear, worried problems / a filesystem over 90 % / confirm, annoyed refused or failed (kill refused, update failed), sleep window in the background for 60 s or no data.
- Values: show concrete units (cores, GB used / free, W, MHz, Wh, time left); a percent only as a secondary hint (`hx::format::cores`, `hours_min`).

## Demo switches for headless screenshots (never answered)
`HX_TOP_PAGE=<page id>` opens the C++/QML app on that page (e.g. `network`).
`HX_TOP_NETWORK_DEMO=topology` opens 网络 on 拓扑 (with `--page network`), `HX_TOP_TOPOLOGY_DEMO=<node label>` picks that node and shows its card.
`HX_TOP_STORAGE_DEMO=scan|folded|groups|confirm|clean` (scan opens 磁盘与清理 and scans; folded picks everything; groups also opens one category; confirm opens the confirm step; clean moves everything to the trash, so only ever with a fixture `HOME` and `XDG_DATA_HOME`), `HX_TOP_CLEAN_PACE_MS=<ms>` slows each cleaned item so the progress bar can be captured, `HX_TOP_UPDATE_DEMO=available|downloading|done` (a made-up release), `HX_TOP_DIALOG_DEMO=kill|about|problem` (problem opens the first endable problem's detail sheet).

## Perf red lines
No resident daemon; no subprocess polling; main-thread tick target < 4 ms; RSS/CPU are measured, not guessed. Background: 3x slower unfocused, 10x when hidden; hidden windows skip page updates. Charts redraw only while mapped; lists rebuild only when their keys change or every 5 to 15 s.

## Testing headless
Never open windows on the real desktop. Use a private nested KWin:
`kwin_wayland --virtual --no-lockscreen --width 1440 --height 900 --socket hxtop-wl` inside `dbus-run-session`, then run hx-top with `WAYLAND_DISPLAY=hxtop-wl`.
Screenshots: `spectacle -b -n -f -o out.png` inside that session; `HX_TOP_PAGE=<id>` opens a page. Use the real ~/.config; check scale 1.6 and 1.0. Kill only the nested fcitx5 that the session started.
Unit tests: `ctest --test-dir <build>`.

## Styling
v7 "HXLoLi sheet", see docs/design.md: dotted page, a 22 px sheet, a profile card, TOC-line nav, pink #ff88ff accent with violet #bc8cff and sky #58c4ff, no emoji, glow or gradients, light and dark. Colours live only in `qml/Theme.qml`.
