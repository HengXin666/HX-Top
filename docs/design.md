# HX-Top design

HX-Top follows the HX design language: the HXLoLi blog, the HX-UI component library and the HXLoLi-DeskLyrics desktop player. It stays native GTK 4 / libadwaita; everything below is CSS on top of libadwaita plus a few cairo drawings

## References and what each gave

| reference | taken |
| --- | --- |
| HXLoLi `src/css/custom.css` | the `--hx-*` tokens: pink `#ff88ff` as the only accent, gold / imouto blue / loligaaru purple as secondary hues, translucent surfaces (`surface-1` 3.5 %, `surface-2` 7 %), border 10 % / 9 %, text dim 62 % and faint 42 %, radius 8 / 12 / 18, `shadow-sm` |
| HXLoLi `components/home/page.module.css` | type scale 11 / 12 / 13 / 15 / 20 / 28 with 4 px spacing steps; small faint section labels (the blog's 0.08em tracking is dropped for Han); tabular numbers at weight 600; the stat grid split by 1 px lines with the first value in the accent (`.stats`, `.animeStats`); 150 ms hover and 240 ms expand on `cubic-bezier(0.2, 0.8, 0.2, 1)`; nothing but border and color moves on hover |
| HXLoLi anime page and blog list | restraint rules: no glow, gradient text, sweeping light or colored dots; the accent only marks the current item and hover; group titles followed by a mono count; pill phase badges and 3 px progress bars |
| HX-UI `src/styles/theme.css` | OKLCH semantic colors (destructive, warning, success, info) in light and dark, sidebar neutral, `--radius` 12 with sm 8, motion rules (transform / opacity only, reduced motion respected) |
| HX-UI `src/data/charts` | area charts: monotone curve, 2 px stroke (1.75 for sparklines), vertical fill fading from about 0.3 to 0.02, horizontal grid only at low opacity, no axis lines; HeatCalendar: an empty cell is the muted color, a level mixes the series color from 25 % to 100 %, 3 px corners |
| HXLoLi-DeskLyrics `src/ui/Theme.qml`, `NavItem.qml`, `PerfPage.qml`, `Sparkline.qml` | how he moved the blog tokens to a desktop surface: cards radius 18 on `surface-1` with a 1 px border, 11 px faint card titles, 22 px bold metric over an 11 px label; sidebar items radius 8, selected = `accent-soft` fill, accent text and a 3 px accent bar on the left; sparkline 2 px with a 12 % fill |
| Windows 11 Task Manager | nav rail where the selected item gets a soft fill and a short accent pill; label above value for each stat |
| Mission Center | sidebar tiles with a mini graph per device in its own color; a one-line caption above each chart |
| iStat Menus 7 | stacked rounded section cards, small section label on the left and the headline value on the right; legend rows as color dot, name, right-aligned tabular value |

Not taken: the blog's mesh / aurora backgrounds, glass blur and dotted grids (they are page decorations, and HXLoLi's own notes moved away from them), emoji, high-saturation gradients

## Tokens

`tools/hx-tokens.py` holds the table and writes `data/resources/hx-tokens.css` (light), `data/resources/style-dark.css` (dark, loaded by AdwApplication on top of `style.css` when the system is dark) and `src/ui/palette.rs` (the chart series for cairo drawings). OKLCH values from HX-UI are converted to sRGB hex there

| token | light | dark | source |
| --- | --- | --- | --- |
| `--hx-window-bg` | `#f7f6f8` | `#121212` | HXLoLi --hx-surface-1 over white / --ifm-background-color dark |
| `--hx-window-fg` | `#0e0f12` | `#ececef` | HX-UI --foreground / DeskLyrics Theme.text |
| `--hx-card-bg` | `#ffffff` | `#1b191e` | HXLoLi --hx-surface-0 (dark: + --hx-surface-1) |
| `--hx-sidebar-bg` | `#fafafb` | `#17151a` | HX-UI --sidebar / HXLoLi --hx-surface-0 dark |
| `--hx-border` | `rgba(20, 10, 30, 0.10)` | `rgba(255, 255, 255, 0.09)` | HXLoLi --hx-border |
| `--hx-border-strong` | `rgba(20, 10, 30, 0.18)` | `rgba(255, 255, 255, 0.18)` | HXLoLi --hx-border-strong |
| `--hx-surface-1` | `rgba(20, 10, 30, 0.035)` | `rgba(255, 255, 255, 0.035)` | HXLoLi --hx-surface-1 |
| `--hx-surface-2` | `rgba(20, 10, 30, 0.07)` | `rgba(255, 255, 255, 0.07)` | HXLoLi --hx-surface-2 |
| `--hx-text-dim` | `rgba(20, 10, 30, 0.62)` | `rgba(255, 255, 255, 0.64)` | HXLoLi --hx-text-dim |
| `--hx-text-faint` | `rgba(20, 10, 30, 0.42)` | `rgba(255, 255, 255, 0.42)` | HXLoLi --hx-text-faint |
| `--hx-shadow` | `rgba(40, 0, 50, 0.08)` | `rgba(0, 0, 0, 0.35)` | HXLoLi --hx-shadow-sm |
| `--hx-accent-bg` | `#ff88ff` | `#ff88ff` | HXLoLi --ifm-color-primary |
| `--hx-accent-fg` | `#1a121c` | `#1a121c` | HXLoLi .primary button text |
| `--hx-accent` | `#b81fb9` | `#ff88ff` | --ifm-color-primary, light deepened in OKLCH for 4.5:1 on white |
| `--hx-accent-soft` | `rgba(255, 136, 255, 0.14)` | `rgba(255, 136, 255, 0.16)` | HXLoLi --hx-accent-soft |
| `--hx-destructive` | `#d8151e` | `#fc5855` | HX-UI --destructive |
| `--hx-warning` | `#aa6000` | `#f5ae39` | HX-UI --warning |
| `--hx-success` | `#008942` | `#42c070` | HX-UI --success |
| `--hx-info` | `#0076d3` | `#4ba3f7` | HX-UI --info |
| `--hx-series-pink` | `#ff6fd8` | `#ff88ff` | HXLoLi --hx-susume-loli |
| `--hx-series-blue` | `#4fa8ff` | `#7cc4ff` | HXLoLi --hx-susume-imouto |
| `--hx-series-gold` | `#e0a020` | `#ffc440` | HXLoLi --hx-gold |
| `--hx-series-purple` | `#c77dff` | `#d4a5ff` | HXLoLi --hx-susume-loligaaru |
| `--hx-series-green` | `#16a356` | `#42c070` | HX-UI --chart success hue |

The light text accent is the blog pink deepened to OKLCH L 0.56 so 13 px text keeps 5.3:1 on white; the light semantic colors are lowered to about L 0.56 for the same reason (HX-UI's light warning at L 0.76 is 3.2:1). The accent fill stays `#ff88ff` with the blog's dark button text `#1a121c` in both schemes

`style.css` maps the tokens onto libadwaita's variables (`--accent-bg-color`, `--window-bg-color`, `--card-bg-color`, `--sidebar-bg-color`, `--destructive-color` ...), so stock widgets follow without per-widget rules

## Shape and rhythm

- Radius: 8 (buttons, sidebar items, table rows), 10 (graph wells), 12 (boxed lists, stat strip), 18 (overview cards), pill (chips, bars)
- Spacing: 4 px steps; cards pad 16, sit 16 apart, page margin 24
- Type: the window sets `Noto Sans`, then `Noto Sans CJK SC` / `Microsoft YaHei` for Han, at 14 px; the system font is not inherited because it may be a Latin monospace (Consolas here), which leaves Chinese on a fallback with wide gaps. Scale: section labels and meta 12 px faint with no letter spacing (tracking spreads Han apart), card text 13 px, device names 12 px, stat values 24 px weight 600. Numbers get `font-feature-settings: "tnum"` (`.hx-num`, `.hx-meta`, `.hx-stat-value`) instead of a mono family, so labels around them stay in the sans. The blog's rounded display font (M PLUS Rounded 1c) is not used
- Surfaces: a card is `card-bg` with a 1 px `border` ring and `shadow-sm` (0 2px 8px)

## Components

- Sidebar: selected item has the accent-soft fill, accent text and a 3 px inset accent bar; hover is `surface-1`
- Stat strip (Overview): five cells (CPU, memory, swap, processes, problems) split by 1 px lines; CPU in the accent, the problem count in warning while above zero
- Graphs: transparent plot on a `surface-1` well; monotone cubic curve that never overshoots the samples, 2 px (1.5 below 100 px tall), fill 0.28 to 0.02, three grid lines at 6 % of the text color when grids are on. Upstream pages keep their per-device colors in code; each is drawn in the HX series of the same hue family (blue and teal to blue, violet to purple, red to pink, orange to gold, green to green)
- Overview CPU graph: fills the card next to the memory card; it plots only the samples collected since the page opened, stretched from the left edge, on the smallest of 10 / 25 / 50 / 100 % that clears the peak by 15 %
- Per-core heat strip: one 3 px rounded cell per logical CPU with 3 px gaps, edges on whole pixels so every cell is the same width; idle cells 7 % text color, busy cells pink at 25 % + 75 % of the load
- Memory by origin: pill track at 7 %, one segment per top group in series order (pink, blue, gold, purple, green), the rest at 28 % text color, 2 px gaps; one legend row per group: dot, name ellipsized at its end, size right-aligned in tabular figures
- Device lists (Overview): name on one line, value below; a value too wide for the card wraps; a GPU whose driver gives no usage or memory shows only its name
- Sidebar tiles: icon, name ellipsized at its end and the main value right-aligned (13 px, weight 600, tabular); one 12 px faint meta line below, filled in order of importance and leaving out a later part rather than squeezing it (model, frequency, temperature; or rates, then model); graph well 52 px. A value the driver does not give is left out, never shown as a dash
- Storage page: one card of filesystem rows (mount, type and device faint, used / total and free right-aligned, a 6 px pill bar in the accent fill, destructive past 90 %) with the scan controls under it; cleanup suggestions next, each with a check box, a risk chip (low info, mid warning, high destructive) and a "comes back by itself" or "gone for good" chip; then the explore list (name over a 3 px bar sized to the parent, file count faint, size right-aligned, open and copy as flat icon buttons) with flat breadcrumbs, the current one in the accent; the confirm dialog lists every path with its size, trash is the suggested answer and permanent delete is destructive
- Problems and Origins lists are clamped at 1320 px (libadwaita's preferences page default is narrower), so a long problem stays on one line on a 1920 px window
- Problems: a chip and a 3 px left bar per row by severity: crashes high (destructive), sustained CPU and idle memory mid (warning), duplicates low (info). End buttons in rows are outlined and neutral until hovered, so a long list is not a wall of red

## Motion

CSS transitions only, on background, color and box-shadow, 150 ms with `cubic-bezier(0.2, 0.8, 0.2, 1)`. GTK drops them when `gtk-enable-animations` is false. No animation runs while idle; graphs redraw only on new data and only while mapped
