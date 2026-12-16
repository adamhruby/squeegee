# Changelog

## 2.4.0 — unreleased

**Squeegee DualSense** (new, four modules)
- **Squeegee DualSense** reads a Sony DualSense or DualSense Edge over USB or Bluetooth on
  macOS, Windows and Linux, with no MIDI bridge. Map any stick, trigger, touchpad
  axis or button to any parameter; CV outputs for all axes; the touchpad can
  drive the mouse pointer
- **Squeegee DualSense Gates**: a gate or trigger for every button and for one- and
  two-finger touch
- **Squeegee DualSense Feedback**: adaptive trigger effects, rumble, lightbar, player LEDs
  and the Mute LED, all with CV
- **Squeegee DualSense Gyro**: tilt and twist with a clutch, shake trigger and energy,
  angular velocity and acceleration
- Manual in `docs/DualSense.md`, demo patch `demo/Squeegee_DualSense-Demo.vcv`
- The modules were beta tested as a separate plugin with the slug `DualSense`.
  `tools/migrate-patch.sh` moves beta patches to Squeegee; then remove the
  `DualSense` plugin folder from Rack's plugins folder

**Squeegee Blank**
- New Fill menu: Solid, Diagonal from top left, Diagonal from top right. A diagonal
  fill splits the panel corner to corner into two triangles, whatever its width
- New Foreground colour for the lower triangle
- Transparent background or Transparent foreground: that triangle shows the rack
  behind it. Only a diagonal fill can be transparent, and only one triangle at a
  time
- New menu items: make other Blank modules the same foreground, and make other
  Blank & Typo modules the same foreground (Typo's text colour)
- The copy items carry transparency too
- Width up to 300 HP (was 100)

**Squeegee Typo**
- Transparent background: the text sits straight on the rack

**Squeegee Backdrop**
- Transparent background: the pattern goes straight onto Rack's own rack

**All three**
- A panel that is partly transparent drops Rack's module shadow, which would
  darken the rack behind it
- Picking a colour switches that part's transparency off
- Flip colours swaps the two colours (Blank: background and foreground, with
  transparency; Typo: background and text; Backdrop: background and pattern). Text
  and patterns cannot be transparent, so a transparent background stays so

## 2.3.1 — 2026-12-08

**Slug back to Squeegee**
- The plugin slug is `Squeegee` again, as in every version up to 2.2.0. The VCV
  Library asks for one plugin per author, so future modules join this plugin
  instead of a separate one. The plugin name stays Squeegee Design (a name can
  change at any time; a slug cannot).
- Patches saved with 2.2.0 or older work as they are. Patches saved with 2.3.0
  (slug `squeegee-design`) are converted back by `tools/migrate-patch.sh`; remove
  the `squeegee-design` plugin folder (see README, "If you installed 2.3.0")
- Demo patches converted back

## 2.3.0 — 2026-12-08 (superseded by 2.3.1)

**Renamed**
- Plugin slug `Squeegee` → `squeegee-design`, plugin name Squeegee Design. The brand
  stays Squeegee, so the modules are still Squeegee Typo, Squeegee Blank and
  Squeegee Backdrop.
- Rack sees this as a new plugin: remove the old `Squeegee` plugin folder and
  convert older patches with `tools/migrate-patch.sh` (see README, "Upgrading from
  2.2.0 or older")
- Demo patches converted

**Backdrop**
- New Mushroom pattern image

## 2.2.0 — 2026-12-07

**Undo for everything**
- Every change made from a menu, by resizing a panel or by typing can be undone and
  redone (Cmd/Ctrl+Z), in all three modules. Undoing a resize also moves back the
  modules it pushed aside.

**Typo**
- Menu order: Width, Background, Text size, Text colour, Typeface weight,
  Orientation, Rotate, Alignment
- New menu section: make other Typo modules the same text colour, the same
  background, or the same colours, and make other Typo & Blank modules the same
  background (one undo step for all of them)
- The resize strip on the right edge is 12 px wide from 5 HP up (5 px below)

**Blank**
- Wider resize strips on both edges: 12 px, at most a quarter of a narrow panel
- New menu items: make other Blank modules the same background, and make other
  Blank & Typo modules the same background

**Backdrop**
- Size and spacing knobs are saved exactly instead of rounded to whole pixels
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
