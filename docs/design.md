# HX-Top design

HX-Top looks like two things its user already uses every day: his WeChat input method settings window (the `wxv-ime` settings app, a copy of the Mac WeChat IME settings) for layout, neutrals and type, and the local music player page of his blog for how lists are grouped and folded. The blog gives the one accent, pink `#ff88ff`. It stays native GTK 4 / libadwaita: CSS on top of libadwaita plus a few cairo drawings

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
| `--hx-window-bg` | `#f6f6f6` | `#1e1e1f` | WeChat IME win: content area |
| `--hx-window-fg` | `#1f1f1f` | `#ececec` | WeChat IME text |
| `--hx-card-bg` | `#ffffff` | `#2c2c2e` | WeChat IME card |
| `--hx-sidebar-bg` | `#edeeef` | `#262628` | WeChat IME side |
| `--hx-sidebar-hover` | `#e2e4e5` | `#313134` | WeChat IME side_hover |
| `--hx-border` | `#e9e9ea` | `#3a3a3d` | WeChat IME line: card ring and row separators |
| `--hx-border-strong` | `#dcdcdf` | `#4a4a4e` | WeChat IME btn_line: buttons, checks |
| `--hx-surface-1` | `#f4f4f6` | `#232325` | WeChat IME field: graph wells, hover |
| `--hx-surface-2` | `#e2e2e5` | `#48484b` | WeChat IME off: bar tracks |
| `--hx-text-dim` | `#6e6e73` | `#98989d` | WeChat IME sub, light deepened to 4.9:1 on white |
| `--hx-text-faint` | `#8a8a8e` | `#7a7a7f` | WeChat IME sub (light) / between sub and faint (dark) |
| `--hx-shadow` | `rgba(0, 0, 0, 0.075)` | `rgba(0, 0, 0, 0.30)` | WeChat IME frame shadow base |
| `--hx-accent-bg` | `#ff88ff` | `#ff88ff` | HXLoLi --ifm-color-primary, the selected nav fill |
| `--hx-accent-fg` | `#1a121c` | `#1a121c` | HXLoLi .primary button text, text on the pink fill |
| `--hx-accent` | `#b81fb9` | `#ff88ff` | --ifm-color-primary, light deepened in OKLCH for 4.5:1 on white |
| `--hx-accent-soft` | `#fbe6fb` | `#3a2a3b` | WeChat IME accent_soft, in pink |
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

- Radius: 7 buttons, 8 graph wells, 9 sidebar items, 12 cards and lists, 4 tags, pill for primary buttons and bars
- Spacing: 4 px steps; page sides 32, 12 to 16 between blocks; rows 11 / 18 padding, card heads 12 / 18
- Type: `Noto Sans` for Latin and figures, then `Noto Sans CJK SC` / `PingFang SC` / `Microsoft YaHei UI` for Han, 14 px; page title 20 px 600; fold and card titles 15 px; row title 14; meta and subtitles 12 grey; numbers with `tnum`, values in rows 13 px 600. No letter spacing (it spreads Han apart). The system font is not inherited because it may be a Latin monospace

## Layout

- Sidebar (WeChat IME): app name and host on top; the four HX pages, then a small grey "进程" label over the process lists, then "设备" over the device tiles; the selected item is a solid pink pill with dark text, its graph well turns light so the line stays visible
- Header: each page's title sits large at the left of its header instead of centered (`src/ui/hx_chrome.rs` moves it for every page, upstream ones included)
- Content: clamped at 1240 px, 32 px sides

## Pages

- Overview: the machine first (host name, system, processor model, uptime), then one strip of device cells (处理器, 内存, 显卡, 磁盘 with the home disk's free space, 进程; a full disk turns red), then the 需要处理 fold with the top four problems and a link to all, then 设备: CPU graph with the per-core strip, memory by origin with swap in the card head, and GPU, disk IO and network cards
- 问题清单: folds by severity, 严重 (crashes) and 一般 (sustained CPU, idle memory) open, 轻微 (duplicates) folded; each head has its count and the memory involved; a row is kind tag, program name (× copies), where and how long, what to do, the value and an end button
- 来源: folds by kind of source (应用, Agent, 编辑器, 终端 open; 容器, 系统服务, 无主进程, 未知 folded) with counts and memory; each source expands to its processes
- 进程: a tree, one head row per app (系统进程 and 内核线程 grouped too) with the summed values, its processes under it; a selected head stands for all its processes when ending them; heads have no pid and never reach a process action
- 存储: 磁盘 split into 系统 (/, /boot, /home, /usr, /var, /opt) and 数据盘, each a fold with used / total; the scan bar; 可清理 folds by category (缓存, 构建产物, 工作树, 回收站, 仅提示) folded by default with count and total; the 目录 explorer card; 最大的文件 folded

## Folds

`src/ui/widgets/fold.rs`: a flat header button (title, grey count, spacer, total, chevron) over a `GtkRevealer` (slide down, 200 ms). The chevron turns with `-gtk-icon-transform`. Whether a fold is open is written to `$XDG_CONFIG_HOME/hx-top/folds` (`key=1` lines) when the user toggles it and read when the fold is built; the process tree uses the same file per app

## Motion

CSS transitions only, 150 ms on color and background, 200 ms for folds, `cubic-bezier(0.2, 0.8, 0.2, 1)`. GTK drops them when animations are off. Nothing animates while idle; graphs redraw only on new data and only while mapped
