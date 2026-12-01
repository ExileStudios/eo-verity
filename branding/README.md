# EO Verity branding

The logo and the program icons. **[brand.md](brand.md) is the rule book**: the palette, which file goes where,
minimum sizes, clear space, the do's and don'ts, and the product icon family. Read it before using or changing any of
these files.

## Licence

The artwork here is EO Verity's own work, drawn for the project. It does not reuse the original Endless Online logo.
It is under the repository's licence ([LICENSE](../LICENSE), MIT). Every SVG is plain shapes and paths: no embedded
fonts, images or external references. The exception to the MIT licence is the Play / Host strip's words: they are
Inter's outlines (Inter 4.1, SIL Open Font License 1.1, [LICENSE-Inter.txt](LICENSE-Inter.txt)), set as paths, and stay
under the OFL. The tagline on `social-1280x640.png` is set in Inter too, and is stored only as pixels.

## Where the project uses it

| Use | Files |
|---|---|
| README banner | `readme-banner.svg` (top of the repository's README.md), with the Play / Host strip along its foot |
| Social preview | `social-1280x640.png`, with `play-host-strip.svg` at its foot |
| Browser page | `client/web/icons/` (copies of `favicon*`, `apple-touch-icon-180.png`, `icon-192.png`, `icon-512.png`, `icon-maskable-512.png`) and `client/web/verity.webmanifest` |
| Windows programs | `icons/<program>/<program>.ico`, embedded by `verity_add_icon()` (`cmake/VerityIcon.cmake`) |
| Native client | `icons/verity-client/`: the main navy tile with no badge, built from `favicon.svg` (16-32 px) and `mark-on-navy.svg` (48 and 256 px) |

A program that is not in `icons/` yet takes a new tile and accent from brand.md's "Product icon family" table.
