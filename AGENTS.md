# HX-Top agent notes

Fork of nokyan/resources (GPL-3.0-or-later). Rust, GTK 4, libadwaita, built with meson.

## Architecture
- `src/hx/`: GTK-free core (procfs sampling, origin attribution, rules, problems, kill, JSON views). Keep GTK out of it.
- `src/bin/hx-top.rs`: `hx::cli::try_run` handles `--json ...` before any GTK init; the GUI starts only otherwise.
- `src/ui/hx_driver.rs`: drives Overview/Problems/Origins/Processes; gathers on a `gio::spawn_blocking` thread only while one of them is shown.
- Upstream data comes from the refresh thread in `window.rs` (`gather_refresh_data`); process data only while Apps or Processes is shown, and only the shown list is updated.

## Processes page
- `src/ui/pages/hx_procs*.rs`: the HX Processes page (tab `processes`), built from the same `Analysis` as Overview and Origins, so group totals match the overview. The upstream table (`processes/`, tab `process-table`) is kept and reachable with `-t process-table` but hidden from the sidebar; its app grouping put Firefox content processes under 系统进程.
- Search pills in page headers route to the Processes page (`hx_driver::route_search`).

## Device pages
- Every device keeps its own page in the stack; `src/ui/device_groups.rs` groups them by tab id prefix (`gpu-`, `drive-`, `network-`, `battery-`, `npu-`). The sidebar shows one line per kind (`ResStackSidebar::show_one_per_kind`) and the header switch calls `show_device`, which also makes the kind's line open that page next time.

## Folds and the process tree
- `src/ui/widgets/fold.rs`: sections that fold; the open state is saved per key in `$XDG_CONFIG_HOME/hx-top/folds` only when the user toggles one. For screenshots, pre-write that file in the private config dir to open folds.
- `src/ui/pages/processes/groups.rs`: the process list is a `TreeListModel` of app head rows; a head is a `ProcessEntry` with `group` set and pid 0. Anything that acts on processes goes through `get_selected_process_entries`, which expands heads to their members and drops pid 0.

## Storage
- `src/hx/storage/`: GTK-free scan (`scan.rs`, threads over a shared stack, one filesystem, st_blocks, hardlinks once), tree queries, the cleanup rule table (`rules.rs`, matched in `suggest.rs`) and removal (`clean.rs`: safety checks, XDG trash, log).
- The Storage page scans only when its button is pressed; leaving the page cancels a scan and frees the result, so nothing of it runs or stays while closed.
- Removal re-checks every safety rule right before each item; tests build their own temp trees, never touch real user files.
- `HX_TOP_STORAGE_DEMO=scan|confirm` makes the page scan when opened (and open the confirm dialog) for headless screenshots; the dialog is never answered.
- rustfmt follows `mod` lines into upstream files; format only the files you changed and put the rest back.

## Refresh throttling
- Unfocused: 3x slower; suspended/minimized: 10x (`background_factor`).
- Process list re-sorts by changed values at most every 4 s; entries set a property only when its value changed.
- Origins/Problems rebuild rows at most every 15 s, otherwise update text in place.

## Perf red lines
No resident daemon; no subprocess polling; main-thread tick target < 4 ms; RSS/CPU are measured, not guessed.

## Testing headless
Never open windows on the real desktop. Use a private nested KWin:
`kwin_wayland --virtual --no-lockscreen --width 1920 --height 1080 --socket hxtop-wl` inside `dbus-run-session`, then run hx-top with `WAYLAND_DISPLAY=hxtop-wl`.
Screenshots: `spectacle -b -n -f -o out.png` inside that session. When copying ~/.config/gtk-4.0 into a private XDG_CONFIG_HOME, set gtk-xft-dpi=98304: the real Wayland session takes text-scaling-factor 1.0 from the settings portal, which a private bus lacks, so the 1.7x X11 DPI that KDE writes to settings.ini would scale every font. Frame pacing: `HX_TOP_FRAME_STATS=1`.
Unit tests: `cargo test` (after `meson setup`, which generates `src/config.rs`).

## Styling
Direction B "Quiet" (issue #11): borderless rounded cards (18 px) on a flat window, a floating sidebar card, pink #ff88ff as the single accent, no emoji, glow or gradients, light and dark. This overrides the earlier rule of stock PreferencesGroup/ActionRow without custom styling: HX pages build their own cards (`hx_overview*.rs`, `hx_metric.rs`, `hx_procs*.rs`, folds styled as cards). See docs/design.md. Change a color in the table in tools/hx-tokens.py and rerun it (it writes data/resources/hx-tokens.css, style-dark.css and src/ui/palette.rs); never hand-edit those three. Component rules live in data/resources/style.css.
