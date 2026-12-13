# HX-Top agent notes

Fork of nokyan/resources (GPL-3.0-or-later) for its data collectors only. Rust, GTK 4, libadwaita, built with meson. The whole interface is HX's own v7 "HXLoLi sheet" design with the mascot Topi (issue #19).

## Blacklist (red line)
Never reintroduce upstream Resources UI, its components or its patterns. This covers ResPage-style pages and `.ui`/blueprint page templates, the stock `StackSidebar`, `ResGraph`/`GraphBox`/`DoubleGraphBox`, `PreferencesGroup`/`ActionRow`/`ExpanderRow` lists, the upstream app and process tables and dialogs (process info, process options, settings), its icons and screenshots. Every widget on screen is built in `src/ui/` from `kit.rs`, `chart.rs` and `mascot.rs` and styled by `data/resources/style.css`. Reusing upstream data collectors in `src/utils/` is fine; copying upstream widget code is not.

## Architecture
- `src/hx/`: GTK-free core (procfs sampling, origin attribution, rules, problems, kill, JSON views, storage, updater). `devices.rs` samples CPU, memory, GPUs, disks, network and batteries into plain numbers with rates; `frame.rs` is one refresh (devices every tick, the process analysis when asked); `procs_model.rs` is what the process tree lists; `desktop.rs` maps programs to .desktop icons.
- `src/bin/hx-top.rs`: `hx::cli::try_run` handles `--json ...` and `update` before any GTK init; the GUI starts only otherwise.
- `src/ui/window.rs`: dotted window, profile sidebar, the sheet with header and pages, and the refresh loop. A `hx-gather` thread produces one `Frame` per tick; the process analysis runs every tick while a page that lists processes is shown, else every 5th tick for the sidebar counts.
- `src/ui/model.rs`: the latest frame, the series history (`chart::History`, 85 points per key) and the mood; `Ctx` is what pages may ask the window for (navigate, refresh, toast).
- `src/ui/pages/`: one file per page, each implements `Page`. Device pages are tables (`devices.rs`) rendered by one `DevicePage` (`device.rs`).
- `src/ui/dialogs.rs`: dialogs are drawn on the window overlay (scrim, 18 px card, Topi peeking over the top edge), not AdwDialog; `update.rs` holds the update dialogs wired to `hx::update`.

## Processes page
- Built from the same `Analysis` as the overview and origins, so group totals and the Firefox grouping match.
- `proc_rows.rs`: one `GtkListView` over a `gio::ListStore` of `BoxedAnyObject<Row>`; heads, members and "more" rows share one row widget. Rows whose content did not change are left alone, so scrolling stays put; groups keep their order for 15 s.
- The header search routes to this page; it matches name, command line, pid and listening port. Ctrl K or Ctrl F focuses it.

## Storage
- `src/hx/storage/`: GTK-free scan, tree queries, the cleanup rule table and removal (trash by default, safety re-checked right before each item, a log of every removal). Tests build their own temp trees, never touch real user files.
- The page scans only when asked; leaving it cancels a scan and frees the result.

## Mascot
- `data/resources/mascot/topi-<mood>{,-peek,-head}.svg`, 5 moods × 3 crops. `mascot.rs` decodes a picture only when shown, at twice its size, and caches it per size. The mood is the worst current state: problems or a filesystem over 90 % → worried, CPU over 80 % for 10 s → busy, nothing → happy, no data → sleep.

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
