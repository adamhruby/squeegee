#include "plugin.hpp"
#include "Swatches.hpp"
#include "History.hpp"
#include "Logo.hpp"

#include <sys/stat.h>
#include <map>
#include <osdialog.h>
#include <vector>
#include <window/Svg.hpp>
#include <app/ParamWidget.hpp>
// The SVG parser (nsvgParse) comes from libRack, which already compiles
// nanosvg; only the rasterizer, which Rack does not ship, is compiled here.
#include <nanosvg.h>
#define NANOSVGRAST_IMPLEMENTATION
#include <nanosvgrast.h>
#include <nanovg_gl_utils.h>
#include <stb_image.h>

// Squeegee Background — repaints the whole rack background.
//
// Rack draws the rack background as the first child of `app::RackWidget`: a
// `RailWidget` that tiles `res/ComponentLibrary/Rail.svg` (a 304x380 px tile
// whose first rect is an opaque #303030, with the rails baked into its top and
// bottom edges). There is no API to replace that SVG, so this module registers
// its own painter widget *below the module container* and paints whatever it
// likes there:
//
//     rack->addChildBelow(painter, rack->getModuleContainer());
//
// The painter is drawn after the rail (covering Rack's background) and before
// every module, plug and cable, so it never eats clicks and never covers a
// module. It draws over `args.clipBox` in rack coordinates, so the pattern
// scrolls and zooms with the rack for free.
//
// Every pattern is a pure function of the rack coordinates (a lattice plus an
// integer hash per cell), so all of them tile seamlessly in every direction.


namespace squeegee {


static const int BG_DEFAULT_HP = 4;
/** Panel layout: four knob/jack pairs, then the on/off button under them. */
static const float BG_KNOB_Y = 47.f;
static const float BG_STEP_Y = 74.f;
/** Knob to its own jack; much smaller than the gap between pairs. */
static const float BG_JACK_DY = 26.f;
// Rack's res/ComponentLibrary/Rail.svg tiles 304x380: the metal rail with
// screws is the first and last ~15 px. Keep exactly those, paint everything
// else (including the shadow band under the top rail).
/** Last path component, for menu labels. */
static std::string fileLabel(const std::string& path) {
	size_t slash = path.find_last_of('/');
	return slash == std::string::npos ? path : path.substr(slash + 1);
}

/** Volts that span one full parameter range, per CV input range setting. */
static const float CV_RANGES[5][2] = {
	{0.f, 10.f},    // 0V / +10V
	{-5.f, 5.f},    // -5V / +5V
	{0.f, 5.f},     // 0V / +5V
	{0.f, 1.f},     // 0V / +1V
	{-1.f, 1.f},    // -1V / +1V
};

/**
	Rack's rail is centred on every 380 px row boundary: 15 px of the row above
	and 15 px of the row below, 30 px of metal in total. Measured in empty rack
	space (where no module covers it): 68 px of metal at 2.27 px/pt = 29.9 pt,
	repeating every 864 px = 380 pt. So a paintable band is
	[boundary + 15, next boundary - 15].
	*/
static const float RAIL_TOP = 15.f;
static const float RAIL_BOTTOM = 15.f;
/** The painter's box is huge so its clip box is always the visible area. */
static const float BG_EXTENT = 100000.f;

enum PatternId {
	PATTERN_SOLID,
	PATTERN_POLKA,
	PATTERN_STRIPES,
	PATTERN_GRID,
	PATTERN_HEARTS,
	/** Retired: no longer offered or drawn. Kept so the ids after it, which
	patches store as numbers, do not shift. Old patches load it as Hearts. */
	PATTERN_LIPS_RETIRED,
	PATTERN_STARS,
	PATTERN_BRUTALIST,
	PATTERN_HOUNDSTOOTH,
	PATTERN_FHOLE,
	PATTERN_CIRCLES,
	PATTERN_MAZE,
	PATTERN_MUSHROOM,
	PATTERN_STAR,
	PATTERN_TREE,
	PATTERN_UMBRELLA,
	PATTERN_CLOUD,
	PATTERN_LIGHTNING,
	PATTERN_GLOBE,
	PATTERN_RECYCLE,
	PATTERN_RADIOACTIVE,
	PATTERN_CUSTOM,
};

/** Raster patterns shipped in res/patterns: white on transparent, tinted live.
motif = false: the image is a seamless tile filling its lattice cell.
motif = true:  the image is a single glyph, drawn `size` px wide and staggered. */
struct RasterPattern {
	const char* path;
	bool motif;
	bool stagger;
};

static const RasterPattern RASTER_PATTERNS[] = {
	{"res/patterns/brutalist.png", false, false},
	{"res/patterns/houndstooth.png", false, false},
	{"res/patterns/fhole.png", true, true},
	{"res/patterns/circles.png", false, false},
	{"res/patterns/maze.png", false, false},
	{"res/patterns/mushroom.png", true, true},
	{"res/patterns/star.png", true, true},
	{"res/patterns/tree.png", true, true},
	{"res/patterns/umbrella.png", true, true},
	{"res/patterns/cloud.png", true, true},
	{"res/patterns/lightning.png", true, true},
	{"res/patterns/globe.png", true, true},
	{"res/patterns/recycle.png", true, true},
	{"res/patterns/radioactive.png", true, true},
};

/** The patterns offered in the menu, in menu order. */
struct PatternEntry {
	int id;
	const char* name;
};

static const PatternEntry PATTERN_MENU[] = {
	{PATTERN_SOLID, "Solid"},
	{PATTERN_POLKA, "Polka dots"},
	{PATTERN_STRIPES, "Stripes"},
	{PATTERN_GRID, "Grid"},
	{PATTERN_HEARTS, "Hearts"},
	{PATTERN_STARS, "Starfield"},
	{PATTERN_BRUTALIST, "Brutalist"},
	{PATTERN_HOUNDSTOOTH, "Houndstooth"},
	{PATTERN_FHOLE, "F-hole"},
	{PATTERN_CIRCLES, "Circles"},
	{PATTERN_MAZE, "Maze"},
	{PATTERN_MUSHROOM, "Mushroom"},
	{PATTERN_STAR, "Star"},
	{PATTERN_TREE, "Tree"},
	{PATTERN_UMBRELLA, "Umbrella"},
	{PATTERN_CLOUD, "Cloud"},
	{PATTERN_LIGHTNING, "Lightning"},
	{PATTERN_GLOBE, "Globe"},
	{PATTERN_RECYCLE, "Recycle"},
	{PATTERN_RADIOACTIVE, "Radioactive"},
	{PATTERN_CUSTOM, "Custom symbol"},
};

static const char* patternName(int id) {
	for (const PatternEntry& p : PATTERN_MENU) {
		if (p.id == id)
			return p.name;
	}
	return "";
}

static const RasterPattern* rasterPattern(int patternId) {
	int i = patternId - PATTERN_BRUTALIST;
	if (i < 0 || i >= (int) (sizeof(RASTER_PATTERNS) / sizeof(RASTER_PATTERNS[0])))
		return NULL;
	return &RASTER_PATTERNS[i];
}

enum ModeId {
	MODE_FULL_BLEED,
	MODE_INTERIOR,
};

static const int NUM_SPACINGS = 11;
static const int SPACINGS[NUM_SPACINGS] = {16, 24, 32, 48, 64, 96, 128, 192, 256, 384, 512};

static const int NUM_SIZES = 22;
static const int SIZES[NUM_SIZES] = {1, 2, 3, 4, 6, 8, 12, 16, 24, 32,
	40, 48, 64, 80, 96, 128, 160, 192, 256, 320, 384, 512};

/* ----------------------------------------------------------- primitives */

/** Deterministic 0..1 hash of a lattice cell, so patterns tile and never jitter. */
static float hash01(int x, int y, int seed) {
	unsigned int h = (unsigned int) x * 374761393u
		+ (unsigned int) y * 668265263u
		+ (unsigned int) seed * 1442695041u;
	h = (h ^ (h >> 13)) * 1274126177u;
	h ^= h >> 16;
	return (float) (h & 0xFFFFFFu) / (float) 0xFFFFFFu;
}

/** Adds a circle as a subpath, without nvgCircle's implicit nvgBeginPath. */
static void circleSubpath(NVGcontext* vg, float cx, float cy, float r) {
	const float k = 0.5522847f * r;
	nvgMoveTo(vg, cx + r, cy);
	nvgBezierTo(vg, cx + r, cy + k, cx + k, cy + r, cx, cy + r);
	nvgBezierTo(vg, cx - k, cy + r, cx - r, cy + k, cx - r, cy);
	nvgBezierTo(vg, cx - r, cy - k, cx - k, cy - r, cx, cy - r);
	nvgBezierTo(vg, cx + k, cy - r, cx + r, cy - k, cx + r, cy);
	nvgClosePath(vg);
}

/** Adds a heart as a subpath, centred on (cx, cy), `k` px across. */
static void heartSubpath(NVGcontext* vg, float cx, float cy, float k) {
	nvgMoveTo(vg, cx, cy + 0.50f * k);
	nvgBezierTo(vg, cx, cy + 0.50f * k, cx - 0.50f * k, cy + 0.15f * k, cx - 0.50f * k, cy - 0.20f * k);
	nvgBezierTo(vg, cx - 0.50f * k, cy - 0.40f * k, cx - 0.35f * k, cy - 0.50f * k, cx - 0.20f * k, cy - 0.50f * k);
	nvgBezierTo(vg, cx - 0.08f * k, cy - 0.50f * k, cx - 0.02f * k, cy - 0.43f * k, cx, cy - 0.35f * k);
	nvgBezierTo(vg, cx + 0.02f * k, cy - 0.43f * k, cx + 0.08f * k, cy - 0.50f * k, cx + 0.20f * k, cy - 0.50f * k);
	nvgBezierTo(vg, cx + 0.35f * k, cy - 0.50f * k, cx + 0.50f * k, cy - 0.40f * k, cx + 0.50f * k, cy - 0.20f * k);
	nvgBezierTo(vg, cx + 0.50f * k, cy + 0.15f * k, cx, cy + 0.50f * k, cx, cy + 0.50f * k);
	nvgClosePath(vg);
}

/** Black or white, whichever reads on top of `c`. */
static NVGcolor contrastColour(NVGcolor c) {
	float lum = 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
	return (lum > 0.55f) ? nvgRGB(0x00, 0x00, 0x00) : nvgRGB(0xff, 0xff, 0xff);
}


/* ----------------------------------------------------------------- module */

enum ParamId {
	SIZE_PARAM,
	SPACING_PARAM,
	BG_PARAM,
	FG_PARAM,
	/** Momentary panel button; the widget turns a press into a toggle of `active`. */
	ACTIVE_PARAM,
	NUM_PARAMS
};

enum LightId {
	ACTIVE_LIGHT,
	NUM_LIGHTS
};

enum InputId {
	SIZE_INPUT,
	SPACING_INPUT,
	BG_INPUT,
	FG_INPUT,
	NUM_INPUTS
};

/** Colour knobs report the swatch name instead of a number. */
struct SwatchQuantity : ParamQuantity {
	std::string getDisplayValueString() override {
		return swatchName(clampInt((int) std::lround(getValue()), 0, NUM_SWATCHES - 1));
	}
};

struct SqueegeeBackground : Module {
	static const int SIZE_LO = 1;
	static const int SIZE_HI = 512;
	static const int SPACING_LO = 8;
	static const int SPACING_HI = 512;

	int bgId = findSwatch(0x531b93);      // Eggplant
	int fgId = findSwatch(0xff2f92);      // Strawberry
	int patternId = PATTERN_MUSHROOM;
	int spacing = 48;
	/** Unrounded spacing and size, knob + CV, for drawing. The integer versions
	moved in whole pixels, so a slow LFO stepped through a dozen values a second
	and the animation looked like a few frames per second. */
	float spacingF = 48.f;
	float sizeF = 24.f;
	/** Pattern size in px: dot radius scale, glyph size, line width… */
	int size = 24;
	int modeId = MODE_FULL_BLEED;
	/** Index into CV_RANGES: how incoming volts are scaled onto a parameter's range. */
	int cvRangeId = 0;
	bool active = true;
	/** No background fill: the pattern goes straight onto Rack's own rack. */
	bool bgTransparent = false;

	/** On/off state lives in the latch param, so the panel and the light agree. */
	bool isActive() { return params[ACTIVE_PARAM].getValue() > 0.5f; }
	/** Draw the pattern through a cached texture instead of rebuilding it. */
	bool cacheEnabled = true;
	/** Smoothed paint time of the rack painter, shown in the menu. */
	float paintMs = 0.f;
	bool paintCached = false;
	/** How many times the pattern texture was rebuilt, for diagnostics. */
	int cacheRenders = 0;

	/** Path of a user-supplied SVG symbol, used by PATTERN_CUSTOM. */
	std::string svgPath;

	SqueegeeBackground() {
		// config(numParams, numInputs, numOutputs, numLights) — lights are the 4th.
		config(NUM_PARAMS, NUM_INPUTS, 0, NUM_LIGHTS);

		configParam(SIZE_PARAM, SIZE_LO, SIZE_HI, size, "Pattern size", " px");
		configParam(SPACING_PARAM, SPACING_LO, SPACING_HI, spacing, "Pattern spacing", " px");
		configParam<SwatchQuantity>(BG_PARAM, 0, NUM_SWATCHES - 1, bgId, "Background colour");
		configParam<SwatchQuantity>(FG_PARAM, 0, NUM_SWATCHES - 1, fgId, "Pattern colour");
		// A latching two-state button: the param itself is the on/off state, so it
		// is saved with the patch and the panel button needs no edge detection.
		configSwitch(ACTIVE_PARAM, 0.f, 1.f, 1.f, "Active", {"Off", "On"});
		configLight(ACTIVE_LIGHT, "Active");

		configInput(SIZE_INPUT, "Size CV");
		configInput(SPACING_INPUT, "Pattern spacing CV");
		configInput(BG_INPUT, "Background colour CV");
		configInput(FG_INPUT, "Pattern colour CV");

		syncDivider.setDivision(256);
	}

	/**
	 * Effective values = knob + CV. Each input takes 0-10 V, which sweeps the
	 * parameter across its whole range, so a knob at 0 turns the input into a
	 * full-range controller and a knob mid-way adds an offset.
	 */
	float cvSpan() const {
		int i = clampInt(cvRangeId, 0, (int) (sizeof(CV_RANGES) / sizeof(CV_RANGES[0])) - 1);
		return std::max(CV_RANGES[i][1] - CV_RANGES[i][0], 0.001f);
	}

	void sync() {
		float baseSize = clamp(params[SIZE_PARAM].getValue(), (float) SIZE_LO, (float) SIZE_HI);
		float baseSpacing = clamp(params[SPACING_PARAM].getValue(), (float) SPACING_LO, (float) SPACING_HI);
		int baseBg = clampInt((int) std::lround(params[BG_PARAM].getValue()), 0, NUM_SWATCHES - 1);
		int baseFg = clampInt((int) std::lround(params[FG_PARAM].getValue()), 0, NUM_SWATCHES - 1);

		// The chosen input range says how many volts equal one full parameter sweep:
		// 0/+10 V -> 10 V, 0/+1 V -> 1 V (ten times more sensitive), -1/+1 V -> 2 V bipolar.
		float span = cvSpan();
		float cvSize = inputs[SIZE_INPUT].getVoltage() / span;
		float cvSpacing = inputs[SPACING_INPUT].getVoltage() / span;
		float cvBg = inputs[BG_INPUT].getVoltage() / span;
		float cvFg = inputs[FG_INPUT].getVoltage() / span;

		sizeF = clamp(baseSize + cvSize * (float) (SIZE_HI - SIZE_LO), (float) SIZE_LO, (float) SIZE_HI);
		spacingF = clamp(baseSpacing + cvSpacing * (float) (SPACING_HI - SPACING_LO),
			(float) SPACING_LO, (float) SPACING_HI);
		size = (int) std::lround(sizeF);
		spacing = (int) std::lround(spacingF);
		bgId = clampInt(baseBg + (int) std::lround(cvBg * (float) (NUM_SWATCHES - 1)), 0, NUM_SWATCHES - 1);
		fgId = clampInt(baseFg + (int) std::lround(cvFg * (float) (NUM_SWATCHES - 1)), 0, NUM_SWATCHES - 1);
	}

	/** The result is only ever looked at by the UI, at frame rate: no need to
	recompute it every sample. 256 samples is ~5 ms at 48 kHz, well under a frame. */
	dsp::ClockDivider syncDivider;

	void process(const ProcessArgs& args) override {
		if (!syncDivider.process())
			return;
		sync();
		active = isActive();
		lights[ACTIVE_LIGHT].setBrightness(active ? 1.f : 0.f);
	}

	NVGcolor bgColor() const {
		return swatchColor(bgId);
	}

	/** What the panel's text and logo sit on: the background colour, or with a
	transparent background roughly Rack's own dark grey rack. */
	NVGcolor panelTone() const {
		return bgTransparent ? nvgRGB(0x30, 0x30, 0x30) : bgColor();
	}

	NVGcolor patternColor() const {
		return swatchColor(fgId);
	}

	static int spacingToIndex(int v) {
		int best = 0;
		for (int i = 1; i < NUM_SPACINGS; i++) {
			if (std::abs(SPACINGS[i] - v) < std::abs(SPACINGS[best] - v))
				best = i;
		}
		return best;
	}

	static int sizeToIndex(int v) {
		int best = 0;
		for (int i = 1; i < NUM_SIZES; i++) {
			if (std::abs(SIZES[i] - v) < std::abs(SIZES[best] - v))
				best = i;
		}
		return best;
	}

	json_t* dataToJson() override {
		json_t* rootJ = json_object();
		// Knob positions, not the CV-modulated result, so a connected CV is not baked in.
		json_object_set_new(rootJ, "knobBg", json_integer((int) std::lround(params[BG_PARAM].getValue())));
		json_object_set_new(rootJ, "knobFg", json_integer((int) std::lround(params[FG_PARAM].getValue())));
		// Size and spacing knobs are continuous: kept exact, so undoing an unrelated
		// change cannot round them.
		json_object_set_new(rootJ, "knobSize", json_real(params[SIZE_PARAM].getValue()));
		json_object_set_new(rootJ, "knobSpacing", json_real(params[SPACING_PARAM].getValue()));
		json_object_set_new(rootJ, "bgHex", json_string(hexString(bgId).c_str()));
		json_object_set_new(rootJ, "bgTransparent", json_boolean(bgTransparent));
		json_object_set_new(rootJ, "patternHex", json_string(hexString(fgId).c_str()));
		json_object_set_new(rootJ, "pattern", json_integer(patternId));
		json_object_set_new(rootJ, "spacing", json_integer(spacing));
		json_object_set_new(rootJ, "size", json_integer(size));
		json_object_set_new(rootJ, "mode", json_integer(modeId));
		json_object_set_new(rootJ, "cvRange", json_integer(cvRangeId));
		json_object_set_new(rootJ, "cache", json_boolean(cacheEnabled));
		// The param, not the copy process() refreshes every 256 samples.
		json_object_set_new(rootJ, "active", json_boolean(isActive()));
		json_object_set_new(rootJ, "svgPath", json_string(svgPath.c_str()));
		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		json_t* bgHexJ = json_object_get(rootJ, "bgHex");
		if (json_is_string(bgHexJ))
			bgId = findSwatch(parseHex(json_string_value(bgHexJ)));
		json_t* bgTransparentJ = json_object_get(rootJ, "bgTransparent");
		if (bgTransparentJ)
			bgTransparent = json_boolean_value(bgTransparentJ);
		json_t* fgHexJ = json_object_get(rootJ, "patternHex");
		if (json_is_string(fgHexJ))
			fgId = findSwatch(parseHex(json_string_value(fgHexJ)));

		json_t* patternJ = json_object_get(rootJ, "pattern");
		if (patternJ) {
			patternId = clampInt((int) json_integer_value(patternJ), 0, PATTERN_CUSTOM);
			if (patternId == PATTERN_LIPS_RETIRED)
				patternId = PATTERN_HEARTS;
		}
		json_t* spacingJ = json_object_get(rootJ, "spacing");
		if (spacingJ)
			spacing = clampInt((int) json_integer_value(spacingJ), 4, 1024);
		json_t* sizeJ = json_object_get(rootJ, "size");
		if (sizeJ) {
			size = clampInt((int) json_integer_value(sizeJ), 1, 512);
		}
		else {
			// The first release called it "weight".
			json_t* weightJ = json_object_get(rootJ, "weight");
			if (weightJ)
				size = clampInt((int) json_integer_value(weightJ), 1, 128);
		}
		json_t* modeJ = json_object_get(rootJ, "mode");
		if (modeJ)
			modeId = clampInt((int) json_integer_value(modeJ), 0, 1);
		json_t* cvRangeJ = json_object_get(rootJ, "cvRange");
		if (cvRangeJ)
			cvRangeId = clampInt((int) json_integer_value(cvRangeJ), 0, 4);
		json_t* activeJ = json_object_get(rootJ, "active");
		if (activeJ) {
			active = json_boolean_value(activeJ);
			params[ACTIVE_PARAM].setValue(active ? 1.f : 0.f);
		}
		json_t* cacheJ = json_object_get(rootJ, "cache");
		if (cacheJ)
			cacheEnabled = json_boolean_value(cacheJ);
		json_t* svgPathJ = json_object_get(rootJ, "svgPath");
		if (svgPathJ && json_is_string(svgPathJ))
			svgPath = json_string_value(svgPathJ);

		// The knobs must show what was loaded; sync() then folds in the CV.
		params[SIZE_PARAM].setValue((float) size);
		params[SPACING_PARAM].setValue((float) spacing);
		params[BG_PARAM].setValue((float) bgId);
		params[FG_PARAM].setValue((float) fgId);
		// v2 knobs win over the legacy effective-value keys.
		json_t* kBg = json_object_get(rootJ, "knobBg");
		if (kBg)
			params[BG_PARAM].setValue((float) json_integer_value(kBg));
		json_t* kFg = json_object_get(rootJ, "knobFg");
		if (kFg)
			params[FG_PARAM].setValue((float) json_integer_value(kFg));
		json_t* kSize = json_object_get(rootJ, "knobSize");
		if (kSize)
			params[SIZE_PARAM].setValue((float) json_number_value(kSize));
		json_t* kSpacing = json_object_get(rootJ, "knobSpacing");
		if (kSpacing)
			params[SPACING_PARAM].setValue((float) json_number_value(kSpacing));
		sync();
	}
};


/* --------------------------------------------------------------- patterns */

/** Polka dots and hearts share a staggered lattice. */
static void drawStaggered(NVGcontext* vg, int kind, float x, float y, float w, float h,
		float s, float glyph, NVGcolor col) {
	nvgBeginPath(vg);
	float py0 = std::floor(y / s) * s;
	float px0 = std::floor(x / s) * s;
	for (float py = py0; py < y + h + s; py += s) {
		// Parity from the absolute row index, so the stagger does not flip
		// when the clip box moves while scrolling.
		int rowIndex = (int) std::lround(py / s);
		float shift = (rowIndex & 1) ? s * 0.5f : 0.f;
		for (float px = px0 - shift; px < x + w + s; px += s) {
			float cx = px + s * 0.5f;
			float cy = py + s * 0.5f;
			if (kind == PATTERN_POLKA)
				circleSubpath(vg, cx, cy, glyph);
			else
				heartSubpath(vg, cx, cy, glyph * 2.f);
		}
	}
	nvgFillColor(vg, col);
	nvgFill(vg);
}

/** The starfield repeats every STARS_PERIOD cells, so it can be cached as one tile. */
static const int STARS_PERIOD = 16;

static int positiveMod(int a, int n) {
	int r = a % n;
	return r < 0 ? r + n : r;
}

/** Starfield: one jittered star per cell, a few of them with a sparkle cross. */
static void drawStars(NVGcontext* vg, float x, float y, float w, float h,
		float s, float size, NVGcolor col) {
	// Two cells of margin: a sparkle arm reaches up to 1.44 cells past its star.
	int i0 = (int) std::floor(x / s) - 2;
	int i1 = (int) std::floor((x + w) / s) + 2;
	int j0 = (int) std::floor(y / s) - 2;
	int j1 = (int) std::floor((y + h) / s) + 2;

	nvgBeginPath(vg);
	for (int j = j0; j <= j1; j++) {
		for (int i = i0; i <= i1; i++) {
			int pi = positiveMod(i, STARS_PERIOD);
			int pj = positiveMod(j, STARS_PERIOD);
			float hx = hash01(pi, pj, 11);
			float hy = hash01(pi, pj, 23);
			float hs = hash01(pi, pj, 37);
			if (hs < 0.12f)
				continue; // empty cell, keeps the sky irregular

			float cx = (i + 0.15f + 0.7f * hx) * s;
			float cy = (j + 0.15f + 0.7f * hy) * s;
			// Mostly small stars, a few big ones.
			float r = size * (0.18f + 1.1f * hs * hs * hs);
			r = std::min(r, s * 0.45f);
			circleSubpath(vg, cx, cy, std::max(r, 0.4f));

			if (r > size * 0.75f) {
				// Four-point sparkle.
				float arm = r * 3.2f;
				float t = std::max(0.6f, r * 0.22f);
				nvgRect(vg, cx - arm, cy - t * 0.5f, arm * 2.f, t);
				nvgRect(vg, cx - t * 0.5f, cy - arm, t, arm * 2.f);
			}
		}
	}
	nvgFillColor(vg, col);
	nvgFill(vg);
}

/* ------------------------------------------------ custom user SVG symbol */

/* ------------------------------------------------------------ file access --
 * Paths are UTF-8 everywhere in Rack. On Windows the narrow stat() and fopen()
 * read them in the ANSI code page, so a user folder with diacritics (also the
 * plugin's own folder under such a user) would fail to load. Files are read
 * through Rack's system::readFile and decoded from memory instead.
 */

/** Largest file Backdrop reads (a symbol SVG or a pattern image). */
static const int64_t FILE_MAX_BYTES = 64 << 20;

/** Size and modification time of a file; false when it does not exist. */
static bool fileStat(const std::string& path, int64_t* size, int64_t* mtime) {
#if defined _WIN32
	struct _stat64 st;
	if (_wstat64(string::UTF8toUTF16(path).c_str(), &st) != 0)
		return false;
#else
	struct stat st;
	if (stat(path.c_str(), &st) != 0)
		return false;
#endif
	if (size)
		*size = (int64_t) st.st_size;
	if (mtime)
		*mtime = (int64_t) st.st_mtime;
	return true;
}

/** The whole file, or an empty buffer when it is missing, unreadable or too big. */
static std::vector<uint8_t> readSmallFile(const std::string& path) {
	int64_t size = 0;
	if (!fileStat(path, &size, NULL) || size <= 0 || size > FILE_MAX_BYTES)
		return std::vector<uint8_t>();
	try {
		return system::readFile(path);
	}
	catch (std::exception& e) {
		return std::vector<uint8_t>();
	}
}

/** Parsed user symbol, cached per path and re-parsed when the file changes. */
struct CustomSymbol {
	NSVGimage* image = NULL;
	float bounds[4] = {0.f, 0.f, 0.f, 0.f};   // minX, minY, maxX, maxY
	int64_t mtime = 0;
	int shapes = 0;
	int paths = 0;
	/** True once the current file version was parsed (successfully or not). */
	bool parsed = false;
	/** True when the parse produced drawable artwork. A failure is cached as well,
	so a broken file is not re-parsed on every frame. */
	bool valid = false;
	/** When the file was last stat()ed: at most once a second, not every frame. */
	double checkedAt = -1.0;
	/** Bumped on every (re)load, so caches built from the symbol know to rebuild. */
	int generation = 0;

	/**
	 * The symbol is rasterised once with nanosvg's own rasteriser and drawn as a
	 * tinted texture. Filling the parsed paths directly in nanoVG loses negative
	 * space (holes, the gap between a ring and its contents), because nanoVG
	 * fills with the nonzero rule and knows nothing about the SVG's fill rule.
	 * The rasteriser implements the authored result exactly.
	 */
	int texW = 0;
	int texH = 0;
	std::vector<unsigned char> texData;   // white + alpha
	int texHandle = -1;
	/** Generation the texture was uploaded for. */
	int texGeneration = -1;
	NVGcontext* texCtx = NULL;
};

/** Long edge of the symbol texture in px. */
static const int SYMBOL_TEX_PX = 1024;
/** Seconds between checks of a symbol file for changes. */
static const double SYMBOL_CHECK_INTERVAL = 1.0;

static std::map<std::string, CustomSymbol> customSymbols;

static void resetCustomSymbol(CustomSymbol& cs) {
	if (cs.image) {
		nsvgDelete(cs.image);
		cs.image = NULL;
	}
	cs.valid = false;
	cs.shapes = 0;
	cs.paths = 0;
	cs.texW = cs.texH = 0;
	cs.texData.clear();
	cs.texData.shrink_to_fit();
}

static CustomSymbol* loadCustomSymbol(const std::string& path) {
	if (path.empty())
		return NULL;

	CustomSymbol& cs = customSymbols[path];
	double now = system::getTime();
	if (cs.checkedAt >= 0.0 && now - cs.checkedAt < SYMBOL_CHECK_INTERVAL)
		return cs.valid ? &cs : NULL;
	cs.checkedAt = now;

	int64_t mtime = 0;
	if (!fileStat(path, NULL, &mtime)) {
		// Gone: drop it, and parse again if it comes back.
		if (cs.parsed) {
			resetCustomSymbol(cs);
			cs.parsed = false;
			cs.generation++;
		}
		return NULL;
	}

	if (cs.parsed && cs.mtime == mtime)
		return cs.valid ? &cs : NULL;

	resetCustomSymbol(cs);
	cs.parsed = true;
	cs.mtime = mtime;
	cs.generation++;

	// nsvgParse wants a writable, NUL-terminated buffer.
	std::vector<uint8_t> svg = readSmallFile(path);
	if (!svg.empty()) {
		svg.push_back('\0');
		cs.image = nsvgParse((char*) svg.data(), "px", 96.f);
	}
	if (!cs.image) {
		WARN("Squeegee symbol %s could not be parsed", path.c_str());
		return NULL;
	}

	// Tight bounds of the artwork, so symbols with padding still fill their glyph box.
	float minX = 1e30f, minY = 1e30f, maxX = -1e30f, maxY = -1e30f;
	for (NSVGshape* shape = cs.image->shapes; shape; shape = shape->next) {
		cs.shapes++;
		for (NSVGpath* path2 = shape->paths; path2; path2 = path2->next) {
			cs.paths++;
			for (int i = 0; i < path2->npts; i++) {
				minX = std::min(minX, path2->pts[i * 2]);
				minY = std::min(minY, path2->pts[i * 2 + 1]);
				maxX = std::max(maxX, path2->pts[i * 2]);
				maxY = std::max(maxY, path2->pts[i * 2 + 1]);
			}
		}
	}
	if (!(maxX > minX) || !(maxY > minY)) {
		WARN("Squeegee symbol %s has no drawable area", path.c_str());
		return NULL;
	}
	cs.bounds[0] = minX;
	cs.bounds[1] = minY;
	cs.bounds[2] = maxX;
	cs.bounds[3] = maxY;
	cs.valid = true;

	if (cs.shapes == 1 && cs.paths == 1)
		return &cs;   // simple artwork is filled as paths, no texture needed

	// Rasterise once, with nanosvg's own rasteriser: it is the only renderer here
	// that honours the SVG's fill rules, so holes and negative space survive.
	// Drawing the parsed paths in nanoVG instead fills every contour (nonzero),
	// which turns a ring into a disc and swallows inner shapes.
	{
		float rw = maxX - minX;
		float rh = maxY - minY;
		float rscale = (float) SYMBOL_TEX_PX / std::max(rw, rh);
		// Square canvas, artwork fitted and centred: the tile is then drawn exactly
		// like the shipped PNG patterns, one texture repeat per lattice cell.
		cs.texW = cs.texH = SYMBOL_TEX_PX;
		cs.texData.assign((size_t) cs.texW * cs.texH * 4, 0);
		NSVGrasterizer* rast = nsvgCreateRasterizer();
		if (rast) {
			float tx = (SYMBOL_TEX_PX - rw * rscale) * 0.5f - minX * rscale;
			float ty = (SYMBOL_TEX_PX - rh * rscale) * 0.5f - minY * rscale;
			nsvgRasterize(rast, cs.image, tx, ty, rscale,
				cs.texData.data(), cs.texW, cs.texH, cs.texW * 4);
			nsvgDeleteRasterizer(rast);
		}
		// Keep the coverage, drop the colour: the module tints the symbol.
		for (size_t i = 0; i + 3 < cs.texData.size(); i += 4) {
			unsigned char alpha = cs.texData[i + 3];
			cs.texData[i] = cs.texData[i + 1] = cs.texData[i + 2] = 255;
			cs.texData[i + 3] = alpha;
		}
	}

	INFO("Squeegee symbol %s: %d shapes, %d paths, %.1f x %.1f units",
		path.c_str(), cs.shapes, cs.paths, maxX - minX, maxY - minY);
	return &cs;
}

/** Texture of a rasterised symbol, uploaded once per symbol version.

All Rack NanoVG contexts (the window's and the framebuffer one) share their
textures, so the texture is always created in the window context and used from
either; keying it on the drawing context re-uploaded 4 MB on every switch. */
static int customSymbolTexture(CustomSymbol* cs) {
	NVGcontext* vg = APP->window->vg;
	if (cs->texW <= 0 || cs->texData.empty())
		return -1;
	// A failed upload (handle 0) is remembered too, until the file changes.
	if (cs->texCtx == vg && cs->texGeneration == cs->generation)
		return cs->texHandle;
	if (cs->texHandle > 0 && cs->texCtx == vg)
		nvgDeleteImage(vg, cs->texHandle);
	cs->texHandle = nvgCreateImageRGBA(vg, cs->texW, cs->texH,
		NVG_IMAGE_REPEATX | NVG_IMAGE_REPEATY | NVG_IMAGE_GENERATE_MIPMAPS, cs->texData.data());
	cs->texCtx = vg;
	cs->texGeneration = cs->generation;
	return cs->texHandle;
}

/** A loaded pattern texture, cached so the draw path does no lookups. */
struct TileImage {
	int handle = -1;
	NVGcontext* ctx = NULL;
	float aspect = 1.f;
};

static std::map<std::string, TileImage> tileImages;

/** Largest image side accepted for a pattern or a user symbol, in px. */
static const int IMAGE_MAX_PX = 8192;

/**
	Loads an image with mipmaps. Rack's own loadImage() has none, and the 1024 px
	pattern art drawn at a few dozen px then aliased and shimmered while scrolling.

	The pixels are premultiplied before upload. The pattern PNGs are white on
	transparent *black*: filtered or mipmapped straight, the black bleeds into
	every edge and draws a dark rim around the tinted shapes. Premultiplied, a
	transparent pixel weighs nothing whatever its colour.

	Created in the window context, which shares textures with the framebuffer
	context, so one handle serves both. A failed load is cached too.
	*/
static const TileImage* cacheImage(const std::string& path) {
	NVGcontext* vg = APP->window->vg;
	auto it = tileImages.find(path);
	if (it != tileImages.end() && it->second.ctx == vg)
		return it->second.handle > 0 ? &it->second : NULL;

	TileImage& t = tileImages[path];
	t.ctx = vg;
	t.handle = -1;

	std::vector<uint8_t> file = readSmallFile(path);
	int w = 0, h = 0, comp = 0;
	if (file.empty() || !stbi_info_from_memory(file.data(), (int) file.size(), &w, &h, &comp)) {
		WARN("Squeegee could not read image %s", path.c_str());
		return NULL;
	}
	if (w <= 0 || h <= 0 || w > IMAGE_MAX_PX || h > IMAGE_MAX_PX) {
		WARN("Squeegee image %s is %d x %d px, over the %d px limit", path.c_str(), w, h, IMAGE_MAX_PX);
		return NULL;
	}
	unsigned char* px = stbi_load_from_memory(file.data(), (int) file.size(), &w, &h, &comp, 4);
	if (!px) {
		WARN("Squeegee could not decode image %s", path.c_str());
		return NULL;
	}
	size_t n = (size_t) w * (size_t) h;
	for (size_t i = 0; i < n; i++) {
		unsigned char* p = px + i * 4;
		unsigned int a = p[3];
		p[0] = (unsigned char) ((p[0] * a + 127) / 255);
		p[1] = (unsigned char) ((p[1] * a + 127) / 255);
		p[2] = (unsigned char) ((p[2] * a + 127) / 255);
	}
	t.handle = nvgCreateImageRGBA(vg, w, h,
		NVG_IMAGE_REPEATX | NVG_IMAGE_REPEATY | NVG_IMAGE_GENERATE_MIPMAPS | NVG_IMAGE_PREMULTIPLIED, px);
	stbi_image_free(px);
	if (t.handle <= 0) {
		t.handle = -1;
		return NULL;
	}
	t.aspect = (float) h / (float) w;
	return &t;
}

/**
	Visits every cell of a lattice (odd rows shifted half a cell when staggered)
	whose glyph, `gw` x `gh` centred in the cell, can reach into the rect. A glyph
	bigger than its cell overlaps several neighbours, so the margin grows with it:
	one fixed cell of margin left glyphs missing along the edges, and a cached
	tile would have shown seams.
	*/
template <typename F>
static void forEachCell(float x, float y, float w, float h, float cellW, float cellH,
		float gw, float gh, bool stagger, F fn) {
	float overX = std::max(gw - cellW, 0.f) * 0.5f;
	float overY = std::max(gh - cellH, 0.f) * 0.5f;
	int r0 = (int) std::floor((y - overY) / cellH) - 1;
	int r1 = (int) std::floor((y + h + overY) / cellH) + 1;
	for (int r = r0; r <= r1; r++) {
		float py = (float) r * cellH;
		float shift = (stagger && (r & 1)) ? cellW * 0.5f : 0.f;
		int c0 = (int) std::floor((x - overX - shift) / cellW) - 1;
		int c1 = (int) std::floor((x + w + overX - shift) / cellW) + 1;
		for (int c = c0; c <= c1; c++)
			fn((float) c * cellW + shift, py);
	}
}

/**
	Per-cell variant, used when the glyph size and the lattice pitch differ. A
	texture can only repeat at its own size, so a glyph smaller than its cell
	needs one fill per cell — this is the expensive path, kept for Size control.
	*/
static void drawCells(NVGcontext* vg, int handle, float x, float y, float w, float h,
		float cellW, float cellH, float drawW, float drawH, bool stagger, NVGcolor col) {
	if (handle <= 0 || cellW <= 0.f || cellH <= 0.f)
		return;

	nvgSave(vg);
	nvgScissor(vg, x, y, w, h);
	nvgGlobalTint(vg, col);
	forEachCell(x, y, w, h, cellW, cellH, drawW, drawH, stagger, [&](float px, float py) {
		float dx = px + (cellW - drawW) * 0.5f;
		float dy = py + (cellH - drawH) * 0.5f;
		nvgBeginPath(vg);
		nvgRect(vg, dx, dy, drawW, drawH);
		nvgFillPaint(vg, nvgImagePattern(vg, dx, dy, drawW, drawH, 0.f, handle, 1.f));
		nvgFill(vg);
	});
	nvgGlobalTint(vg, nvgRGBf(1.f, 1.f, 1.f));
	nvgRestore(vg);
}

/** True for files the image loader handles, so SVG parsing is skipped. */
static bool isRasterFile(const std::string& path) {
	std::string p = string::lowercase(path);
	auto endsWith = [&](const char* ext) {
		size_t n = std::strlen(ext);
		return p.size() >= n && p.compare(p.size() - n, n, ext) == 0;
	};
	return endsWith(".png") || endsWith(".jpg") || endsWith(".jpeg");
}

static const TileImage* tileImage(const RasterPattern& def) {
	// asset::plugin() builds a fresh path string; do it once per pattern, not per frame.
	static std::map<const char*, std::string> paths;
	auto it = paths.find(def.path);
	if (it == paths.end())
		it = paths.emplace(def.path, asset::plugin(pluginInstance, def.path)).first;
	return cacheImage(it->second);
}

static void drawTiled(NVGcontext* vg, int handle, float x, float y, float w, float h,
	float cellW, float cellH, bool stagger, NVGcolor col);
static void drawCells(NVGcontext* vg, int handle, float x, float y, float w, float h,
	float cellW, float cellH, float drawW, float drawH, bool stagger, NVGcolor col);

/** True when the artwork is simple enough to fill as paths without losing holes. */
static bool symbolIsVectorable(const CustomSymbol* cs) {
	return cs && cs->shapes == 1 && cs->paths == 1;
}

/**
	Vector path for artwork with a single filled contour: sharp at any zoom, and
	there is no second contour that the nonzero rule could swallow.
	*/
static void drawSymbolVector(NVGcontext* vg, const CustomSymbol* cs,
		float x, float y, float w, float h, float s, float size, NVGcolor col) {
	float bw = cs->bounds[2] - cs->bounds[0];
	float bh = cs->bounds[3] - cs->bounds[1];
	float scale = std::max(size, 2.f) / std::max(bw, bh);
	float gw = bw * scale;
	float gh = bh * scale;
	float ox = cs->bounds[0];
	float oy = cs->bounds[1];

	nvgSave(vg);
	nvgScissor(vg, x, y, w, h);
	forEachCell(x, y, w, h, s, s, gw, gh, true, [&](float px, float py) {
		float gx = px + (s - gw) * 0.5f;
		float gy = py + (s - gh) * 0.5f;
		for (NSVGshape* shape = cs->image->shapes; shape; shape = shape->next) {
			if (!(shape->flags & NSVG_FLAGS_VISIBLE) || !shape->paths)
				continue;
			bool filled = shape->fill.type != NSVG_PAINT_NONE;
			bool stroked = shape->stroke.type != NSVG_PAINT_NONE && shape->strokeWidth > 0.f;
			if (!filled && !stroked)
				continue;

			nvgBeginPath(vg);
			for (NSVGpath* sp = shape->paths; sp; sp = sp->next) {
				const float* pts = sp->pts;
				nvgMoveTo(vg, gx + (pts[0] - ox) * scale, gy + (pts[1] - oy) * scale);
				for (int i = 1; i + 2 < sp->npts; i += 3) {
					const float* c = &pts[i * 2];
					nvgBezierTo(vg,
						gx + (c[0] - ox) * scale, gy + (c[1] - oy) * scale,
						gx + (c[2] - ox) * scale, gy + (c[3] - oy) * scale,
						gx + (c[4] - ox) * scale, gy + (c[5] - oy) * scale);
				}
				nvgClosePath(vg);
			}
			if (filled) {
				nvgFillColor(vg, col);
				nvgFill(vg);
			}
			if (stroked) {
				nvgStrokeColor(vg, col);
				nvgStrokeWidth(vg, std::max(shape->strokeWidth * scale, 0.5f));
				nvgStroke(vg);
			}
		}
	});
	nvgRestore(vg);
}

static void drawCustomSymbol(NVGcontext* vg, const std::string& path,
		float x, float y, float w, float h, float s, float size, NVGcolor col) {
	if (isRasterFile(path)) {
		// A bitmap already carries its own colours: draw it as it is, no tint,
		// only scaled by Size and pitched by Spacing like any other glyph.
		const TileImage* img = cacheImage(path);
		if (!img)
			return;
		float glyph = std::max(size, 2.f);
		drawCells(vg, img->handle, x, y, w, h, s, s, glyph, glyph * img->aspect,
			true, nvgRGBf(1.f, 1.f, 1.f));
		return;
	}

	CustomSymbol* cs = loadCustomSymbol(path);
	if (!cs)
		return;

	// Auto: one contour means paths can be filled directly (sharp at any zoom);
	// anything with inner contours must go through the rasteriser, because nanoVG
	// would fill the holes as well.
	if (symbolIsVectorable(cs)) {
		drawSymbolVector(vg, cs, x, y, w, h, s, size, col);
		return;
	}

	int handle = customSymbolTexture(cs);
	if (handle <= 0)
		return;

	float glyph = std::max(size, 2.f);
	drawCells(vg, handle, x, y, w, h, s, s, glyph, glyph, true, col);
}

static void drawTiled(NVGcontext* vg, int handle, float x, float y, float w, float h,
		float cellW, float cellH, bool stagger, NVGcolor col) {
	if (handle <= 0 || cellW <= 0.f || cellH <= 0.f)
		return;

	nvgSave(vg);
	nvgScissor(vg, x, y, w, h);
	nvgGlobalTint(vg, col);
	if (!stagger) {
		// No staggering: the whole area is one repeating fill.
		float dx = std::floor(x / cellW) * cellW;
		float dy = std::floor(y / cellH) * cellH;
		nvgBeginPath(vg);
		nvgRect(vg, x, y, w, h);
		nvgFillPaint(vg, nvgImagePattern(vg, dx, dy, cellW, cellH, 0.f, handle, 1.f));
		nvgFill(vg);
		nvgGlobalTint(vg, nvgRGBf(1.f, 1.f, 1.f));
		nvgRestore(vg);
		return;
	}

	float y0 = std::floor(y / cellH) * cellH;
	for (float py = y0 - cellH; py < y + h; py += cellH) {
		int row = (int) std::lround(py / cellH);
		float shift = (row & 1) ? cellW * 0.5f : 0.f;
		float dx = std::floor((x - shift) / cellW) * cellW + shift;
		nvgBeginPath(vg);
		nvgRect(vg, x, py, w, cellH);
		nvgFillPaint(vg, nvgImagePattern(vg, dx, py, cellW, cellH, 0.f, handle, 1.f));
		nvgFill(vg);
	}
	nvgGlobalTint(vg, nvgRGBf(1.f, 1.f, 1.f));
	nvgRestore(vg);
}

/** Draws a shipped PNG (white on transparent), tinted live. */
static void drawRasterPattern(NVGcontext* vg, const RasterPattern& def,
		float x, float y, float w, float h, float s, float size, NVGcolor col) {
	// Rack creates every loaded image with NVG_IMAGE_REPEATX|REPEATY, so a whole
	// row of cells (or the whole area) is a single fill with a repeating pattern.
	const TileImage* img = tileImage(def);
	if (!img)
		return;
	float ar = img->aspect;

	if (def.motif) {
		// A single glyph: `size` is its width in px (linear), `spacing` the pitch.
		float glyph = std::max(size, 2.f);
		drawCells(vg, img->handle, x, y, w, h, s, s, glyph, glyph, def.stagger, col);
		return;
	}

	// Seamless tile: one image per cell, aspect taken from the file itself. No
	// glyph/pitch split here, so the whole area is a single repeating fill.
	drawTiled(vg, img->handle, x, y, w, h, s, s * ar, false, col);
}

/** Fills `rect` with the background colour plus the chosen pattern. */
static void drawBackgroundArea(NVGcontext* vg, SqueegeeBackground* m,
		float x, float y, float w, float h,
		bool withBackground = true, bool overrideColour = false,
		NVGcolor colour = nvgRGBA(0, 0, 0, 0)) {
	if (w <= 0.f || h <= 0.f)
		return;

	nvgSave(vg);
	nvgScissor(vg, x, y, w, h);

	if (withBackground) {
		nvgBeginPath(vg);
		nvgRect(vg, x, y, w, h);
		nvgFillColor(vg, m->bgColor());
		nvgFill(vg);
	}

	float s = std::max(m->spacingF, 4.f);
	float size = std::max(m->sizeF, 0.5f);
	NVGcolor pc = overrideColour ? colour : m->patternColor();

	if (m->patternId == PATTERN_CUSTOM) {
		drawCustomSymbol(vg, m->svgPath, x, y, w, h, s, size, pc);
		nvgRestore(vg);
		return;
	}

	if (const RasterPattern* raster = rasterPattern(m->patternId)) {
		drawRasterPattern(vg, *raster, x, y, w, h, s, size, pc);
		nvgRestore(vg);
		return;
	}

	switch (m->patternId) {
		case PATTERN_POLKA: {
			float r = std::min(size * 0.9f + 1.f, s * 0.46f);
			drawStaggered(vg, m->patternId, x, y, w, h, s, r, pc);
			break;
		}
		case PATTERN_HEARTS: {
			// Glyphs need to start big enough to read, then grow with the size.
			float half = std::min(s * 0.46f, 2.f + size * 1.5f);
			drawStaggered(vg, m->patternId, x, y, w, h, s, half, pc);
			break;
		}
		case PATTERN_STARS:
			drawStars(vg, x, y, w, h, s, size, pc);
			break;
		case PATTERN_STRIPES: {
			float py0 = std::floor(y / s) * s;
			nvgBeginPath(vg);
			// Overshoot left and right, so no antialiased edge lands on a tile seam.
			for (float py = py0; py < y + h + size; py += s)
				nvgRect(vg, x - 2.f, py, w + 4.f, size);
			nvgFillColor(vg, pc);
			nvgFill(vg);
			break;
		}
		case PATTERN_GRID: {
			// Lines just outside the rect still reach in by half their width, so
			// run one line past each edge (a cached tile needs both halves).
			float px0 = std::floor(x / s) * s - s;
			float py0 = std::floor(y / s) * s - s;
			// Ends overshoot the rect too: an antialiased butt cap fades over a pixel,
			// which would show as a gap at every tile seam.
			float e = size + 2.f;
			nvgBeginPath(vg);
			for (float py = py0; py <= y + h + s; py += s) {
				nvgMoveTo(vg, x - e, py);
				nvgLineTo(vg, x + w + e, py);
			}
			for (float px = px0; px <= x + w + s; px += s) {
				nvgMoveTo(vg, px, y - e);
				nvgLineTo(vg, px, y + h + e);
			}
			nvgStrokeColor(vg, pc);
			nvgStrokeWidth(vg, size);
			nvgStroke(vg);
			break;
		}
		default:
			break;
	}

	nvgRestore(vg);
}


/* -------------------------------------------------------- rack painter --
 * A huge child of RackWidget inserted below the module container: drawn over
 * Rack's rail background, under every module, plug and cable.
 */

struct SqueegeeBackgroundWidget;

/** Calls fn(y0, y1) for every paintable band of [y, y + h]. */
template <typename F>
static void forEachBand(SqueegeeBackground* m, float y, float h, F fn) {
	float rowH = (float) RACK_GRID_HEIGHT;
	if (m->modeId == MODE_FULL_BLEED) {
		fn(y, y + h);
		return;
	}
	int r0 = (int) std::floor(y / rowH);
	int r1 = (int) std::floor((y + h) / rowH);
	for (int r = r0; r <= r1; r++) {
		float y0 = std::max(y, (float) r * rowH + RAIL_TOP);
		float y1 = std::min(y + h, (float) (r + 1) * rowH - RAIL_BOTTOM);
		if (y1 > y0)
			fn(y0, y1);
	}
}

/** Longest side of the cached pattern tile, in device pixels. A tile that would be
bigger means cells so large on screen that drawing them directly is cheap. */
static const int TILE_MAX_PX = 2048;

/**
	One period of the pattern in rack px: the rect that repeats it exactly, so
	caching it covers any area at a constant cost. False for patterns that gain
	nothing from a tile (solid, or a seamless image that is one fill anyway).
	*/
static bool patternPeriod(const SqueegeeBackground* m, float* pw, float* ph) {
	float s = std::max(m->spacingF, 4.f);
	switch (m->patternId) {
		case PATTERN_SOLID:
			return false;
		case PATTERN_POLKA:
		case PATTERN_HEARTS:
			// Odd rows are shifted half a cell: two rows repeat.
			*pw = s;
			*ph = 2.f * s;
			return true;
		case PATTERN_STRIPES:
		case PATTERN_GRID:
			*pw = s;
			*ph = s;
			return true;
		case PATTERN_STARS:
			*pw = *ph = s * (float) STARS_PERIOD;
			return true;
		case PATTERN_CUSTOM:
			if (m->svgPath.empty())
				return false;
			*pw = s;
			*ph = 2.f * s;
			return true;
		default: {
			const RasterPattern* r = rasterPattern(m->patternId);
			if (!r || !r->motif)
				return false;
			*pw = s;
			*ph = r->stagger ? 2.f * s : s;
			return true;
		}
	}
}

/** Everything a rendered tile depends on. Colour is not part of it: the tile is
white and tinted when drawn, so colour changes and colour CV cost nothing. */
struct TileKey {
	int patternId = -1;
	float spacing = 0.f;
	float size = 0.f;
	int symbolGeneration = 0;
	int tileW = 0;
	int tileH = 0;
	std::string svgPath;

	bool operator==(const TileKey& o) const {
		return patternId == o.patternId && spacing == o.spacing && size == o.size
			&& symbolGeneration == o.symbolGeneration && tileW == o.tileW && tileH == o.tileH
			&& svgPath == o.svgPath;
	}
};

/**
	A huge child of RackWidget inserted below the module container: drawn over
	Rack's rail background, under every module, plug and cable.

	The pattern is cached as a single repeating tile (one lattice period, at the
	current zoom) and the visible area is filled with it in one call per band.
	The cost no longer depends on zoom, spacing or window size, scrolling never
	re-renders anything, and the texture stays a few hundred pixels across. (The
	earlier cache held the whole visible area: hundreds of MB when zoomed out,
	and a full rebuild whenever scrolling stopped.)
	*/
struct RackBackgroundPainter : widget::Widget {
	SqueegeeBackground* module = nullptr;
	/** The module widget that owns us; it is told if the rack deletes us first. */
	SqueegeeBackgroundWidget* owner = nullptr;

	~RackBackgroundPainter() override;

	NVGLUframebuffer* tileFb = NULL;
	int fbW = 0;
	int fbH = 0;
	TileKey tileKey;
	/** tileKey was rendered into tileFb (false: never, or it failed for that key). */
	bool tileReady = false;
	/** tileKey was tried and failed: do not retry every frame. */
	bool tileFailed = false;
	int tileRenders = 0;

	void place() {
		app::RackWidget* rack = (APP->scene ? APP->scene->rack : NULL);
		if (!rack || !module || parent)
			return;
		// One layer only: Rack's rail SVG paints an opaque tile behind the metal,
		// so a painter placed under it would never be seen. Interior mode leaves
		// the rails alone by skipping those bands instead.
		rack->addChildBelow(this, rack->getModuleContainer());
	}

	/* Everything below draws in rack coordinates (draw() translates by the
	painter's own offset). The rail grid lives there, and the pattern lattice is
	anchored at the rack origin, next to the modules: anchored 50 000 px away at
	the painter's corner, any change of spacing swung the whole pattern sideways
	by hundreds of cells. */

	/** Background colour only, honouring the full-bleed / interior split. */
	void fillBackground(NVGcontext* vg, const math::Rect& r) {
		nvgBeginPath(vg);
		forEachBand(module, r.pos.y, r.size.y, [&](float y0, float y1) {
			nvgRect(vg, r.pos.x, y0, r.size.x, y1 - y0);
		});
		nvgFillColor(vg, module->bgColor());
		nvgFill(vg);
	}

	/** Uncached path: the pattern drawn shape by shape. */
	void drawAreas(NVGcontext* vg, const math::Rect& r) {
		forEachBand(module, r.pos.y, r.size.y, [&](float y0, float y1) {
			drawBackgroundArea(vg, module, r.pos.x, y0, r.size.x, y1 - y0, false);
		});
	}

	void deleteTile() {
		if (tileFb) {
			nvgluDeleteFramebuffer(tileFb);
			tileFb = NULL;
		}
		fbW = fbH = 0;
		tileReady = false;
		tileFailed = false;
	}

	void onContextDestroy(const ContextDestroyEvent& e) override {
		deleteTile();
		Widget::onContextDestroy(e);
	}

	/** Renders one period of the pattern into tileFb, white on transparent. */
	bool renderTile(float pw, float ph, int tw, int th) {
		// The period is stretched over the whole framebuffer, so a framebuffer a
		// little larger than needed still holds exactly one period. Keeping it
		// while it is within 30 % spares a reallocation on every frame while a
		// CV sweeps the spacing.
		auto fits = [](int have, int need) {
			return have >= need && have <= need + need * 3 / 10 + 1;
		};
		if (!tileFb || !fits(fbW, tw) || !fits(fbH, th)) {
			if (tileFb)
				nvgluDeleteFramebuffer(tileFb);
			int aw = std::min(tw + tw / 8 + 1, TILE_MAX_PX);
			int ah = std::min(th + th / 8 + 1, TILE_MAX_PX);
			tileFb = nvgluCreateFramebuffer(APP->window->vg, aw, ah,
				NVG_IMAGE_REPEATX | NVG_IMAGE_REPEATY);
			fbW = aw;
			fbH = ah;
			if (!tileFb) {
				fbW = fbH = 0;
				return false;
			}
		}
		tw = fbW;
		th = fbH;

		NVGcontext* fbVg = APP->window->fbVg;
		if (!fbVg)
			return false;

		// Rendered mid-frame, like Rack's own FramebufferWidget: put the GL
		// framebuffer and viewport back exactly as they were.
		GLint oldFbo = 0;
		GLint oldViewport[4] = {0, 0, 0, 0};
		glGetIntegerv(GL_FRAMEBUFFER_BINDING, &oldFbo);
		glGetIntegerv(GL_VIEWPORT, oldViewport);

		nvgluBindFramebuffer(tileFb);
		glViewport(0, 0, tw, th);
		glClearColor(0.f, 0.f, 0.f, 0.f);
		glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

		nvgBeginFrame(fbVg, (float) tw, (float) th, 1.f);
		nvgScale(fbVg, (float) tw / pw, (float) th / ph);
		drawBackgroundArea(fbVg, module, 0.f, 0.f, pw, ph, false, true, nvgRGBf(1.f, 1.f, 1.f));
		nvgEndFrame(fbVg);

		glBindFramebuffer(GL_FRAMEBUFFER, (GLuint) oldFbo);
		glViewport(oldViewport[0], oldViewport[1], oldViewport[2], oldViewport[3]);

		tileRenders++;
		return true;
	}

	/** Makes the tile current for the module's state at `ppu` device px per rack
	px. False when the pattern is not tiled, or the tile cannot be made. */
	bool ensureTile(float ppu, float* pw, float* ph) {
		if (!patternPeriod(module, pw, ph))
			return false;
		// Round the resolution up to a quarter octave, so a smooth zoom re-renders
		// a handful of times instead of on every frame.
		float q = std::exp2(std::ceil(std::log2(std::max(ppu, 0.01f)) * 4.f) / 4.f);
		int tw = (int) std::ceil(*pw * q);
		int th = (int) std::ceil(*ph * q);
		if (tw < 1 || th < 1 || tw > TILE_MAX_PX || th > TILE_MAX_PX)
			return false;

		TileKey key;
		key.patternId = module->patternId;
		key.spacing = module->spacingF;
		key.size = module->sizeF;
		key.tileW = tw;
		key.tileH = th;
		if (module->patternId == PATTERN_CUSTOM) {
			key.svgPath = module->svgPath;
			if (!isRasterFile(module->svgPath)) {
				CustomSymbol* cs = loadCustomSymbol(module->svgPath);
				key.symbolGeneration = cs ? cs->generation : -1;
			}
		}

		if (key == tileKey) {
			if (tileReady)
				return true;
			if (tileFailed)
				return false;
		}
		tileKey = key;
		tileReady = renderTile(*pw, *ph, tw, th);
		tileFailed = !tileReady;
		return tileReady;
	}

	void draw(const DrawArgs& args) override {
		if (!module || !module->isActive())
			return;

		const math::Rect& c = args.clipBox;
		if (c.size.x <= 0.f || c.size.y <= 0.f)
			return;

		double t0 = system::getTime();
		NVGcontext* vg = args.vg;

		// Work in rack coordinates from here on.
		math::Rect r(c.pos.plus(box.pos), c.size);
		nvgSave(vg);
		nvgTranslate(vg, -box.pos.x, -box.pos.y);

		// Background first, straight to the screen: a colour change is one fill.
		// A transparent background leaves Rack's own rack under the pattern.
		if (!module->bgTransparent)
			fillBackground(vg, r);

		bool cached = false;
		if (module->cacheEnabled && module->patternId != PATTERN_SOLID) {
			// Device pixels per local px, the same measure FramebufferWidget uses.
			float xform[6];
			nvgCurrentTransform(vg, xform);
			float ppu = std::hypot(xform[0], xform[1]) * APP->window->pixelRatio;
			float pw = 0.f, ph = 0.f;
			if (ensureTile(ppu, &pw, &ph)) {
				// The lattice is anchored at the rack origin; start the repeat on
				// a period boundary next to the view to keep the numbers small.
				float ox = std::floor(r.pos.x / pw) * pw;
				float oyp = std::floor(r.pos.y / ph) * ph;
				bool ownColours = module->patternId == PATTERN_CUSTOM && isRasterFile(module->svgPath);
				NVGcolor tint = ownColours ? nvgRGBf(1.f, 1.f, 1.f) : module->patternColor();

				nvgSave(vg);
				nvgGlobalTint(vg, tint);
				nvgBeginPath(vg);
				forEachBand(module, r.pos.y, r.size.y, [&](float y0, float y1) {
					nvgRect(vg, r.pos.x, y0, r.size.x, y1 - y0);
				});
				nvgFillPaint(vg, nvgImagePattern(vg, ox, oyp, pw, ph, 0.f, tileFb->image, 1.f));
				nvgFill(vg);
				nvgGlobalTint(vg, nvgRGBf(1.f, 1.f, 1.f));
				nvgRestore(vg);
				cached = true;
			}
		}

		if (!cached)
			drawAreas(vg, r);   // background already filled above
		nvgRestore(vg);

		float ms = (float) ((system::getTime() - t0) * 1000.0);
		module->paintMs = module->paintMs * 0.9f + ms * 0.1f;
		module->paintCached = cached;
		module->cacheRenders = tileRenders;
	}
};


/* ---------------------------------------------------------------- widget */

/** Rack's stock LED, minus its tooltip (which always appends " light"). */
struct PanelLed : componentlibrary::MediumSimpleLight<componentlibrary::WhiteLight> {
	void onHover(const HoverEvent& e) override {
		// Leave hovering to the button underneath.
	}
};

struct SqueegeeBackgroundWidget : ModuleWidget {
	RackBackgroundPainter* painter = nullptr;

	SqueegeeBackgroundWidget(SqueegeeBackground* module) {
		setModule(module);
		box.size = Vec(BG_DEFAULT_HP * RACK_GRID_WIDTH, RACK_GRID_HEIGHT);

		float cx = box.size.x * 0.5f;
		const float knobY = BG_KNOB_Y;
		const float stepY = BG_STEP_Y;
		const float jackDy = BG_JACK_DY;

		addParam(createParamCentered<RoundSmallBlackKnob>(Vec(cx, knobY + stepY * 0.f), module, SIZE_PARAM));
		addInput(createInputCentered<PJ301MPort>(Vec(cx, knobY + stepY * 0.f + jackDy), module, SIZE_INPUT));

		addParam(createParamCentered<RoundSmallBlackKnob>(Vec(cx, knobY + stepY * 1.f), module, SPACING_PARAM));
		addInput(createInputCentered<PJ301MPort>(Vec(cx, knobY + stepY * 1.f + jackDy), module, SPACING_INPUT));

		addParam(createParamCentered<RoundSmallBlackKnob>(Vec(cx, knobY + stepY * 2.f), module, BG_PARAM));
		addInput(createInputCentered<PJ301MPort>(Vec(cx, knobY + stepY * 2.f + jackDy), module, BG_INPUT));

		addParam(createParamCentered<RoundSmallBlackKnob>(Vec(cx, knobY + stepY * 3.f), module, FG_PARAM));
		addInput(createInputCentered<PJ301MPort>(Vec(cx, knobY + stepY * 3.f + jackDy), module, FG_INPUT));

		// On/off: stock VCV latching button with a stock light on top of it.
		Vec buttonPos(cx, knobY + stepY * 3.f + jackDy + 56.f);
		addParam(createParamCentered<componentlibrary::VCVLatch>(buttonPos, module, ACTIVE_PARAM));
		addChild(createLightCentered<PanelLed>(buttonPos, module, ACTIVE_LIGHT));
	}

	~SqueegeeBackgroundWidget() override {
		detach();
	}

	/** True when this widget is really inside the rack (not the browser). */
	bool inRack() const {
		app::RackWidget* rack = (APP->scene ? APP->scene->rack : NULL);
		return rack && parent == rack->getModuleContainer();
	}

	void attach() {
		app::RackWidget* rack = (APP->scene ? APP->scene->rack : NULL);
		SqueegeeBackground* m = getModule<SqueegeeBackground>();
		if (!rack || !m || painter)
			return;

		painter = new RackBackgroundPainter;
		painter->module = m;
		painter->owner = this;
		// A huge box, so the clip box passed to draw() is the visible rack area.
		painter->box.pos = Vec(-BG_EXTENT * 0.5f, -BG_EXTENT * 0.5f);
		painter->box.size = Vec(BG_EXTENT, BG_EXTENT);
		painter->place();
	}

	void detach() {
		if (!painter)
			return;
		painter->owner = nullptr;
		if (painter->parent) {
			painter->parent->removeChild(painter);
			delete painter;
		}
		// If it had no parent any more, the rack already deleted it.
		painter = nullptr;
	}

	void step() override {
		bool shouldPaint = inRack();
		if (shouldPaint && !painter)
			attach();
		else if (!shouldPaint && painter)
			detach();
		// The mode can change from the menu or by loading a patch, and the painter
		// has to move between "under the rails" and "over the rails" to match.
		if (painter)
			painter->place();

		ModuleWidget::step();
	}

	void draw(const DrawArgs& args) override {
		SqueegeeBackground* m = getModule<SqueegeeBackground>();
		if (!m) {
			// Module browser preview: Rack builds the widget with a NULL module.
			static SqueegeeBackground* preview = new SqueegeeBackground;
			m = preview;
		}

		if (m) {
			// The panel is a 1:1 preview of what the module does to the rack. A
			// transparent panel shows the real thing: the painted rack behind it.
			if (!m->bgTransparent)
				drawBackgroundArea(args.vg, m, 0.f, 0.f, box.size.x, box.size.y);

			NVGcolor line = contrastColour(m->panelTone());
			line.a = 0.10f;
			nvgBeginPath(args.vg);
			nvgRect(args.vg, 0.5f, 0.5f, box.size.x - 1.f, box.size.y - 1.f);
			nvgStrokeColor(args.vg, line);
			nvgStrokeWidth(args.vg, 1.f);
			nvgStroke(args.vg);

			NVGcolor logo = contrastColour(m->panelTone());
			logo.a = 0.35f;
			// Same 16 px logo as Typo and Blank: it must not differ between modules.
			drawSqueegeeLogo(args.vg, box.size.x * 0.5f, 3.f + 8.f, 16.f, logo);

			// Tiny section labels, so four identical knobs are not a guessing game.
			{
				static const char* LABELS[4] = {"SIZE", "SPACING", "BG", "FG"};
				// Bold, and far enough above the knob that the two do not touch.
				static const std::string fontFile = asset::plugin(pluginInstance, "res/fonts/iAWriterDuoS-Bold.ttf");
				std::shared_ptr<Font> font = APP->window->loadFont(fontFile);
				if (!font)
					font = APP->window->loadFont(asset::system("res/fonts/DejaVuSans.ttf"));
				if (font) {
					NVGcolor txt = contrastColour(m->panelTone());
					txt.a = 0.45f;
					nvgFontFaceId(args.vg, font->handle);
					nvgFontSize(args.vg, 9.f);
					nvgTextLetterSpacing(args.vg, 0.3f);
					nvgTextAlign(args.vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
					nvgFillColor(args.vg, txt);
					for (int i = 0; i < 4; i++) {
						float ly = BG_KNOB_Y + BG_STEP_Y * (float) i - 18.f;
						nvgText(args.vg, box.size.x * 0.5f, ly, LABELS[i], NULL);
					}
					nvgText(args.vg, box.size.x * 0.5f,
						// 2 px lower than the knob labels: the button's visible cap is
						// smaller than its box, so an equal gap reads as a wider one.
						BG_KNOB_Y + BG_STEP_Y * 3.f + BG_JACK_DY + 56.f - 16.f, "ACTIVE", NULL);
					nvgTextLetterSpacing(args.vg, 0.f);
				}
			}

		}
		else {
			nvgBeginPath(args.vg);
			nvgRect(args.vg, 0.f, 0.f, box.size.x, box.size.y);
			nvgFillColor(args.vg, swatchColor(SWATCH_BLACK));
			nvgFill(args.vg);
		}

		ModuleWidget::draw(args);
	}

	/** Rack draws a soft shadow under every module (layer -1). Under a
	transparent panel it would darken the rack, so it is left out. */
	void drawLayer(const DrawArgs& args, int layer) override {
		SqueegeeBackground* m = getModule<SqueegeeBackground>();
		if (layer == -1 && m && m->bgTransparent)
			return;
		ModuleWidget::drawLayer(args, layer);
	}

	/** Runs a menu change as one undo step. */
	void change(const std::string& name, std::function<void()> f) {
		if (SqueegeeBackground* m = getModule<SqueegeeBackground>())
			undoable(m, name, f);
	}

	void appendContextMenu(ui::Menu* menu) override {
		SqueegeeBackground* m = getModule<SqueegeeBackground>();
		if (!m)
			return;

		// Off switch first, on its own, then everything else.
		menu->addChild(createCheckMenuItem("Active", "",
			[=]() { return m->params[ACTIVE_PARAM].getValue() > 0.5f; },
			[=]() { change("switch Backdrop", [=]() {
				m->params[ACTIVE_PARAM].setValue(m->isActive() ? 0.f : 1.f);
			}); }));

		menu->addChild(new ui::MenuSeparator);
		menu->addChild(createCheckMenuItem("Cache pattern tile", "",
			[=]() { return m->cacheEnabled; },
			[=]() { change("switch Backdrop tile cache", [=]() { m->cacheEnabled = !m->cacheEnabled; }); }));
		menu->addChild(createMenuLabel(string::f("Paint %.2f ms — %s, %d tile renders", m->paintMs,
			m->paintCached ? "tile" : "direct", m->cacheRenders)));

		menu->addChild(new ui::MenuSeparator);

		// Background colour. Picking one also switches transparency off.
		menu->addChild(createSubmenuItem("Background", m->bgTransparent ? "Transparent" : swatchName(m->bgId), [=](ui::Menu* menu) {
			for (int i = 0; i < NUM_SWATCHES; i++) {
				ui::ColorDotMenuItem* item = createCheckMenuItem<ui::ColorDotMenuItem>(swatchName(i), "",
					[=]() { return !m->bgTransparent && m->bgId == i; },
					[=]() { change("set Backdrop background", [=]() {
						m->params[BG_PARAM].setValue((float) i);
						m->bgTransparent = false;
						m->sync();
					}); }
				);
				item->color = swatchColor(i);
				menu->addChild(item);
			}
		}));
		menu->addChild(createCheckMenuItem("Transparent background", "", [=]() { return m->bgTransparent; },
			[=]() { change("switch Backdrop transparent background", [=]() { m->bgTransparent = !m->bgTransparent; }); }));

		// Pattern: listed by id, so a retired pattern simply leaves the list
		// without renumbering the ones saved in patches.
		menu->addChild(createSubmenuItem("Pattern", patternName(m->patternId), [=](ui::Menu* menu) {
			for (const PatternEntry& p : PATTERN_MENU) {
				int id = p.id;
				menu->addChild(createCheckMenuItem(p.name, "",
					[=]() { return m->patternId == id; },
					[=]() { change("set Backdrop pattern", [=]() { m->patternId = id; }); }
				));
			}
		}));

		// Pattern colour
		menu->addChild(createSubmenuItem("Pattern colour", swatchName(m->fgId), [=](ui::Menu* menu) {
			for (int i = 0; i < NUM_SWATCHES; i++) {
				ui::ColorDotMenuItem* item = createCheckMenuItem<ui::ColorDotMenuItem>(swatchName(i), "",
					[=]() { return m->fgId == i; },
					[=]() { change("set Backdrop pattern colour", [=]() { m->params[FG_PARAM].setValue((float) i); m->sync(); }); }
				);
				item->color = swatchColor(i);
				menu->addChild(item);
			}
		}));

		// Background and pattern colour swap places (the knobs swap, CV stays on
		// its jack). A pattern cannot be transparent, so a transparent background
		// stays transparent.
		menu->addChild(createMenuItem("Flip colours", "", [=]() {
			change("flip Backdrop colours", [=]() {
				float bg = m->params[BG_PARAM].getValue();
				m->params[BG_PARAM].setValue(m->params[FG_PARAM].getValue());
				m->params[FG_PARAM].setValue(bg);
				m->sync();
			});
		}));

		// Lattice spacing
		std::vector<std::string> spacingLabels;
		for (int i = 0; i < NUM_SPACINGS; i++)
			spacingLabels.push_back(string::f("%d px", SPACINGS[i]));
		menu->addChild(createIndexSubmenuItem(
			"Spacing",
			spacingLabels,
			[=]() { return (size_t) SqueegeeBackground::spacingToIndex(m->spacing); },
			[=](size_t i) { change("set Backdrop spacing", [=]() { m->params[SPACING_PARAM].setValue((float) SPACINGS[i]); m->sync(); }); }
		));

		// Pattern size
		std::vector<std::string> sizeLabels;
		for (int i = 0; i < NUM_SIZES; i++)
			sizeLabels.push_back(string::f("%d px", SIZES[i]));
		menu->addChild(createIndexSubmenuItem(
			"Pattern size",
			sizeLabels,
			[=]() { return (size_t) SqueegeeBackground::sizeToIndex(m->size); },
			[=](size_t i) { change("set Backdrop pattern size", [=]() { m->params[SIZE_PARAM].setValue((float) SIZES[i]); m->sync(); }); }
		));

		// Mode
		menu->addChild(createIndexSubmenuItem(
			"Mode",
			{"Full bleed", "Interior (keep rails)"},
			[=]() { return (size_t) m->modeId; },
			[=](size_t i) { change("set Backdrop mode", [=]() { m->modeId = (int) i; }); }
		));

		// CV input range: how volts map onto each parameter's full range
		menu->addChild(new ui::MenuSeparator);
		menu->addChild(createIndexSubmenuItem(
			"CV input range",
			{"0V / +10V", "-5V / +5V", "0V / +5V", "0V / +1V", "-1V / +1V"},
			[=]() { return (size_t) m->cvRangeId; },
			[=](size_t i) { change("set Backdrop CV range", [=]() { m->cvRangeId = (int) i; m->sync(); }); }
		));

		menu->addChild(new ui::MenuSeparator);
		menu->addChild(createMenuItem("Reset to defaults", "Eggplant, Strawberry, Mushroom", [=]() {
			change("reset Backdrop", [=]() {
				m->patternId = PATTERN_MUSHROOM;
				m->modeId = MODE_FULL_BLEED;
				m->params[ACTIVE_PARAM].setValue(1.f);
				m->params[BG_PARAM].setValue((float) findSwatch(0x531b93));
				m->bgTransparent = false;
				m->params[FG_PARAM].setValue((float) findSwatch(0xff2f92));
				m->params[SIZE_PARAM].setValue(24.f);
				m->params[SPACING_PARAM].setValue(48.f);
				m->sync();
			});
		}));

		// Custom symbol (own section at the bottom)
		menu->addChild(new ui::MenuSeparator);
		menu->addChild(createMenuItem("Load symbol (SVG or PNG)...", m->svgPath.empty() ? "" : fileLabel(m->svgPath), [=]() {
			// No commas in the label: Rack's osdialog asserts if one appears there.
			osdialog_filters* filters = osdialog_filters_parse(
				"Images (.svg .png .jpg):svg,png,jpg,jpeg");
			char* picked = osdialog_file(OSDIALOG_OPEN, NULL, NULL, filters);
			osdialog_filters_free(filters);
			if (picked) {
				std::string path = picked;
				free(picked);
				change("load Backdrop symbol", [=]() {
					m->svgPath = path;
					m->patternId = PATTERN_CUSTOM;
					// A detailed symbol at the default 24 px reads as a blob; give it a
					// size where its interior is actually visible.
					if (m->params[SIZE_PARAM].getValue() < 48.f)
						m->params[SIZE_PARAM].setValue(96.f);
					m->sync();
				});
			}
		}));
		menu->addChild(createMenuItem("Clear symbol", m->svgPath.empty() ? "none" : "", [=]() {
			change("clear Backdrop symbol", [=]() {
				m->svgPath.clear();
				if (m->patternId == PATTERN_CUSTOM)
					m->patternId = PATTERN_SOLID;
			});
		}));
		if (!m->svgPath.empty()) {
			// What the loader actually made of the file, so a "nothing shows up"
			// report is one glance instead of a guess.
			if (isRasterFile(m->svgPath)) {
				menu->addChild(createMenuLabel(string::f("Symbol: bitmap, %.0f px, own colours",
					(float) m->size)));
			}
			else {
				CustomSymbol* cs = loadCustomSymbol(m->svgPath);
				if (cs)
					menu->addChild(createMenuLabel(string::f("Symbol: %d shapes, %d paths — %s, %.0f px",
						cs->shapes, cs->paths,
						symbolIsVectorable(cs) ? "vector" : "raster", (float) m->size)));
				else
					menu->addChild(createMenuLabel("Symbol: could not be parsed"));
			}
		}
	}
};


RackBackgroundPainter::~RackBackgroundPainter() {
	// If the rack outlives the module widget, the widget must forget us.
	if (owner)
		owner->painter = nullptr;
	deleteTile();
}


} // namespace squeegee


Model* modelSqueegeeBackground = createModel<squeegee::SqueegeeBackground, squeegee::SqueegeeBackgroundWidget>("Backdrop");
