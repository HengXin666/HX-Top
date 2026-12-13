# HX-Top design

HX-Top follows direction B "Quiet" of issue #11: macOS System Settings and Raycast cards. A floating rounded sidebar card, borderless rounded cards on a flat window, large light numerals, and one accent, the blog's pink `#ff88ff`. The mockups are `B-overview` and `B-processes` (HTML sources kept with the issue); folds and grouping still come from the blog's music page. It stays native GTK 4 / libadwaita: CSS on top of libadwaita plus a few cairo drawings

## References and what each gave

| reference | taken |
| --- | --- |
| WeChat IME settings window, `wxv-ime/src/wxime/settings_app/theme.py`, `window.py`, `widgets.py`, screenshots `assets/screenshots/settings-*.png` | grey content area (`#F6F6F6` / `#1E1E1F`) with white cards (`#FFFFFF` / `#2C2C2E`), a separate sidebar grey (`#EDEEEF` / `#262628`), 1 px line `#E9E9EA` / `#3A3A3D` and no drop shadow; card radius 12, button radius 7, selected nav item radius 9; the selected page is a solid accent pill with light text, hover is a slightly darker grey; app name 17 px 600 with an 11 px grey subtitle at the top of the sidebar; page title 21 px 600 at the top left of the content; content side margin 32, 16 between cards; a card heading 15 px 500 with a hairline under it; a row is title 14 px over a 12 px grey description, 18 px side padding, 11 px top and bottom, control on the right; primary button is a filled pill |
| WeChat IME candidate bar and skin (`~/.local/share/fcitx5/themes/wechat-*`, `assets/screenshots/pinyin-candidates.png`) | density: one 44 px line, the highlight a 7 px radius fill, numbers in grey before each word; no gradients, no glow |
| Blog music page (`HXLoLi/.wt/music-page`: `src/pages/music`, `PlaylistTree` in `MusicPlayerBar.tsx` and `.module.css`) | lists grouped into folds: a group head is the group's name in 13 px 600, its count in a small grey tabular figure, and a chevron at the end that turns 90° when open (240 ms ease); the body opens by height, levels shown by indent only, no lines; the group holding the current item has its title in the accent; the list header is a small grey label with totals on the right ("14 个目录 · 19 首"); tags are tiny 1 px bordered boxes with 3 px corners (the 词 tag), not pills; rows 30 px with a 6 px hover radius |
| HXLoLi `src/css/custom.css` | the pink `#ff88ff`, its dark text `#1a121c` for text on a pink fill, chart hues (pink, imouto blue, gold, purple) |
| HX-UI `src/styles/theme.css` | OKLCH semantic colors (destructive, warning, success, info), lowered in light to keep 4.5:1 |
| HXLoLi-DeskLyrics `Sparkline.qml` | graphs: 2 px line, a fill fading out, no axes |

Dropped from earlier versions because they read as generated: a 3 px colored bar on the left of every problem row plus a colored pill plus a colored group (three marks for one fact), explanatory sentences under every heading, a pink first number in the stat strip, 18 px card corners with drop shadows, centered page titles

## Text

- Names and numbers first: a row says what the thing is ("Gradle 守护进程", "uv 缓存", "/data/games") and its value on the right ("835 MB", "52%", "8 次")
- No sentence under a heading; what a rule means goes in the row's tooltip
- One tag at most per row, only when it changes what the user would do (the kind of a problem; "删了不会回来" on a suggestion that does not regenerate)
- Counts sit next to titles in grey tabular figures; totals sit at the right of a fold head
- Status lines are lists of facts: "374 GB · 7,400,236 个文件 · 1.6 秒 · 950 处无权限"

## Tokens

`tools/hx-tokens.py` holds the table and writes `data/resources/hx-tokens.css` (light), `data/resources/style-dark.css` (dark) and `src/ui/palette.rs` (chart series). Change a color there, never in the generated files

| token | light | dark | source |
| --- | --- | --- | --- |
| `--hx-window-bg` | `#f2f2f5` | `#121214` | B mockup --bg: the window behind the cards |
| `--hx-window-fg` | `#1c1c1f` | `#f4f4f6` | B mockup --t1: primary text |
| `--hx-card-bg` | `#ffffff` | `#1b1b1e` | B mockup --card: sidebar, cards, search pill |
| `--hx-sidebar-bg` | `#ffffff` | `#1b1b1e` | B mockup --card: the floating sidebar card |
| `--hx-sidebar-hover` | `#f0f0f3` | `#232327` | B mockup --card2: nav hover |
| `--hx-border` | `rgba(0, 0, 0, 0.07)` | `rgba(255, 255, 255, 0.06)` | B mockup --line: row separators only |
| `--hx-border-strong` | `#dcdce1` | `#34343a` | focus rings and checks |
| `--hx-surface-1` | `#f0f0f3` | `#232327` | B mockup --card2: secondary buttons, tiles, selected rows |
| `--hx-surface-2` | `#e6e6ea` | `#2c2c31` | bar and meter tracks |
| `--hx-text-dim` | `#5f5f68` | `#a9a9b2` | B mockup --t2: secondary text |
| `--hx-text-faint` | `#83838c` | `#74747e` | B mockup --t3: meta text, light deepened to 3.9:1 on white |
| `--hx-shadow` | `rgba(0, 0, 0, 0.04)` | `rgba(0, 0, 0, 0)` | no shadows in dark; a hint in light |
| `--hx-accent-bg` | `#ff88ff` | `#ff88ff` | HXLoLi --ifm-color-primary: selected nav, primary buttons |
| `--hx-accent-fg` | `#210b21` | `#210b21` | B mockup --on-accent: text on the pink fill |
| `--hx-accent` | `#b81fb9` | `#ff88ff` | --ifm-color-primary, light deepened in OKLCH for 4.5:1 on white |
| `--hx-accent-soft` | `#fbe6fb` | `rgba(255, 136, 255, 0.14)` | B mockup .badge: tinted pink behind pink text |
| `--hx-destructive` | `#d8151e` | `#fc5855` | HX-UI --destructive |
| `--hx-warning` | `#aa6000` | `#f5ae39` | HX-UI --warning |
| `--hx-success` | `#008942` | `#42c070` | HX-UI --success |
| `--hx-info` | `#0076d3` | `#4ba3f7` | HX-UI --info |
| `--hx-series-pink` | `#ff6fd8` | `#ff88ff` | HXLoLi --hx-susume-loli |
| `--hx-series-blue` | `#4fa8ff` | `#7cc4ff` | HXLoLi --hx-susume-imouto |
| `--hx-series-gold` | `#e0a020` | `#ffc440` | HXLoLi --hx-gold |
| `--hx-series-purple` | `#c77dff` | `#d4a5ff` | HXLoLi --hx-susume-loligaaru |
| `--hx-series-green` | `#16a356` | `#42c070` | HX-UI --chart success hue |

`style.css` maps them onto libadwaita's variables (`--accent-bg-color`, `--window-bg-color`, `--card-bg-color`, `--sidebar-bg-color` ...), so stock widgets follow

## Shape, spacing, type

- Radius: 18 cards, sidebar card and search pill; 11 sidebar items and the app tile; 10 app tiles in lists; pills for every button, chips and the segmented control
- No borders around cards, no drop shadows, no gradients, no glow, no emoji; row separators are one hairline in `--hx-border`
- Spacing: sidebar 252 px plus a 10 px float margin; page sides 28 / 32; 16 to 18 between cards; card heads 14 / 22; list items 11 / 22
- Type: `Noto Sans` then `Noto Sans CJK SC` / `PingFang SC` / `Microsoft YaHei UI`, 14 px; page title 26 px 700; summary title 24 px 600; metric numerals 46 px 300 with a 17 px faint unit; card titles 15 px 600; item titles 14 px 600 over 12.5 px secondary text; numbers with `tnum`

## Layout

- Sidebar card: a 38 px pink app tile (white layers glyph, `hx-layers-symbolic`) with "HX-Top" and "host · system" (pressing it opens the app menu), then one line per page with an icon; no section labels, no graphs; the only number is the problem count at the right of 问题清单; the selected page is a solid pink pill with dark text; at the foot 电池 (first `/sys/class/power_supply/BAT*`) and 采集 lines
- Header: the page title large at the left, then the page's own line (the overview's host, processor and uptime) or switch (the Processes grouping), and the search pill at the right; typing in the pill on any page opens 进程 with the text
- Pages in the sidebar: 总览, 问题清单, 来源, 进程, 应用, 存储, then one line per device kind (处理器, 内存, 显卡, 磁盘, 网络, 电池); a kind with more than one device switches between them with a segmented control after the page title (GPUs by short name, disks by size, network by interface); the upstream process table stays reachable as tab `process-table` but is not listed

## Pages

- Overview: the summary card ("有 N 项值得看一眼", what can be closed safely and how much it frees, the /home space) with 查看全部 and 结束可以关的 N 项 (the confirm dialog lists name, pid and size of each process); four metric cards (处理器 with temperature and clock and pink history bars, 内存 with a meter, 显卡 with temperature, VRAM and grey bars, 磁盘 with /home free in pink and a pink meter); 需要处理 with the top five problems as app tiles and round buttons; 网络 down and up; 占用最多, the five largest origin groups with bars
- 问题清单, 来源, 存储: their folds are cards: the head line inside, rows under a hairline
- 进程: 按来源 (one card per origin group, the attribution the overview uses, so the numbers agree), 按应用 (groups merged by name, as the overview's 占用最多) and 平铺; a card opens onto its processes (CPU, memory, uptime; open state in the folds file under `procs/`); the details pane shows source, memory, CPU, ports and command line with 复制命令行 and 结束进程 (confirmed; protected processes are refused with the reason); search matches name, command line, pid or port

## Folds

`src/ui/widgets/fold.rs`: a flat header button (title, grey count, spacer, total, chevron) over a `GtkRevealer` (slide down, 200 ms). The chevron turns with `-gtk-icon-transform`. Whether a fold is open is written to `$XDG_CONFIG_HOME/hx-top/folds` (`key=1` lines) when the user toggles it and read when the fold is built; the process tree uses the same file per app

## Motion

CSS transitions only, 150 ms on color and background, 200 ms for folds, `cubic-bezier(0.2, 0.8, 0.2, 1)`. GTK drops them when animations are off. Nothing animates while idle; graphs redraw only on new data and only while mapped
