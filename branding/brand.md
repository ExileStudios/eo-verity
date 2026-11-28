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
| `readme-banner.svg` | top of README; a self-contained navy card, fine in GitHub light and dark themes |
| `social-1280x640.png` | GitHub social preview, Discord/OG image (source: `tools/social.html`) |
| `release/release-header-template.svg` | 1600x900 release-notes header (`verity-branding release-header 1.4.0`) |
| `release/framed-*.png` | screenshot frame examples (`verity-branding frame`, see below) |
| `icons/<tool>/` | product icons: SVG, PNG 16/24/32/48/256, Windows `.ico` |

```html
<link rel="icon" href="/favicon.svg" type="image/svg+xml">
<link rel="icon" href="/favicon-32.png" sizes="32x32">
<link rel="apple-touch-icon" href="/apple-touch-icon-180.png">
```

## Sizes and clear space

- **Minimum sizes:** full mark 24 px (below that use `favicon.svg`); horizontal wordmark 64 px tall (below that, the mark alone);
  stacked wordmark 160 px tall. Below these sizes the ENDLESS ONLINE line gets too thin.
- **Clear space:** keep a margin of at least **½ the height of the V** around the mark, and around
  the wordmarks measured from the ink. The SVG viewBoxes already include this margin.

## Do / don't

- Do put the full-colour mark on navy or near-black, and `mark-light.svg` on white or pale grey.
  On photos or busy screenshots, use the tile (`mark-on-navy.svg`).
- Do keep the moon gold and the V silver/blue. One-colour versions are the only alternative.
- Don't recolour, rotate, outline or re-space the letters. Don't set "VERITY" in a font in place of the
  drawn wordmark. Don't separate the V from the moon or move the V out of the cradle.
- Don't put the stars on the transparent mark. They belong to the tile, banner and social backgrounds only.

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

Navy mat (2.2% of the width, at least 24 px), 1 px moon-gold hairline at 32% opacity, and a footer
strip with a caption on the left and the horizontal wordmark on the right. The screenshot is never
scaled, cropped or covered. `verity-branding frame shot.png x "caption"` writes the page, and
`tools/render_all.sh frames` shows the render call.

## Rebuilding

`verity-branding svg` (the repository's `tools/branding/`) writes every SVG from its geometry. Then
`bash tools/render_all.sh` renders the PNGs with headless Chrome, and packs the ICOs with `verity-branding ico`.
