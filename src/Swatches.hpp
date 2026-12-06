// Apple's classic crayon box, shared by every Squeegee module.
//
// The order is the palette order: the two neutrals first, then the box itself.
// Licorice and Snow are the same colours as Black and White, so they are merged
// instead of duplicated. Colour indices are persisted as hex strings, so the
// order of this table is not part of the patch format.
#pragma once

#include <rack.hpp>

namespace squeegee {


static int clampInt(int v, int lo, int hi) {
	return v < lo ? lo : (v > hi ? hi : v);
}

struct Swatch {
	const char* name;
	int hex;
};

static const int NUM_SWATCHES = 48;
static const Swatch SWATCHES[NUM_SWATCHES] = {
	{"Black",      0x000000},
	{"White",      0xffffff},
	{"Lead",       0x212121},
	{"Tungsten",   0x424242},
	{"Iron",       0x5e5e5e},
	{"Steel",      0x797979},
	{"Tin",        0x919191},
	{"Nickel",     0x929292},
	{"Aluminum",   0xa9a9a9},
	{"Magnesium",  0xc0c0c0},
	{"Silver",     0xd6d6d6},
	{"Mercury",    0xebebeb},
	{"Cayenne",    0x941100},
	{"Mocha",      0x945200},
	{"Asparagus",  0x929000},
	{"Fern",       0x4f8f00},
	{"Clover",     0x008f00},
	{"Moss",       0x009051},
	{"Teal",       0x009193},
	{"Ocean",      0x005493},
	{"Midnight",   0x011993},
	{"Eggplant",   0x531b93},
	{"Plum",       0x942193},
	{"Maroon",     0x941751},
	{"Maraschino", 0xff2600},
	{"Tangerine",  0xff9300},
	{"Lemon",      0xfffb00},
	{"Lime",       0x8efa00},
	{"Spring",     0x00fa00},
	{"Sea Foam",   0x00fa92},
	{"Turquoise",  0x00fdff},
	{"Aqua",       0x0096ff},
	{"Blueberry",  0x0433ff},
	{"Grape",      0x9437ff},
	{"Magenta",    0xff40ff},
	{"Strawberry", 0xff2f92},
	{"Salmon",     0xff7e79},
	{"Cantaloupe", 0xffd479},
	{"Banana",     0xfffc79},
	{"Honeydew",   0xd4fb79},
	{"Flora",      0x73fa79},
	{"Spindrift",  0x73fcd6},
	{"Ice",        0x73fdff},
	{"Sky",        0x76d6ff},
	{"Orchid",     0x7a81ff},
	{"Lavender",   0xd783ff},
	{"Bubblegum",  0xff85ff},
	{"Carnation",  0xff8ad8},
};

static const int SWATCH_BLACK = 0;
static const int SWATCH_WHITE = 1;

/** Palette order of the first release, for patches saved before the reorder. */
static const int LEGACY_SWATCHES[8] = {
	0x000000, 0xffffff, 0x8efa00, 0xff2f92, 0x9437ff, 0xfffc79, 0xff2600, 0x531b93,
};

static NVGcolor swatchColor(int i) {
	int hex = SWATCHES[clampInt(i, 0, NUM_SWATCHES - 1)].hex;
	return nvgRGB((hex >> 16) & 0xff, (hex >> 8) & 0xff, hex & 0xff);
}

static int findSwatch(int hex) {
	for (int i = 0; i < NUM_SWATCHES; i++) {
		if (SWATCHES[i].hex == hex)
			return i;
	}
	return 0;
}

static const char* swatchName(int i) {
	return SWATCHES[clampInt(i, 0, NUM_SWATCHES - 1)].name;
}

/** Parses "#rrggbb"; NULL (a JSON value that was not a string) parses as black. */
static int parseHex(const char* p) {
	if (!p)
		return 0;
	if (*p == '#')
		p++;
	return (int) strtol(p, NULL, 16);
}

static std::string hexString(int swatchId) {
	return string::f("#%06x", SWATCHES[clampInt(swatchId, 0, NUM_SWATCHES - 1)].hex);
}


} // namespace squeegee
