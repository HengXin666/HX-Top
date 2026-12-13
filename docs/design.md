# HX-Top design: v7 "HXLoLi sheet"

The app is modeled on the blog's home page. A dotted page holds the profile column, and the content sits on a rounded sheet. The HXLoLi blog mascot (看板娘) sets the mood. Pink #ff88ff is the only accent. No emoji, glow or gradients. Light and dark.

## References and what was taken
| reference | taken |
| --- | --- |
| HXLoLi `src/css/custom.css` (--hx-*) | pink #ff88ff, the surface-0/1/2 and border/text alphas (light rgba(20,10,30,x), dark rgba(255,255,255,x)), dark bg #121212 / sheet #17151a, radii 8/12/18/24/pill, ease cubic-bezier(.22,1,.36,1), 160/320 ms, `--hx-dots` (1 px dot, 22 px grid), `--hx-font-round` (M PLUS Rounded 1c) |
| Blog home (`components/home/HomePage.tsx`, `page.module.css`, `home.module.css`, live screenshot) | sheet with a 22 px radius and a 1 px border over the page; a left profile card (avatar, name, Japanese tagline, chips with 1 px border); TOC nav where a line grows from 14 px to 34 px and turns pink on the current item; section head (bold title, grey description at the right); lists with a grey category column on the left, a title, and a mono value at the right; 8 px solid pink and ghost buttons; mono 600 stat figures; ctrl K keycaps in search; segmented tabs in a bordered 10 px box |
| Anime pages (`anime/ui/DESIGN.md`, susume, catgirl `manifest.json`, `NekoPeek`) | the mascot presence: she peeks from behind the edge of a card or dialog the way NekoPeek does; a HxHero-style speech bubble; uppercase kickers with letter-spacing .18em and Japanese words ("Overview · そうらん"); text tabs with tiny grey counts and a pink underline; tags in 4 px boxes like ★ロリがある; empty state = a small mascot plus a line on how to fill it |
| Music page PlaylistTree (from docs/design.md) | the process tree is one card: group heads with a grey count and a chevron that turns 90°, children shown by indent only, no lines |
| HX-UI theme | the semantic red, amber and green (the light versions lowered for 4.5:1) |
| HXLoLi-DeskLyrics `Theme.qml`, `Sparkline.qml` | confirms the dark tokens (surface0 #17151a, radius 8/12/18, 160/320 ms); graphs use a single line with a flat low-opacity fill and no axes |
| Repo lessons (HXLoLis AGENTS.md) | restrained like Letterboxd or AniList: reuse the site's own layout and tokens, no AI-looking glow, sweeps or emoji |

## Mascot: the blog's 看板娘
The HXLoLi blog's own mascot (brown-haired chibi girl, white lab coat, blue polka-dot dress), the same character as the blog's project covers. No invented name in the UI. Raster cel art, cut out on transparency; `tools/mascot-art.py` resizes it, cleans the edge and writes 256-colour PNGs.
- Moods: `idle` (normal, sidebar avatar, update offer), `busy` (high load, downloading), `happy` (all clear, update done), `worried` (problems, nearly full disk, confirm), `annoyed` (refused or failed: kill refused, update failed), `sleep` (window in the background for a minute, no data, empty state before a scan).
- Each mood comes as `<mood>.png` (bust) and `<mood>-head.png` (square around the face, for the avatar and peeking over a dialog edge).
- Icon: her head on a pink squircle, PNGs 16 to 512 in `data/icons/hicolor/` (16 to 32 cropped tighter). `-symbolic.svg` is a squircle with three bars cut out (#2e3436, evenodd).
- Values: pages show concrete numbers (busy cores, GB used and free, VRAM, W, MHz, Wh, time left); a percent appears only as a secondary hint.

## Tokens

`tools/hx-tokens.py` holds the table and writes `data/resources/hx-tokens.css` (light), `data/resources/style-dark.css` (dark) and `src/ui/palette.rs` (colors cairo draws with). Change a color there, never in the generated files

| token | light | dark | use |
| --- | --- | --- | --- |
| bg | #f7f5f8 | #121212 | window behind the sheet, dotted |
| dots | rgba(20, 10, 30, 0.11) | rgba(255, 255, 255, 0.075) | 1 px dot every 22 px |
| sheet | #ffffff | #17151a | sheet, cards, profile card, dialogs |
| border | rgba(20, 10, 30, 0.10) | rgba(255, 255, 255, 0.09) | sheet and card borders |
| border-strong | rgba(20, 10, 30, 0.18) | rgba(255, 255, 255, 0.18) | chips, ghost buttons, tags |
| line | rgba(20, 10, 30, 0.075) | rgba(255, 255, 255, 0.07) | list hairlines |
| s1 | rgba(20, 10, 30, 0.035) | rgba(255, 255, 255, 0.035) | bubble, search, advice box |
| s2 | rgba(20, 10, 30, 0.07) | rgba(255, 255, 255, 0.07) | tracks, tiles, window buttons |
| t1 | #1d1621 | #ececef | primary text |
| t2 | rgba(20, 10, 30, 0.64) | rgba(255, 255, 255, 0.64) | secondary text |
| t3 | rgba(20, 10, 30, 0.46) | rgba(255, 255, 255, 0.44) | meta text, kickers |
| accent | #ff88ff | #ff88ff | fills: selected line, primary button, bars |
| accent-text | #b81fb9 | #ff88ff | pink text, 4.5:1 on white |
| on-accent | #210b21 | #210b21 | text on the pink fill |
| accent-soft | rgba(255, 136, 255, 0.16) | rgba(255, 136, 255, 0.16) | selected row |
| neutral | #cfc8d4 | #57525c | second chart series and plain bars |
| danger | #d8151e | #fc5855 | errors, full disks, end process |
| warn | #aa6000 | #f5ae39 | warnings |
| ok | #008942 | #42c070 | fine |
| scrim | rgba(28, 16, 32, 0.32) | rgba(0, 0, 0, 0.5) | behind dialogs |

- Radii: 8 buttons and small boxes, 4 tags, 10 segmented box and advice box, 12 cards, folds and profile card, 14 bubble, 18 dialogs, 22 sheet, pill for chips, search and steps.
- Type: UI in Noto Sans CJK SC 14 px; page title 28/700; section head 17/700; row title 14/600 over 12 px t3. Rounded (M PLUS Rounded 1c, OFL) only for the wordmark, kickers, kana and big numerals (22–30/800). Mono (JetBrains Mono, falling back to monospace) for values, pids, sizes and counts.
- Spacing: sidebar 256 px with 16 padding; sheet margin 12, padding 24/32; 20–22 px between sections; list rows 50 px; process rows 42 (head) / 34 (child); nav rows 33.
- Motion: 160 ms color, 200 ms nav line width and fold chevron, ease (.22,1,.36,1); nothing moves while idle.

## GTK 4 mapping (as built)
- Window: `AdwApplicationWindow` with class `hx-window`; the dots are `dots-light.svg` / `dots-dark.svg` tiled at 22 px (`.dark` is set from `AdwStyleManager`). The sheet is a `GtkOverlay.sheet` (22 px radius, 1 px border) with `GtkWindowControls` in its top right corner and the header in a `GtkWindowHandle`
- Sidebar (`sidebar.rs`): profile card with the mascot's head in a clipped box, wordmark, tagline, host line, running chips; nav rows are buttons whose `.nav-line` grows from 14 to 34 px and turns pink on the current page (200 ms `min-width` transition); values are mono labels
- Header: kicker, title, a slot for the page's control (segmented box, device switch), description, search pill with ctrl K keycaps; one search for the whole app, routed to 进程
- Lists: the blog list (`.row`, grey category column, title over a 12 px line, mono value at the right) and folds (`.fold`, chevron drawn with cairo and turned 90° when open)
- Charts (`chart.rs`): cairo, one 1.75 px line plus a flat fill at alpha .14, a 1.25 px neutral second series, dashed guides at 25/50/75 %, no axes; redrawn only while mapped
- Icons: line glyphs drawn with cairo in the widget's text color (`kit::Glyph`), app icons from the icon theme or the app's .desktop entry, else a monogram tile
- Process tree: `GtkListView` over `BoxedAnyObject` rows (head 42 px, member 34 px indented 62 px); the detail pane is a card beside it
- Dialogs: drawn on the window overlay: scrim, `.dlg` card (18 px), the mascot's head over the top edge; kill confirm, storage clean confirm (trash by default), update offer / download with steps / done, about
- Mascot: PNGs in the gresource, decoded only when shown at twice the shown size and cached as `GdkTexture`
- Fonts: Noto Sans CJK SC for UI; M PLUS Rounded 1c for the wordmark, kickers and big numerals when installed (not bundled), else Noto Sans; JetBrains Mono for values

## Blacklist

Nothing from the upstream Resources interface is used or may come back (see AGENTS.md): no ResPage pages, stock sidebar, ResGraph, PreferencesGroup or ActionRow lists, upstream dialogs or icons
