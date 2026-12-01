# EO Verity: brand kit (v2)

The mark is a gold crescent cradling a serif V. The moon passes in front of the V's point, so the
two read as one shape. The crescent nods to Endless Online. It is newly drawn and does not reuse
the original logo's artwork.

## Palette

| Role | Hex | Use |
|---|---|---|
| Night navy | `#0B1230` | primary background, dark one-colour ink |
| Night glow / edge | `#1A2858` / `#060A1C` | tile and banner radial gradient (centre / rim) |
| Moon light / gold / shadow | `#FFE8A8` / `#F0BF4F` / `#C4861F` | crescent gradient; `#F0BF4F` is the flat gold (favicon, small line) |
| Verity silver / blue | `#F2F5FF` / `#A9C1F4` | V and VERITY gradient on dark; `#F2F5FF` is the light one-colour ink |
| Ink navy / deep blue | `#14214F` / `#2D4C9E` | VERITY and V on light backgrounds |
| Moon on light / bronze | `#E0A238` / `#A8690F` | crescent and small line on light backgrounds |

Gradients run top-left to bottom-right (moon) and top to bottom (V, VERITY). Keep them this subtle;
never add glows, bevels or drop shadows to the mark itself.

## Which file where

| File | Use |
|---|---|
| `mark.svg` / `mark-light.svg` | full-colour mark, transparent, for dark / light backgrounds |
| `mark-mono-light.svg` / `mark-mono-dark.svg` | one colour: silver ink for dark grounds / navy ink for light grounds, print, stamps, embossing |
| `mark-on-navy.svg` | app-icon tile (rounded square), source of `icon-192.png`, `icon-512.png` |
| `favicon.svg`, `favicon-16.png`, `favicon-32.png` | browser tab; simplified mark (no serifs, flat colour, thicker moon) |
| `apple-touch-icon.svg` → `apple-touch-icon-180.png` | iOS home screen (full-bleed square; iOS rounds it) |
| `icon-maskable.svg` → `icon-maskable-512.png` | PWA `purpose: "maskable"`; artwork sits inside the 80% safe circle |
| `wordmark-horizontal-on-dark/light.svg` | site header, README, docs; default lockup |
| `wordmark-stacked-on-dark/light.svg` | square-ish spaces: splash, title screen, posters |
| `readme-banner.svg` | top of README; a self-contained navy card over the Play / Host strip, fine in GitHub light and dark themes |
| `play-host-strip.svg` | the Play / Host strip alone, 1280 wide, for the social preview's foot |
| `social-1280x640.png` | GitHub social preview, Discord/OG image (source: `tools/social.html`) |
| `release/release-header-template.svg` | 1600x900 release-notes header, the Play / Host strip along its foot (`verity-branding release-header 1.4.0`) |
| `release/framed-*.png` | screenshot frame examples (`verity-branding frame`, see below) |
| `icons/<tool>/` | product icons: SVG, PNG 16/24/32/48/256, Windows `.ico` |

```html
<link rel="icon" href="/favicon.svg" type="image/svg+xml">
<link rel="icon" href="/favicon-32.png" sizes="32x32">
<link rel="apple-touch-icon" href="/apple-touch-icon-180.png">
```

## Sizes and clear space

- **Minimum sizes:** full mark 24 px (below that use `favicon.svg`); horizontal wordmark 64 px tall (below that, the
  mark alone); stacked wordmark 160 px tall. Below these sizes the ENDLESS ONLINE line gets too thin.
- **Clear space:** keep a margin of at least **½ the height of the V** around the mark, and around
  the wordmarks measured from the ink. The SVG viewBoxes already include this margin.

## Do / don't

- Do put the full-colour mark on navy or near-black, and `mark-light.svg` on white or pale grey.
  On photos or busy screenshots, use the tile (`mark-on-navy.svg`).
- Do keep the moon gold and the V silver/blue. One-colour versions are the only alternative.
- Don't recolour, rotate, outline or re-space the letters. Don't set "VERITY" in a font in place of the
  drawn wordmark. Don't separate the V from the moon or move the V out of the cradle.
- Don't put the stars on the transparent mark. They belong to the tile, banner and social backgrounds only.

## Play / Host strip

The README banner, the social preview and the release header end in a band that says where the game runs, in this
wording exactly:

- **PLAY**: In your browser on any device, / or download for Windows or Linux
- **HOST A SERVER**: Windows · macOS · Linux / Docker · LXC

Each pitch is an icon-family badge (play: the client's gold with a globe; host: verity-server's jade with its server
rack) beside a gold label in tracked capitals and two silver lines. The band is the night deepened (`#060A1C` at 55%)
under a gold hairline that fades out at both ends, with a faint divider between the pitches.

The words are set in **Inter** (OFL), the face of the social preview's tagline: the labels in SemiBold, the lines in
Medium, with Inter's own variants cv08 (a capital I with serifs) and cv05 (a lowercase l with a tail), so I, l and 1
never look alike. `verity-branding` sets them as paths from Inter's outlines (`tools/branding/InterOutlines.cpp`,
written by `verity-branding faces` from the pinned TTFs), so no SVG needs the font. Never hand-draw letters for it.

Platforms are named in words only: never the Apple, Windows, Linux (Tux), Docker or Proxmox logos, or anything
imitating them. Each claim is proven before it goes on the strip.

## Product icon family

The crescent+V never changes. Each program gets **one tile colour and one accent badge**
(bottom right, ringed in the tile's edge colour). The client uses the main navy tile, with no badge.

| Program | Tile (glow / mid / edge) | Accent | Badge glyph |
|---|---|---|---|
| client (browser + native) | `#1A2858` / `#0B1230` / `#060A1C` | gold `#F0BF4F` | none |
| verity-server | `#17544D` / `#0A2F2D` / `#041716` | jade `#4FD8AE` | server rack |
| verity-dbtool | `#3B2C7A` / `#1D1646` / `#0D0A23` | violet `#B79BFF` | database cylinder |
| verity-worldtool | `#5C3A14` / `#2F1D0A` / `#160D04` | amber `#FFAA55` | globe |
| verity-assets | `#5E1B40` / `#30102A` / `#170713` | rose `#FF86A8` | picture |

**Small-size rule:** at 32 px and larger the badge carries its glyph. At 16 and 24 px it is a
plain accent dot, so the tile colour and the dot colour tell the programs apart. Sizes up to 32 px
use the simplified favicon mark (`<tool>-16.svg`, `<tool>-32.svg`). A new tool takes a new
hue pair from the same lightness band, never navy or gold.

## Screenshot frame

A shot looks like a genuine window screenshot: the window a desktop shows it in, on a transparent page,
with no caption, wordmark, mat or border of ours. The screenshot itself is never scaled, cropped or covered.

- **The window** (terminal and browser): 10 px corner radius; a three-layer shadow (a 0.5 px edge at 55%,
  0 22 56 at 42%, 0 6 16 at 22%) inside a 56 px transparent pad; 12 px traffic lights, 8 px apart, 9 px in.
- **`--chrome terminal`**: a 28 px title bar `#383838` with the tool's 16 px icon and the title in Inter 600
  13 px; the body `#1E1E1E`, text `#E6E6E6` in Roboto Mono 13/16 (install it: the page names it, and the
  window's width is its advance). Lines wrap at `--cols` as a terminal wraps them; a block cursor follows
  `--prompt`, or the last character.
- **`--chrome browser`**: the tab strip `#DFE3E8` with one tab (its favicon and `--title`, default EO Verity),
  back, forward and reload, and the omnibox `#EEF1F5` with `--url` (default `localhost:8080`).
- **`--chrome none`**: the screenshot alone, for a phone's, which carries its own status bar.

`--tool server|dbtool|worldtool|assets|client` picks the icon (the terminal's default server, the browser's
client). `verity-branding frame --chrome terminal --tool dbtool --title "..." --cols 100 --prompt '$ ' session.txt`
writes `work/_frame.html` and prints its size; `tools/shot.sh` renders it at scale 1 and 2 (@2x), and
`tools/render_all.sh frames` shows both calls.

## Rebuilding

`verity-branding svg` (the repository's `tools/branding/`) writes every SVG from its geometry. Then
`bash tools/render_all.sh` renders the PNGs with headless Chrome, and packs the ICOs with `verity-branding ico`.
