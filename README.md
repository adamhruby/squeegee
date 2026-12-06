# Squeegee — VCV Rack 2

Vydává **Squeegee**: tři moduly — **Typo**, **Blank**, **Backdrop**.

* **Squeegee Typo** (`Typo`) — přepisovatelný label, text se píše přímo do panelu
  (chování NYSTHI Label / LabelSlim), font **iA Writer Duo S**, Apple crayon paleta.
* **Squeegee Blank** (`Blank`) — prázdný panel, jen barva pozadí, libovolně
  resizeovatelný 1–100 HP (za levý i pravý okraj), bez loga.
* **Squeegee Backdrop** (`Backdrop`) — přebarví **celé pozadí racku**:
  Apple crayon barvy + vzory (puntíky, pruhy, mřížka), full bleed nebo jen vnitřek
  mezi lištami.

## Squeegee Typo — co umí

| Vlastnost | Hodnoty |
|---|---|
| Šířka | **Slim 1 HP**, **Mid 2 HP**, **Fat 4 HP**, **Mega 8 HP** (default), **Notes 16 HP**, **Duo 32 HP**, **Signpost 64 HP** |
| Šířka tažením | **pravý okraj** panelu, kroky po 1 HP, 1–64 HP (vertikální) / 8–64 HP (horizontální); levý okraj zůstává |
| Pozadí | celý Apple crayon vzorník, 48 barev v pořadí vzorníku (default **Eggplant**) |
| Barva písma | stejná paleta (default **Strawberry**) |
| Default | **Mid 2 HP, 32 px, Bold**, bílé písmo na čistě černém pozadí, zarovnání Start |
| Font | iA Writer Duo S Regular / Bold (SIL OFL 1.1, přibalený) |
| Orientace | Vertical (default, otočeno o 180°, zarovnáno dolů) / Horizontal top / Horizontal mid / Horizontal bottom |
| Rotace | **Rotate 180 (vertical)** — účaří na levé straně místo pravé |
| Zarovnání | Start / Centre / **End (default)** — ve směru čtení |
| Velikost | 12, 16, 20, 24, 32, 40, 52, 64, 96, 112, 128, 160, 192, 224, 256 px |
| Vertikální mód | nulový padding, žádné zalamování; text se zmenší, když se nevejde; **Shift+Enter** přidá řádek, pokud je místo |
| Horizontální mód | padding 16 px zleva, zprava a zespoda (shora 0), **automatické zalamování** řádků (měří se reálný řetězec, takže nikdy nepřeteče), **Enter = nový řádek**; písmo se zmenší až když je box plný — a jen na největší velikost, která se vejde |

Text (i s odřádkováním) se ukládá do patche/presetu (`dataToJson`), takže se po
znovuotevření objeví přesně to, co jsi napsal.

## Ovládání

1. **Klikni kamkoli do panelu** (kromě horního proužku a pravého okraje) — objeví se
   kurzor, panel *je* input.
2. Piš. Backspace, Delete, šipky, Cmd+A/C/V fungují standardně.
3. **Vertikální mód:** Enter / Escape ukončí editaci, **Shift+Enter** přidá řádek.
   **Horizontální mód:** **Enter přidá řádek**, Escape ukončí editaci.
4. **Horní proužek (32 px)** s poloprůsvitným obrysem loga squeegee slouží k tažení
   modulu po racku (kdyby celý panel byl input, modul by se nedal přemístit).
5. **Pravý okraj panelu** (neviditelných 5 px) mění šířku: velikost se hýbe jen s pohybem
   myši, držení bez pohybu nic nemění, puštění tlačítka změnu ukončí. Levý okraj zůstává.
6. **Pravé tlačítko** = kontextové menu: Width, Background, Text colour, Text size,
   Typeface weight, Orientation, Rotate 180, Alignment, Clear text, Reset to defaults.

## Paleta — celý Apple crayon box v pořadí vzorníku (sRGB)

| Název | Hex | Název | Hex |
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

Licorice (`#000000`) a Snow (`#ffffff`) ze vzorníku jsou totéž co Black a White, takže
jsou sloučené — celkem 48 položek. Barvy se do patche ukládají jako hex (`bgHex`/`fgHex`),
takže budoucí změna pořadí palety nerozhodí uložené patche.

## Squeegee Blank

Prázdný panel na vyplnění děr v patchi. Žádné porty, žádný text, žádné logo.

| Vlastnost | Hodnoty |
|---|---|
| Pozadí | celý Apple crayon vzorník, 48 barev (default **Eggplant**) |
| Šířka | 1–100 HP, default 8 HP |
| Změna šířky | tažení pravého okraje (5 px neviditelná zóna), kroky po 1 HP, levý okraj zůstává |
| Menu | jen `Background` (barvy mají barevnou tečku) |
| Tažení modulu | kdekoliv po panelu (žádný input ho neblokuje) |

Šířka i barva se ukládají do patche (`widthHP`, `bgHex`). Maximum je konstanta
`BLANK_MAX_HP` v `src/SqueegeeBlank.cpp`.

## Squeegee Backdrop

Modul 4 HP, který překreslí pozadí celého racku (a svůj panel kreslí jako 1:1 náhled).

| Vlastnost | Hodnoty |
|---|---|
| Pozadí | celý Apple crayon vzorník, 48 barev (default **Eggplant**) |
| Vzor | Solid / **Polka dots** / Stripes / Grid / **Hearts** / **Lips** (pusy) / **Starfield** — vektorové, seamless |
| Vzor – rastr | **Brutalist**, **Houndstooth** (poměr 600:520), **Circles**, **Maze** — seamless dlaždice; **F-hole**, **Mushroom**, **Star**, **Tree**, **Umbrella**, **Cloud**, **Lightning**, **Globe**, **Recycle**, **Radioactive** — samostatné motivy na půlkrokově posunuté mřížce (jako Polka dots). PNG v `res/patterns/*.png`, obarvené živě barvou vzoru; `Spacing` = rozteč, `Size` = šířka motivu v px (lineárně) |
| Barva vzoru | stejná paleta (default **Strawberry**) |
| Vlastní symbol | Pravý klik → sekce dole: **Load symbol SVG...** — soubor se parsuje za běhu (nanosvg) a kreslí se jako půlkrokový motiv; barva, `Spacing` i `Size` platí; cesta se ukládá do patche, položka **Clear symbol** ji zapomene |
| Spacing | 16 / 24 / 32 / 48 / 64 / 96 / 128 / 192 / 256 / 384 / 512 px |
| Pattern size | 1 → 512 px (1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 40, 48, 64, 80, 96, 128, 160, 192, 256, 320, 384, 512) — u puntíků poloměr, u srdíček/pus velikost, u pruhů/mřížky tloušťka, u motivů (F-hole, Mushroom, Star, Tree, Umbrella, Cloud, Lightning) šířka motivu v px — vše lineárně |
| Režim | **Full bleed** (překryje i lišty) / **Interior** — lišty zůstanou: nemaluje se horních 15 px ani dolních 15 px každé 3U řady (`Rail.svg` má lištu přesně v prvních/posledních 15 px) |
| Active | checkbox — vypne kreslení, když máš v patchi víc instancí |
| Ovládání | pod sebou **4 potenciometry**: Size, Spacing, BG, FG — pod každým jack s CV (0–10 V) |
| CV | zvolený **input range** určuje, kolik voltů = jeden plný rozsah parametru (Size 1–512 px, Spacing 8–512 px, barvy 0–47 podle pořadí palety). Knob a CV se sčítají; knob na minimu = CV řídí celý rozsah |
| CV input range | **0V / +10V** (default) / **-5V / +5V** / **0V / +5V** / **0V / +1V** / **-1V / +1V** — platí pro všechny čtyři vstupy |

### Jak to funguje (a proč je to „side-channel")

Rack kreslí pozadí racku jako **první child** `app::RackWidget`: `RailWidget`, který
dlaždicuje `res/ComponentLibrary/Rail.svg` (dlaždice 304×380 px, její první rect je
neprůhledný `#303030`, lišty jsou zapečené v horních/dolních ~15 px). Vyměnit ten SVG
plugin nemůže (`RailWidget::Internal` je `PRIVATE`).

Modul proto při přidání do racku zaregistruje vlastní kreslicí widget **pod kontejner
modulů** veřejným API:

```cpp
rack->addChildBelow(painter, rack->getModuleContainer());
```

Ten se kreslí až po liště (takže překryje `#303030`) a před moduly/plugy/kabely, takže
nic nezakrývá a nechytá kliknutí. Kreslí přes `args.clipBox` v rackových souřadnicích →
vzory scrollují a zoomují s rackem samy. Všechny vzory jsou **čistou funkcí rackových
souřadnic** (mřížka + celočíselný hash buňky), takže jsou seamless v obou směrech a nic
neplave při scrollování — kotví se na `floor(x/spacing)*spacing`,
takže „neplavou" při scrollování.

**Rizika:** není to oficiální API Racku — stojí na pořadí children a na `addChildBelow`.
Když Rack změní kreslení racku, může modul přestat fungovat (nejhůř se pozadí objeví nad
moduly). Patch s tímto modulem je nepřenosný na stroj bez pluginu (uvidí standardní pozadí).

## Instalace

### A) Z hotového balíčku (nejrychlejší)

Balíček `dist/Squeegee-2.0.0-mac-arm64.vcvplugin` už je zbuildovaný.

```bash
cp ~/Code/VCV/squeegee/dist/Squeegee-2.0.0-mac-arm64.vcvplugin \
   "$HOME/Library/Application Support/Rack2/plugins-mac-arm64/"
```

Pak **ukonči a znovu spusť VCV Rack**. Při startu Rack balíček sám rozbalí do
složky `plugins-mac-arm64/Squeegee/` a soubor `.vcvplugin` smaže
(funkce `extractPackages` v `src/plugin.cpp` Racku).

Kontrola, že se modul načetl:

```bash
grep -i -E 'squeegee|SqueegeeLabel' "$HOME/Library/Application Support/Rack2/log.txt" | tail -20
```

V modul browseru pak najdeš **Squeegee → Label** (sekce Utility).

### B) Přes `make install`

```bash
cd ~/Code/VCV/squeegee
make install     # zbuildí, zabalí a zkopíruje balíček do plugins-mac-arm64
```

### C) Ruční rozbalení (bez Rackova autoextractu)

```bash
mkdir -p "$HOME/Library/Application Support/Rack2/plugins-mac-arm64/Squeegee"
tar --zstd -xf dist/Squeegee-2.0.0-mac-arm64.vcvplugin \
    -C "$HOME/Library/Application Support/Rack2/plugins-mac-arm64/"
```

Obsah balíčku: `plugin.dylib`, `plugin.json`, `res/fonts/iAWriterDuoS-Regular.ttf`,
`res/fonts/iAWriterDuoS-Bold.ttf`, `res/fonts/iAWriterDuo-LICENSE.md`.

### Odinstalace

```bash
rm -rf "$HOME/Library/Application Support/Rack2/plugins-mac-arm64/Squeegee"
```

## Build ze zdrojů

Rack SDK (verze musí odpovídat nainstalovanému Racku; tady 2.6.4 = Rack 2.6.4):

```bash
cd ~/Code/VCV
curl -LO https://vcvrack.com/downloads/Rack-SDK-2.6.4-mac-arm64.zip
unzip -q Rack-SDK-2.6.4-mac-arm64.zip      # vznikne ~/Code/VCV/Rack-SDK

cd ~/Code/VCV/squeegee
make            # plugin.dylib
make dist       # dist/Squeegee-2.0.0-mac-arm64.vcvplugin
make install    # rovnou do Rack2 user folderu
```

`RACK_DIR` je v `Makefile` nastavený na `~/Code/VCV/Rack-SDK`; jinam ho předáš
přes `make RACK_DIR=/cesta/k/Rack-SDK`.

Závislosti: `jq`, `make`, Apple clang (Command Line Tools), `zstd`.
`plugin.json` je povinný manifest (slug, version, license, author, modules) — Rack 2.6
podle něj modul registruje.

## Struktura

```
squeegee/
├── Makefile
├── plugin.json              # manifest pluginu a modulu
├── src/
│   ├── plugin.hpp           # extern pluginInstance, model
│   ├── plugin.cpp           # void init(Plugin*) — Rack 2.5+ API
│   ├── SqueegeeLabel.cpp    # label: modul + widget + textové pole
│   ├── SqueegeeBlank.cpp    # blank: modul + widget + dva resize handle
│   ├── SqueegeeBackground.cpp # Backdrop: modul + rack painter + vzory
│   ├── Logo.hpp             # sdílené kreslení loga (nanoVG cesty)
│   ├── Swatches.hpp         # sdílená Apple crayon paleta (48 barev)
├── res/fonts/               # iA Writer Duo S Regular + Bold + OFL licence
├── res/logo/                # squeegee_S-01.svg (originál loga)
├── src/SqueegeeLogo.hpp     # logo jako nanoVG příkazy (generované)
├── tools/svg2nvg.py         # konvertor SVG → nanoVG cesty
└── dist/                    # hotový .vcvplugin balíček
```

## Jak je to uvnitř

* Font se musí vázat (`nvgFontFaceId`) při **každém** kreslení, i když se layout bere
  z cache — jinak nanoVG použije poslední face a text vypadá jako výchozí font Racku.
* `SqueegeeLabelField : ui::TextField` — pole nemá žádné pozadí, kreslí se samo:
  font z `res/fonts/`, barva, zarovnání a rotace z modulu; caret, výběr i pozice
  kliknutí (`getTextPosition`) se počítají vlastním layoutem.
* Layout (`computeLayout`): text se dělí na `\n`, v horizontálním módu se navíc zalamuje
  po slovech (atomy = slova, příliš dlouhé slovo se láme po znacích). Výška bloku je
  `fs + (n-1)·1,25·fs`; font se zmenší až když blok nevyjde na výšku (horizontální)
  nebo řádek na délku (vertikální).
* Insety: vertikální mód — 1 HP `0,0,0,16` (žádné strany, jen 16 px zdola), 2 HP a víc
  `1,1,0,16`; horizontální mód `16,16,0,16`.
* Velikost písma: hledá se **největší velikost, která se ještě vejde** (bisect mezi 4 px
  a zvolenou hodnotou). Zvětšení volby tedy nikdy nezmenší výsledek: když se
  zvolená velikost nevejde, použije se maximum, které do boxu jde. Ve vertikálním módu se
  navíc měří skutečná výška inkoustu (`nvgTextBounds`), takže v 1 HP je písmo opravdu
  maximální, ne omezené „em boxem".
* Vertikální text = `nvgRotate(±π/2)` kolem středu kreslicí plochy (znaménko = Rotate 180).
* Panel není SVG: `ModuleWidget::draw` vyplní obdélník barvou pozadí — proto je
  černá opravdu čistě černá a bez rámečku.
* Logo je tvůj `squeegee_S-01.svg` převedený na nanoVG cesty
  (`tools/svg2nvg.py` → `src/SqueegeeLogo.hpp`, 49 příkazů), takže se dá obarvit
  libovolnou barvou palety. Kreslí se jednobarevně s `GRIP_LOGO_ALPHA = 0,45`,
  **vždy 16 px** (`GRIP_LOGO_SIZE`), 3 px od horního okraje (`GRIP_LOGO_PAD_TOP`)
  a vodorovně na střed.
  Originál je v `res/logo/squeegee_S-01.svg`.
* Změna šířky za běhu: `box.size.x` + `APP->scene->rack->setModulePosForce()`.
* Pravý okraj = `SqueegeeLabelResizeHandle` (neviditelný OpaqueWidget nad textovým polem):
  při stisku si uloží startovní šířku i polohu myši, v `onDragMove` počítá
  `startWidth + (mouse.x - startMouseX)`, zaokrouhlí na celé HP a levý okraj nechá být
  (žádné kumulativní sčítání delt, takže se velikost sama nerozjede).
* Synchronizace textu: pole v `step()` posílá text do modulu, modul posílá zpět jen
  když je nastavený `textDirty` (načtení patche/presetu) — jinak by se přepisovalo psaní.

## Font

iA Writer Duo S je modifikace IBM Plex, licence **SIL OFL 1.1** (`res/fonts/iAWriterDuo-LICENSE.md`).
Přibaleno se svolením licence; původní projekt: <https://github.com/iaolo/iA-Fonts>.
Pokud modul někam publikuješ, nech v něm ten licence file a uveď credit iA Writer.

## Licence modulu

MIT — viz `LICENSE`.
