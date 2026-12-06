# Changelog

## Unreleased

**Backdrop**
- Pattern images and symbol SVGs are read through Rack's own file access, so they
  load on Windows from folders with non-ASCII names (for example a user name with
  diacritics)
- Uses Rack's built-in SVG parser instead of compiling a second copy

**Build**
- Builds for Linux, Windows and macOS (arm64 and x64) on every push (GitHub Actions)
- Links OpenGL on Windows
- The package includes `LICENSE.txt`
- `RACK_DIR` defaults to `../Rack-SDK`

**Manifest**
- Added author email, manual and changelog links; module descriptions say
  "crayon palette" and no longer name the typeface

## 2.1.0 — 2026-12-06

A performance and robustness release.

**Backdrop**
- Much faster pattern drawing: one period of the pattern is cached as a small
  repeating texture, so the cost no longer depends on zoom, spacing or window size,
  and scrolling never re-renders anything
- Size and spacing follow CV smoothly (no more stepping in whole pixels)
- Pattern colour and background colour CV are free: they only change the tint
- Built-in raster patterns are mipmapped and premultiplied: no dark rim on light
  backgrounds, no shimmer when zoomed out
- A broken custom SVG is parsed once instead of on every frame; images over 8192 px
  are refused instead of eating memory
- Lighter on the audio thread (updates every 256 samples, no logging)
- The Lips pattern is retired; patches that used it load as Hearts
- The pattern lattice is now anchored at the rack origin, so patterns sit at a
  different offset than in 2.0.0

**Typo**
- Spaces count: leading spaces indent a line and the caret moves when you type a space
- Idle labels are cached as a texture; labels are capped at 4 KB so a huge paste
  cannot freeze Rack

**All modules**
- A malformed colour or label in a patch file no longer crashes Rack on load

## 2.0.0 — 2026-12-06

First release: Typo, Blank and Backdrop.

**Backdrop**
- Patterns drawn as tiles or symbols: built-in motifs plus your own SVG or PNG
- SVG symbols are auto-routed: one contour is filled as vector paths (sharp at any
  zoom), anything with inner shapes is rasterised so negative space survives
- Monochrome SVG symbols follow the pattern colour; bitmaps keep their own colours
- On/off button on the panel (latch, lit), same state as the menu item
- Background cache for static patches; it stays off while any CV input is patched
- Interior mode keeps Rack's rails: 15 px above and 15 px below every 380 px row
- CV over size, spacing and both colours, with five input ranges

**Typo / Blank**
- Typo: rewritable label, crayon palette, 1–64 HP, vertical or
  horizontal
- Blank: blank panel in any crayon colour, 1–100 HP
