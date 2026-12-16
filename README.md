# Squeegee Design — VCV Rack 2

**Squeegee Design** (slug `Squeegee`, brand **Squeegee**): **Squeegee Typo**, **Squeegee Blank**
and **Squeegee Backdrop** for the look of a patch, and four **Squeegee DualSense** modules that turn a
PlayStation 5 controller into a mapping and CV source.

* **Squeegee Typo** (`Typo`) — a rewritable label: you type straight into the panel
  (inspired by the NYSTHI Label / LabelSlim modules, with different visuals), lots of colours.
* **Squeegee Blank** (`Blank`) — a truly blank panel in any palette colour, freely
  resizable from 1 to 300 HP (either edge), solid or split diagonally, no logo.
* **Squeegee Backdrop** (`Backdrop`) — repaints the **whole rack background**:
  Crayon colours plus vector and raster patterns, full bleed or only the
  interior between the rails. Your own logo!
* **Squeegee DualSense**, **Squeegee DualSense Gates**, **Squeegee DualSense Feedback** and
  **Squeegee DualSense Gyro** (`DualSense`, `DualSenseGates`, `DualSenseFeedback`, `DualSenseGyro`) —
  read a Sony DualSense over USB or Bluetooth, no MIDI bridge: any control mapped to any
  knob, CV for sticks, triggers and touchpad, a gate for every button, rumble, trigger
  resistance and lightbar back to the controller, and its motion as CV.
  **[Full Squeegee DualSense manual](docs/DualSense.md)**

## Squeegee Typo

![Squeegee Typo](demo/Squeegee_Typo.png)

Demo patch: `demo/Squeegee_Typo_Demo.vcv` (the layout in the screenshot above).

| Property | Values |
|---|---|
| Width | **Slim 1 HP**, **Mid 2 HP**, **Fat 4 HP**, **Mega 8 HP** (default), **Notes 16 HP**, **Duo 32 HP**, **Signpost 64 HP** |
| Width by dragging | the **right edge** of the panel, 1 HP steps, 1–64 HP (vertical) / 8–64 HP (horizontal); the left edge stays put |
| Background | the whole crayon palette, 48 colours in palette order (default **Eggplant**), or **Transparent background** (a separate menu item; the text sits straight on the rack) |
| Text colour | same palette (default **Strawberry**) |
| Shipping defaults | **Mega 8 HP, 64 px, Bold**, vertical, baseline on the right, aligned to the bottom, text “Typo” |
| Orientation | Vertical (default, reads bottom to top, aligned to the bottom) / Horizontal top / Horizontal mid / Horizontal bottom |
| Rotation | **Rotate 180 (vertical)** — baseline on the left instead of the right |
| Alignment | **Start (default)** / Centre / End — along the reading direction |
| Size | 12, 16, 20, 24, 32, 40, 52, 64, 96, 112, 128, 160, 192, 224, 256 px |
| Vertical mode | no side padding, no wrapping; the type shrinks when it does not fit; **Shift+Enter** adds a line while one still fits |
| Horizontal mode | 16 px padding left, right and bottom (none on top), **automatic wrapping** (the real substring is measured, so a line can never overrun), **Enter inserts a line break**; the type shrinks only once the box is full, and then only to the largest size that fits |

The text, line breaks included, is stored in the patch/preset (`dataToJson`), so a
reopened patch shows exactly what you typed.

## Typo — controls

1. **Click anywhere on the panel** (except the top strip and the right edge) — the
   caret appears; the panel *is* the input.
2. Type. Backspace, Delete, arrows, Cmd+A/C/V behave as usual. Up/Down/Home/End
   follow the **visual** lines, including wrapped ones.
3. **Vertical mode:** Enter / Escape leave edit mode, **Shift+Enter** adds a line.
   **Horizontal mode:** **Enter adds a line**, Escape leaves edit mode.
4. **The top strip (32 px)** with the translucent Squeegee outline drags the module
   around the rack (if the whole panel were an input, the module could not be moved).
   In horizontal mode the logo lines up with the text alignment — left edge, centre
   or right edge, padding included.
5. **The right edge of the panel** (5 invisible px, 12 px from 5 HP up) changes the width: the size moves
   only while the mouse moves, holding still changes nothing, releasing ends the
   resize. The left edge stays put.
6. **Right-click** opens the context menu: Width, Background, Transparent background, Text size, Text
   colour, **Flip colours** (swaps background and text colour; a transparent background
   stays transparent), Typeface weight, Orientation, Rotate 180, Alignment; then **Make other
   Typo modules the same text colour / background / colours**, which copies this
   Typo's colours to every other Typo in the patch, and **Make other Typo & Blank
   modules the same background**; then Clear text and Reset to defaults.
7. **Undo** (Cmd/Ctrl+Z) reverts every change: menu settings, a resize (modules it
   pushed aside move back), the colours copied to other Typos, and each round of
   typing, from clicking into the panel until leaving it. The same holds for Blank
   and Backdrop.

## Palette — the whole crayon box in palette order (sRGB)

| Name | Hex | Name | Hex |
|---|---|---|---|
| Black | `#000000` | White | `#ffffff` |
| Lead | `#212121` | Tungsten | `#424242` |
| Iron | `#5e5e5e` | Steel | `#797979` |
| Tin | `#919191` | Nickel | `#929292` |
| Aluminum | `#a9a9a9` | Magnesium | `#c0c0c0` |
| Silver | `#d6d6d6` | Mercury | `#ebebeb` |
| Cayenne | `#941100` | Mocha | `#945200` |
| Asparagus | `#929000` | Fern | `#4f8f00` |
| Clover | `#008f00` | Moss | `#009051` |
| Teal | `#009193` | Ocean | `#005493` |
| Midnight | `#011993` | Eggplant | `#531b93` |
| Plum | `#942193` | Maroon | `#941751` |
| Maraschino | `#ff2600` | Tangerine | `#ff9300` |
| Lemon | `#fffb00` | Lime | `#8efa00` |
| Spring | `#00fa00` | Sea Foam | `#00fa92` |
| Turquoise | `#00fdff` | Aqua | `#0096ff` |
| Blueberry | `#0433ff` | Grape | `#9437ff` |
| Magenta | `#ff40ff` | Strawberry | `#ff2f92` |
| Salmon | `#ff7e79` | Cantaloupe | `#ffd479` |
| Banana | `#fffc79` | Honeydew | `#d4fb79` |
| Flora | `#73fa79` | Spindrift | `#73fcd6` |
| Ice | `#73fdff` | Sky | `#76d6ff` |
| Orchid | `#7a81ff` | Lavender | `#d783ff` |
| Bubblegum | `#ff85ff` | Carnation | `#ff8ad8` |

Licorice (`#000000`) and Snow (`#ffffff`) are the same as Black and White, so they
are merged — 48 entries in total. Colours are saved as hex (`bgHex`/`fgHex`), so a
future reordering of the palette cannot repaint saved patches.

## Squeegee Blank

A blank panel to fill gaps in a patch. No ports, no text, no logo.

| Property | Values |
|---|---|
| Fill | **Solid** (default), **Diagonal from top left** or **Diagonal from top right**: two triangles split corner to corner, whatever the width |
| Background | the whole crayon palette, 48 colours (default **Eggplant**); with a diagonal fill, the triangle above the diagonal |
| Foreground | same palette (default **Strawberry**): the triangle below the diagonal |
| Transparency | **Transparent background** or **Transparent foreground**, separate from the colours: that triangle shows the rack behind it. Only a diagonal fill can be transparent, and only one triangle at a time: switching one on switches the other off, and choosing Solid switches both off. Picking a colour switches it off again |
| Flip colours | swaps background and foreground, transparency included |
| Width | 1–300 HP, default 8 HP |
| Resizing | drag either edge (12 px invisible zone, at most a quarter of a narrow panel), 1 HP steps |
| Menu | Fill, Background, Foreground, Transparent background, Transparent foreground, **Flip colours**; **Make other Blank modules the same background / foreground**, **Make other Blank & Typo modules the same background / foreground** (colour and transparency; a Typo's foreground is its text colour) |
| Dragging the module | anywhere else on the panel (no input gets in the way) |

Everything is saved in the patch (`widthHP`, `fill`, `bgHex`, `fgHex`, `bgTransparent`,
`fgTransparent`). A panel that is partly transparent has no drop shadow, which would
otherwise darken the rack behind it. The maximum is the
`BLANK_MAX_HP` constant in `src/SqueegeeBlank.cpp`.

## Squeegee Backdrop

A 4 HP module that repaints the rack background (and draws its own panel as a 1:1
preview of what it does).

![Squeegee Backdrop](demo/Squeegee_Backdrop.png)

Demo: [Backdrop basic](https://www.youtube.com/watch?v=gBCfYjZ-DEk) ·
[Backdrop acid, flashing colours](https://www.youtube.com/watch?v=5MGq_TVO9_o)

[![Squeegee Backdrop — demo](https://img.youtube.com/vi/gBCfYjZ-DEk/0.jpg)](https://www.youtube.com/watch?v=gBCfYjZ-DEk)
[![Squeegee Backdrop — acid demo](https://img.youtube.com/vi/5MGq_TVO9_o/0.jpg)](https://www.youtube.com/watch?v=5MGq_TVO9_o)

Demo patches: `demo/Squeegee_Typo_Demo.vcv` (labels) and `demo/Squeegee_Backdrop-Demo.vcv`
(Backdrop driven by an LFO).

| Property | Values |
|---|---|
| Background | the whole crayon palette, 48 colours (default **Eggplant**), or **Transparent background**: the pattern goes straight onto Rack's own rack, and the panel shows the painted rack behind it |
| Vector patterns | Solid / **Polka dots** / Stripes / Grid / **Hearts** / **Starfield** — seamless |
| Raster patterns | **Brutalist**, **Houndstooth** (600:520), **Circles**, **Maze** — seamless tiles; **F-hole**, **Mushroom**, **Star**, **Tree**, **Umbrella**, **Cloud**, **Lightning**, **Globe**, **Recycle**, **Radioactive** — single motifs on a half-step staggered lattice (like Polka dots). PNGs in `res/patterns/*.png`, tinted live with the pattern colour; `Spacing` is the pitch, `Size` the motif width in px (linear) |
| Pattern colour | same palette (default **Strawberry**) |
| Flip colours | swaps background and pattern colour (the BG and FG knobs); a transparent background stays transparent |
| Custom symbol | Right-click → bottom section: **Load symbol SVG...** — the file is parsed at runtime (nanosvg) and drawn as a staggered motif; colour, `Spacing` and `Size` apply; the path is saved in the patch and **Clear symbol** forgets it |
| Spacing | 16 / 24 / 32 / 48 / 64 / 96 / 128 / 192 / 256 / 384 / 512 px |
| Pattern size | 1 → 512 px (1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 40, 48, 64, 80, 96, 128, 160, 192, 256, 320, 384, 512) — dot radius, glyph size, stroke width, or motif width in px, always linear |
| Mode | **Full bleed** (covers the rails too) / **Interior** — the rails stay: the rail is 30 px of metal centred on each 380 px row boundary (15 px above + 15 px below), and those 30 px are not painted |
| Active | checkbox — turns painting off when the patch holds more than one instance |
| Controls | **four knobs** stacked: Size, Spacing, BG, FG — each with a CV jack below it |
| CV | the chosen **input range** sets how many volts equal one full parameter sweep (Size 1–512 px, Spacing 8–512 px, colours 0–47 in palette order). Knob and CV add up; a knob at minimum lets CV drive the whole range |
| CV input range | **0V / +10V** (default) / **-5V / +5V** / **0V / +5V** / **0V / +1V** / **-1V / +1V** — applies to all four inputs |

### How it works (and why it is a side channel)

Rack draws the rack background as the **first child** of `app::RackWidget`: a
`RailWidget` that tiles `res/ComponentLibrary/Rail.svg` (a 304×380 px tile whose
first rect is an opaque `#303030`, with the rails baked into the top and bottom
~15 px). A plugin cannot swap that SVG — `RailWidget::Internal` is `PRIVATE`.

So the module registers its own painter widget **below the module container**,
through public API:

```cpp
rack->addChildBelow(painter, rack->getModuleContainer());
```

It is drawn after the rail (covering `#303030`) and before modules, plugs and
cables, so it never covers or intercepts anything. It draws over `args.clipBox` in
rack coordinates, which makes the pattern scroll and zoom with the rack for free.
Every pattern is a **pure function of rack coordinates** (a lattice plus an integer
cell hash), anchored to `floor(x / spacing) * spacing`, so patterns are seamless in
both directions, deterministic across restarts and stable while scrolling.

Because every pattern repeats, the painter caches **one period** of it (one cell, two
rows for the staggered lattices, 16 × 16 cells for the starfield) in a small
repeating texture rendered at the current zoom, and fills the visible rack with it in
a single call. The cost no longer depends on zoom, spacing or window size, scrolling
never re-renders anything, and colour changes (including colour CV) only change the
tint. Size and spacing follow CV smoothly, not in whole pixels.

**Risks:** this is not official Rack API — it relies on child order and on
`addChildBelow` existing. A Rack update can change how the rack is painted and the
module may stop working (worst case the background ends up above the modules). A
patch using this module does not travel well to a machine without the plugin, which
simply shows the standard background.

## Squeegee DualSense

![Squeegee DualSense, Gates, Feedback and Gyro](docs/dualsense/overview.png)

Four modules for the PlayStation 5 controller (DualSense and DualSense Edge), on macOS,
Windows and Linux, over USB or Bluetooth:

| Module | Width | Job |
|---|---|---|
| **Squeegee DualSense** | 30 HP | Reads the controller. CV for sticks, triggers and touchpad; maps any control to any parameter. |
| **Squeegee DualSense Gates** | 18 HP | A gate or trigger for every button and for one- and two-finger touch. |
| **Squeegee DualSense Feedback** | 18 HP | Trigger resistance, rumble, lightbar, player LEDs and Mute LED, all with CV. |
| **Squeegee DualSense Gyro** | 18 HP | Motion as CV: tilt, twist, shake, spin, movement, with a clutch. |

The expanders sit in the same row as the Squeegee DualSense module.

**→ [Read the full Squeegee DualSense manual](docs/DualSense.md)** for connecting, mapping, the
touchpad, every expander and troubleshooting.

Demo patch: [demo/Squeegee_DualSense-Demo.vcv](demo/Squeegee_DualSense-Demo.vcv), a small
synth and drum kit played from the controller, built from VCV Fundamental and Squeegee
modules.

On Linux the controller needs a udev rule before Rack may open it; see
[Connecting](docs/DualSense.md#1-connecting) in the manual.

## Installation

### A) From the built package

```bash
cp dist/Squeegee-2.3.1-mac-arm64.vcvplugin \
   "$HOME/Library/Application Support/Rack2/plugins-mac-arm64/"
```

Then **quit and restart VCV Rack**. On startup Rack extracts every `.vcvplugin` in
that folder into `plugins-mac-arm64/Squeegee/` and deletes the package
(`extractPackages`).

Check that it loaded:

```bash
grep -i -E 'squeegee|Typo' "$HOME/Library/Application Support/Rack2/log.txt" | tail -20
```

The module browser then shows **Squeegee → Typo / Blank / Backdrop**.

### B) With `make install`

```bash
make install     # builds, packages and copies the package into plugins-mac-arm64
```

### C) Manual extraction (without Rack's auto-extract)

```bash
mkdir -p "$HOME/Library/Application Support/Rack2/plugins-mac-arm64/Squeegee"
tar --zstd -xf dist/Squeegee-2.3.1-mac-arm64.vcvplugin \
    -C "$HOME/Library/Application Support/Rack2/plugins-mac-arm64/"
```

Package contents: `plugin.dylib`, `plugin.json`, `LICENSE.txt`, `res/fonts/iAWriterDuoS-*.ttf`,
`res/fonts/iAWriterDuo-LICENSE.md`, `res/patterns/*.png` and `res/logo/`.

### If you installed 2.3.0

Version 2.3.0 briefly used the plugin slug `squeegee-design`; every other version
uses `Squeegee`. Rack treats them as two different plugins, so if you had 2.3.0:

1. Remove its plugin folder, or the modules show up twice in the browser:

   ```bash
   rm -rf "$HOME/Library/Application Support/Rack2/plugins-mac-arm64/squeegee-design"
   ```

2. Convert patches you saved with 2.3.0 (Rack closed, or at least the patch not
   open). Each file is kept as `<name>.vcv.bak`:

   ```bash
   tools/migrate-patch.sh ~/path/to/MyPatch.vcv
   ```

3. Presets saved with 2.3.0 move from `presets/squeegee-design/` back to
   `presets/Squeegee/` in the Rack2 user folder.

Patches saved with 2.2.0 or older work as they are.

### Uninstall

```bash
rm -rf "$HOME/Library/Application Support/Rack2/plugins-mac-arm64/Squeegee"
```

## Building from source

The Rack SDK version must match the installed Rack (2.6.4 here):

```bash
cd ~/Code/VCV
curl -LO https://vcvrack.com/downloads/Rack-SDK-2.6.4-mac-arm64.zip
unzip -q Rack-SDK-2.6.4-mac-arm64.zip      # creates ~/Code/VCV/Rack-SDK

cd ~/Code/VCV/squeegee
make            # plugin.dylib
make dist       # dist/Squeegee-2.3.1-mac-arm64.vcvplugin
make install    # straight into the Rack2 user folder
```

`RACK_DIR` defaults to `../Rack-SDK` (next to this folder) in the `Makefile`; override it with
`make RACK_DIR=/path/to/Rack-SDK`.

Dependencies: `jq`, `make`, clang (Xcode Command Line Tools), `zstd`.
`plugin.json` is the required manifest (slug, version, license, author, modules);
Rack 2.6 registers modules from it.

### Linux, Windows and Intel Macs

Every push to GitHub builds the plugin for `lin-x64`, `win-x64`, `mac-x64` and
`mac-arm64` (`.github/workflows/build.yml`), with the official Rack SDK and each
platform's own compiler. The packages are attached to the run as artifacts
(Actions tab → the run → Artifacts); nothing is published.

## Project structure

```
squeegee/
├── Makefile
├── plugin.json                 # plugin and module manifest
├── src/
│   ├── plugin.hpp              # extern pluginInstance, models
│   ├── plugin.cpp              # void init(Plugin*) — Rack 2.5+ API
│   ├── SqueegeeTypo.cpp        # Typo: module + widget + text field
│   ├── SqueegeeBlank.cpp       # Blank: module + widget + two resize handles
│   ├── SqueegeeBackdrop.cpp    # Backdrop: module + rack painter + patterns
│   ├── Logo.hpp                # shared logo drawing (nanoVG paths)
│   ├── Swatches.hpp            # shared crayon palette (48 colours)
│   ├── SqueegeeLogo.hpp        # logo as nanoVG commands (generated)
│   ├── DualSense.cpp           # Squeegee DualSense: controller → mapping, CV, touchpad mouse
│   ├── DualSenseGates.cpp      # Squeegee DualSense Gates expander
│   ├── DualSenseFeedback.cpp   # Squeegee DualSense Feedback expander (rumble, triggers, LEDs)
│   ├── DualSenseGyro.cpp       # Squeegee DualSense Gyro expander (motion, clutch)
│   ├── DualSenseFamily.hpp     # finding the DualSense row, Gates message
│   ├── DsHid.hpp/.cpp          # HID: IOKit (macOS), SetupAPI (Windows), hidraw (Linux)
│   ├── DsReport.hpp            # DualSense report parser (no Rack dependency)
│   ├── PanelKit.hpp            # DualSense panel drawing and colours
│   └── Ranges.hpp              # CV voltage ranges and jack menus
├── res/DualSense*.svg          # DualSense panels and controller silhouette
├── res/fonts/                  # bundled typeface, Regular + Bold + OFL licence
├── res/logo/                   # squeegee_S-01.svg (logo source)
├── res/patterns/               # raster pattern tiles (white on transparent)
├── tools/svg2nvg.py            # SVG → nanoVG path converter
├── tools/migrate-patch.sh      # moves 2.3.0 and DualSense beta patches to the slug "Squeegee"
├── tools/dualsense/            # DualSense test programs (probe, dstest) and cross build
├── docs/DualSense.md           # DualSense manual, pictures in docs/dualsense/
└── demo/                       # demo patches
```

## Implementation notes

* The font face must be bound (`nvgFontFaceId`) on **every** draw, even when the
  layout comes from the cache — otherwise nanoVG reuses whatever face was current
  and the text renders in Rack's default font.
* `SqueegeeLabelField : ui::TextField` — the field has no background and draws
  itself: face from `res/fonts/`, colour, alignment and rotation from the module;
  the caret, the selection and click positions (`getTextPosition`) all come from a
  custom layout.
* Layout (`computeLayout`): the text splits on `\n` and, in horizontal mode, wraps
  by words (atoms are words; an over-long word breaks by characters). The block
  height is `fs + (n-1)·1.25·fs`; the font shrinks only when the block does not fit
  the height (horizontal) or a line does not fit the length (vertical).
* Insets: vertical mode — 1 HP `0,0,0,16` (no sides, 16 px at the bottom), 2 HP and
  up `1,1,0,16`; horizontal mode `16,16,0,16`.
* Type size is the **largest size that still fits** (bisect between 4 px and the
  requested value), so a larger request can never render smaller. Vertical mode
  also measures the real ink height (`nvgTextBounds`), which is the difference
  between ~15 px type and ~10 px type in a 1 HP strip.
* Vertical text is `nvgRotate(±π/2)` around the centre of the drawing area (the sign
  is Rotate 180).
* The panel is not an SVG: `ModuleWidget::draw` fills a rectangle with the
  background colour — that is why black is truly black and there is no frame.
* The logo is `squeegee_S-01.svg` converted to nanoVG paths (`tools/svg2nvg.py` →
  `src/SqueegeeLogo.hpp`, 49 commands), so it can be tinted with any palette colour.
  It is drawn single-colour at `GRIP_LOGO_ALPHA = 0.45`, always 16 px
  (`GRIP_LOGO_SIZE`), 3 px below the top edge (`GRIP_LOGO_PAD_TOP`), centred in
  vertical mode and aligned with the text in horizontal mode.
* Runtime width change: `box.size.x` plus `APP->scene->rack->setModulePosForce()`.
* The right edge is a `SqueegeeLabelResizeHandle` (an invisible OpaqueWidget above
  the text field): on press it stores the starting width and mouse position, in
  `onDragMove` it computes `startWidth + (mouse.x - startMouseX)`, rounds to whole
  HP and leaves the left edge alone — no accumulation of deltas, so the width never
  drifts on its own.
* Text sync: the field pushes its text to the module in `step()`, and the module
  pushes back only when `textDirty` is set (patch/preset load) — otherwise it would
  fight the typing.
* Rack draws the module browser preview with a **NULL module**, so every widget
  falls back to its default instance when `getModule<T>()` returns null; that is
  what gives each module a coloured preview tile.

## Fonts and licences

**iA Writer Duo S** is a modification of IBM Plex, licensed under the **SIL Open
Font License 1.1** — © 2018 Information Architects Inc. with Reserved Font Name
“iA Writer”, based on IBM Plex © 2017 IBM Corp. with Reserved Font Name “Plex”.
The full licence ships with the font as `res/fonts/iAWriterDuo-LICENSE.md`.
Upstream: <https://github.com/iaolo/iA-Fonts>.

The OFL allows the fonts to be bundled, embedded, redistributed and sold with any
software as long as the reserved names are not used by derived versions, the
copyright and licence travel with the files, and the font is not sold on its own.
The bundled `.ttf` files are unmodified; if you ever modify or subset them, rename
them — “iA Writer” is a reserved font name.

The plugin source is **MIT** — see `LICENSE.txt`.

## Artwork

The Squeegee logo (`res/logo/`) and the raster pattern tiles (`res/patterns/`) are
original artwork made for this plugin, drawn by the author or generated with AI
tools. They are distributed under the same MIT licence as the source.

The Squeegee DualSense panels and the controller silhouette (`res/DualSense*.svg`) are drawn by the
author, MIT as well. DualSense and PlayStation are trademarks of Sony Interactive
Entertainment; Squeegee is not made, approved or endorsed by Sony.
