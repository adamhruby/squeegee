#include "plugin.hpp"
#include "Swatches.hpp"
#include "Logo.hpp"

#include <sys/stat.h>
#include <map>
#include <osdialog.h>
#include <vector>
#include <window/Svg.hpp>
#include <app/ParamWidget.hpp>
#define NANOSVG_IMPLEMENTATION
#include <nanosvg.h>
#define NANOSVGRAST_IMPLEMENTATION
#include <nanosvgrast.h>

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
static const float BG_KNOB_Y = 46.f;
static const float BG_STEP_Y = 76.f;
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
	PATTERN_LIPS,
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

/** Adds a pair of lips (upper lip with a cupid's bow, fuller lower lip). */
static void lipsSubpath(NVGcontext* vg, float cx, float cy, float k) {
	nvgMoveTo(vg, cx - 0.50f * k, cy);
	nvgBezierTo(vg, cx - 0.42f * k, cy - 0.20f * k, cx - 0.26f * k, cy - 0.28f * k, cx - 0.14f * k, cy - 0.16f * k);
	nvgBezierTo(vg, cx - 0.06f * k, cy - 0.08f * k, cx + 0.06f * k, cy - 0.08f * k, cx + 0.14f * k, cy - 0.16f * k);
	nvgBezierTo(vg, cx + 0.26f * k, cy - 0.28f * k, cx + 0.42f * k, cy - 0.20f * k, cx + 0.50f * k, cy);
	nvgBezierTo(vg, cx + 0.44f * k, cy + 0.20f * k, cx + 0.26f * k, cy + 0.32f * k, cx, cy + 0.32f * k);
	nvgBezierTo(vg, cx - 0.26f * k, cy + 0.32f * k, cx - 0.44f * k, cy + 0.20f * k, cx - 0.50f * k, cy);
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
	/** Pattern size in px: dot radius scale, glyph size, line width… */
	int size = 24;
	int modeId = MODE_FULL_BLEED;
	/** Index into CV_RANGES: how incoming volts are scaled onto a parameter's range. */
	int cvRangeId = 0;
	bool active = true;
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
		configButton(ACTIVE_PARAM, "On / off");
		configLight(ACTIVE_LIGHT, "On");

		configInput(SIZE_INPUT, "Size CV");
		configInput(SPACING_INPUT, "Pattern spacing CV");
		configInput(BG_INPUT, "Background colour CV");
		configInput(FG_INPUT, "Pattern colour CV");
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
		int baseSize = clampInt((int) std::lround(params[SIZE_PARAM].getValue()), SIZE_LO, SIZE_HI);
		int baseSpacing = clampInt((int) std::lround(params[SPACING_PARAM].getValue()), SPACING_LO, SPACING_HI);
		int baseBg = clampInt((int) std::lround(params[BG_PARAM].getValue()), 0, NUM_SWATCHES - 1);
		int baseFg = clampInt((int) std::lround(params[FG_PARAM].getValue()), 0, NUM_SWATCHES - 1);

		// The chosen input range says how many volts equal one full parameter sweep:
		// 0/+10 V -> 10 V, 0/+1 V -> 1 V (ten times more sensitive), -1/+1 V -> 2 V bipolar.
		float span = cvSpan();
		float cvSize = inputs[SIZE_INPUT].getVoltage() / span;
		float cvSpacing = inputs[SPACING_INPUT].getVoltage() / span;
		float cvBg = inputs[BG_INPUT].getVoltage() / span;
		float cvFg = inputs[FG_INPUT].getVoltage() / span;

		size = clampInt(baseSize + (int) std::lround(cvSize * (float) (SIZE_HI - SIZE_LO)), SIZE_LO, SIZE_HI);
		spacing = clampInt(baseSpacing + (int) std::lround(cvSpacing * (float) (SPACING_HI - SPACING_LO)),
			SPACING_LO, SPACING_HI);
		bgId = clampInt(baseBg + (int) std::lround(cvBg * (float) (NUM_SWATCHES - 1)), 0, NUM_SWATCHES - 1);
		fgId = clampInt(baseFg + (int) std::lround(cvFg * (float) (NUM_SWATCHES - 1)), 0, NUM_SWATCHES - 1);
	}

	void process(const ProcessArgs& args) override {
		sync();
		lights[ACTIVE_LIGHT].setBrightness(active ? 1.f : 0.f);
	}

	NVGcolor bgColor() const {
		return swatchColor(bgId);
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
		json_object_set_new(rootJ, "knobSize", json_integer((int) std::lround(params[SIZE_PARAM].getValue())));
		json_object_set_new(rootJ, "knobSpacing",
			json_integer((int) std::lround(params[SPACING_PARAM].getValue())));
		json_object_set_new(rootJ, "bgHex", json_string(hexString(bgId).c_str()));
		json_object_set_new(rootJ, "patternHex", json_string(hexString(fgId).c_str()));
		json_object_set_new(rootJ, "pattern", json_integer(patternId));
		json_object_set_new(rootJ, "spacing", json_integer(spacing));
		json_object_set_new(rootJ, "size", json_integer(size));
		json_object_set_new(rootJ, "mode", json_integer(modeId));
		json_object_set_new(rootJ, "cvRange", json_integer(cvRangeId));
		json_object_set_new(rootJ, "cache", json_boolean(cacheEnabled));
		json_object_set_new(rootJ, "active", json_boolean(active));
		json_object_set_new(rootJ, "svgPath", json_string(svgPath.c_str()));
		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		json_t* bgHexJ = json_object_get(rootJ, "bgHex");
		if (bgHexJ)
			bgId = findSwatch(parseHex(json_string_value(bgHexJ)));
		json_t* fgHexJ = json_object_get(rootJ, "patternHex");
		if (fgHexJ)
			fgId = findSwatch(parseHex(json_string_value(fgHexJ)));

		json_t* patternJ = json_object_get(rootJ, "pattern");
		if (patternJ)
			patternId = clampInt((int) json_integer_value(patternJ), 0, 21);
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
		if (activeJ)
			active = json_boolean_value(activeJ);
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
			params[SIZE_PARAM].setValue((float) json_integer_value(kSize));
		json_t* kSpacing = json_object_get(rootJ, "knobSpacing");
		if (kSpacing)
			params[SPACING_PARAM].setValue((float) json_integer_value(kSpacing));
		sync();
	}
};


/* --------------------------------------------------------------- patterns */

/** Polka dots, hearts and lips share a staggered lattice. */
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
			else if (kind == PATTERN_HEARTS)
				heartSubpath(vg, cx, cy, glyph * 2.f);
			else
				lipsSubpath(vg, cx, cy, glyph * 2.f);
		}
	}
	nvgFillColor(vg, col);
	nvgFill(vg);
}

/** Starfield: one jittered star per cell, a few of them with a sparkle cross. */
static void drawStars(NVGcontext* vg, float x, float y, float w, float h,
		float s, float size, NVGcolor col) {
	int i0 = (int) std::floor(x / s) - 1;
	int i1 = (int) std::floor((x + w) / s) + 1;
	int j0 = (int) std::floor(y / s) - 1;
	int j1 = (int) std::floor((y + h) / s) + 1;

	nvgBeginPath(vg);
	for (int j = j0; j <= j1; j++) {
		for (int i = i0; i <= i1; i++) {
			float hx = hash01(i, j, 11);
			float hy = hash01(i, j, 23);
			float hs = hash01(i, j, 37);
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

/** Parsed user symbol, cached per path and re-parsed when the file changes. */
struct CustomSymbol {
	NSVGimage* image = NULL;
	float bounds[4] = {0.f, 0.f, 0.f, 0.f};   // minX, minY, maxX, maxY
	time_t mtime = 0;
	int shapes = 0;
	int paths = 0;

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
	NVGcontext* texCtx = NULL;
};

/** Long edge of the symbol texture in px. */
static const int SYMBOL_TEX_PX = 1024;

static std::map<std::string, CustomSymbol> customSymbols;

static CustomSymbol* loadCustomSymbol(const std::string& path) {
	if (path.empty())
		return NULL;
	struct stat st;
	if (stat(path.c_str(), &st) != 0)
		return NULL;

	CustomSymbol& cs = customSymbols[path];
	if (cs.image && cs.mtime == st.st_mtime)
		return &cs;

	if (cs.image) {
		nsvgDelete(cs.image);
		cs.image = NULL;
	}
	cs.image = nsvgParseFromFile(path.c_str(), "px", 96.f);
	cs.mtime = st.st_mtime;
	if (!cs.image)
		return NULL;

	// Tight bounds of the artwork, so symbols with padding still fill their glyph box.
	float minX = 1e30f, minY = 1e30f, maxX = -1e30f, maxY = -1e30f;
	cs.shapes = 0;
	cs.paths = 0;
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
	if (!(maxX > minX) || !(maxY > minY))
		return NULL;
	cs.bounds[0] = minX;
	cs.bounds[1] = minY;
	cs.bounds[2] = maxX;
	cs.bounds[3] = maxY;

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
		if (cs.texHandle >= 0 && cs.texCtx) {
			nvgDeleteImage(cs.texCtx, cs.texHandle);
			cs.texHandle = -1;
		}
		cs.texCtx = NULL;
	}

	INFO("Squeegee symbol %s: %d shapes, %d paths, %.1f x %.1f units",
		path.c_str(), cs.shapes, cs.paths, maxX - minX, maxY - minY);
	return &cs;
}

/** A loaded pattern texture, cached so the draw path does no lookups. */
struct TileImage {
	int handle = -1;
	NVGcontext* ctx = NULL;
	float aspect = 1.f;
};

static std::map<std::string, TileImage> tileImages;

static const TileImage* cacheImage(NVGcontext* vg, const std::string& path) {
	auto it = tileImages.find(path);
	if (it != tileImages.end() && it->second.ctx == vg && it->second.handle > 0)
		return &it->second;

	std::shared_ptr<Image> image = APP->window->loadImage(path);
	if (!image || image->handle <= 0)
		return NULL;

	TileImage& t = tileImages[path];
	t.handle = image->handle;
	t.ctx = vg;
	int iw = 1, ih = 1;
	nvgImageSize(vg, t.handle, &iw, &ih);
	t.aspect = (iw > 0 && ih > 0) ? (float) ih / (float) iw : 1.f;
	return &t;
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
	float y0 = std::floor(y / cellH) * cellH;
	for (float py = y0 - cellH; py < y + h; py += cellH) {
		int row = (int) std::lround(py / cellH);
		float shift = (stagger && (row & 1)) ? cellW * 0.5f : 0.f;
		float pxStart = std::floor((x - shift) / cellW) * cellW + shift - cellW;
		for (float px = pxStart; px < x + w; px += cellW) {
			float dx = px + (cellW - drawW) * 0.5f;
			float dy = py + (cellH - drawH) * 0.5f;
			nvgBeginPath(vg);
			nvgRect(vg, dx, dy, drawW, drawH);
			nvgFillPaint(vg, nvgImagePattern(vg, dx, dy, drawW, drawH, 0.f, handle, 1.f));
			nvgFill(vg);
		}
	}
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

static const TileImage* tileImage(NVGcontext* vg, const char* path) {
	return cacheImage(vg, asset::plugin(pluginInstance, path));
}

static void drawTiled(NVGcontext* vg, int handle, float x, float y, float w, float h,
	float cellW, float cellH, bool stagger, NVGcolor col);
static void drawCells(NVGcontext* vg, int handle, float x, float y, float w, float h,
	float cellW, float cellH, float drawW, float drawH, bool stagger, NVGcolor col);

/** Draws the user's SVG as a staggered lattice of glyphs, `size` px across. */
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
	float y0 = std::floor(y / s) * s;
	for (float py = y0 - s; py < y + h; py += s) {
		int row = (int) std::lround(py / s);
		float shift = (row & 1) ? s * 0.5f : 0.f;
		float pxStart = std::floor((x - shift) / s) * s + shift - s;
		for (float px = pxStart; px < x + w; px += s) {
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
		}
	}
	nvgRestore(vg);
}

static void drawCustomSymbol(NVGcontext* vg, const std::string& path,
		float x, float y, float w, float h, float s, float size, NVGcolor col) {
	if (isRasterFile(path)) {
		// A bitmap already carries its own colours: draw it as it is, no tint,
		// only scaled by Size and pitched by Spacing like any other glyph.
		const TileImage* img = cacheImage(vg, path);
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

	if (cs->texW <= 0 || cs->texData.empty())
		return;

	if (cs->texHandle < 0 || cs->texCtx != vg) {
		if (cs->texHandle >= 0 && cs->texCtx)
			nvgDeleteImage(cs->texCtx, cs->texHandle);
		cs->texHandle = nvgCreateImageRGBA(vg, cs->texW, cs->texH,
			NVG_IMAGE_REPEATX | NVG_IMAGE_REPEATY, cs->texData.data());
		cs->texCtx = vg;
	}

	float glyph = std::max(size, 2.f);
	drawCells(vg, cs->texHandle, x, y, w, h, s, s, glyph, glyph, true, col);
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
	const TileImage* img = tileImage(vg, def.path);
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

	float s = std::max((float) m->spacing, 4.f);
	float size = std::max((float) m->size, 0.5f);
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
		case PATTERN_HEARTS:
		case PATTERN_LIPS: {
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
			for (float py = py0; py < y + h + size; py += s)
				nvgRect(vg, x, py, w, size);
			nvgFillColor(vg, pc);
			nvgFill(vg);
			break;
		}
		case PATTERN_GRID: {
			float px0 = std::floor(x / s) * s;
			float py0 = std::floor(y / s) * s;
			nvgBeginPath(vg);
			for (float py = py0; py < y + h; py += s) {
				nvgMoveTo(vg, x, py);
				nvgLineTo(vg, x + w, py);
			}
			for (float px = px0; px < x + w; px += s) {
				nvgMoveTo(vg, px, y);
				nvgLineTo(vg, px, y + h);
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

/**
	Paints the pattern over the paintable bands of a rect. Shared by the direct
	path and the cache so the two can never drift apart (the cache used to paint
	the pattern across Rack's rails while the direct path skipped them).
	*/
static void paintPatternAreas(NVGcontext* vg, SqueegeeBackground* m,
		float x, float y, float w, float h, bool withBackground) {
	forEachBand(m, y, h, [&](float y0, float y1) {
		drawBackgroundArea(vg, m, x, y0, w, y1 - y0, withBackground);
	});
}

/** Pattern-only layer, rendered into the cache in white; tinted at blit time. */
struct PatternLayer : widget::Widget {
	SqueegeeBackground* module = nullptr;
	/** Rack coordinates of this layer's local origin, so patterns stay anchored. */
	double originX = 0.0;
	double originY = 0.0;

	void draw(const DrawArgs& args) override {
		if (!module)
			return;
		nvgSave(args.vg);
		nvgTranslate(args.vg, (float) -originX, (float) -originY);
		// Drawn in the module's own pattern colour, and split into the same bands
		// as the direct path — otherwise the cache painted the pattern over Rack's
		// rails while the direct path did not.
		paintPatternAreas(args.vg, module, (float) originX, (float) originY,
			box.size.x, box.size.y, false);
		nvgRestore(args.vg);
	}
};

/**
	A texture cache for the pattern. Only the geometry lives in it — the pattern is
	drawn white and tinted when it is blitted, so changing Background or Pattern
	colour never costs a re-render, no matter how fast the CV moves.
	*/
struct PatternCache : widget::FramebufferWidget {
	PatternLayer* layer = nullptr;
	/** The painter blits the texture itself; the tree must never draw it. */
	bool treeDraw = false;
	/** Counts rebuilds, so a blink can be matched to a re-render. */
	int renders = 0;
	int fallbacks = 0;

	void drawFramebuffer() override {
		renders++;
		INFO("Squeegee: pattern cache rebuild %d", renders);
		FramebufferWidget::drawFramebuffer();
	}

	PatternCache() {
		layer = new PatternLayer;
		addChild(layer);
	}

	void draw(const DrawArgs& args) override {
		if (treeDraw)
			FramebufferWidget::draw(args);
	}

	void setRect(SqueegeeBackground* m, const math::Rect& r, float oy) {
		layer->module = m;
		layer->originX = r.pos.x;
		layer->originY = r.pos.y + oy;
		layer->box.pos = Vec(0.f, 0.f);
		layer->box.size = r.size;
		// The framebuffer lives at the painter's origin; the caller translates the
		// NanoVG context to the visible rect before drawing it.
		box.pos = Vec(0.f, 0.f);
		box.size = r.size;
	}
};

struct RackBackgroundPainter : widget::Widget {
	SqueegeeBackground* module = nullptr;
	/** The module widget that owns us; it is told if the rack deletes us first. */
	SqueegeeBackgroundWidget* owner = nullptr;

	~RackBackgroundPainter() override;

	PatternCache* cache = nullptr;
	std::string lastKey;
	int stableFrames = 0;
	bool stale = true;

	/**
		Full bleed paints over Rack's rails; interior must leave them showing, so
		the painter goes *under* the rail widget and the rails simply occlude a
		continuous pattern. Clipping the pattern into bands instead left hard cuts
		through the artwork at every rail.
		*/
	void place() {
		app::RackWidget* rack = (APP->scene ? APP->scene->rack : NULL);
		if (!rack || !module || parent)
			return;
		// One layer only: Rack's rail SVG paints an opaque tile behind the metal,
		// so a painter placed under it would never be seen. Interior mode leaves
		// the rails alone by skipping those bands instead.
		rack->addChildBelow(this, rack->getModuleContainer());
	}

	/** Background colour only, honouring the full-bleed / interior split. */
	/**
		clipBox arrives in this widget's local space, while the rail grid is laid
		out in rack space — the painter sits at box.pos = (-BG_EXTENT/2, ...), so
		the two differ by a constant. Bands are computed in rack space and mapped
		back here; without this the bands landed 220 px off (50000 mod 380).
		*/
	float originY() const { return box.pos.y; }

	void fillBackground(NVGcontext* vg, const math::Rect& c) {
		float oy = originY();
		nvgBeginPath(vg);
		forEachBand(module, c.pos.y + oy, c.size.y, [&](float y0, float y1) {
			nvgRect(vg, c.pos.x, y0 - oy, c.size.x, y1 - y0);
		});
		nvgFillColor(vg, module->bgColor());
		nvgFill(vg);
	}

	/** Unecached path; identical to what the cache bakes. */
	void drawAreas(NVGcontext* vg, const math::Rect& c, bool withBackground) {
		float oy = originY();
		forEachBand(module, c.pos.y + oy, c.size.y, [&](float y0, float y1) {
			drawBackgroundArea(vg, module, c.pos.x, y0 - oy, c.size.x, y1 - y0, withBackground);
		});
	}

	void draw(const DrawArgs& args) override {
		if (!module || !module->active)
			return;

		const math::Rect& c = args.clipBox;
		if (c.size.x <= 0.f || c.size.y <= 0.f)
			return;

		double t0 = system::getTime();

		// Background first, straight to the screen: a colour change is one fill.
		fillBackground(args.vg, c);

		bool drawn = false;

		// The cache is only worth having while the pattern geometry stands still.
		// A CV into Size or Spacing changes it every frame, so the module would
		// rebuild the texture just as often as it draws — twice the work and a
		// stutter each time. Draw straight instead while those inputs are live.
		bool modulated = module->inputs[SIZE_INPUT].isConnected()
			|| module->inputs[SPACING_INPUT].isConnected()
			|| module->inputs[BG_INPUT].isConnected()
			|| module->inputs[FG_INPUT].isConnected();

		if (module->cacheEnabled && !modulated) {
			// Geometry key: everything that changes the shapes. Colour is not in it.
			std::string key = string::f("%d|%d|%d|%d|%d|%s|%.1f|%.1f|%.1f|%.1f",
				module->patternId, module->spacing, module->size, module->modeId, module->fgId,
				module->svgPath.c_str(), c.pos.x, c.pos.y, c.size.x, c.size.y);

			if (key != lastKey) {
				lastKey = key;
				stableFrames = 0;
				stale = true;
			}
			else if (stableFrames < 30) {
				// Still moving (a knob being dragged): draw directly, no cache cost.
				stableFrames++;
			}

			if (stableFrames >= 30) {
				if (!cache) {
					cache = new PatternCache;
					cache->dirtyOnSubpixelChange = false;
					// A child, so it receives context-create/destroy events and can
					// drop its GL texture; the tree's own draw call is ignored.
					addChild(cache);
				}
				cache->setRect(module, c, originY());

				// Render it ourselves instead of going through
				// FramebufferWidget::draw(). Rack marks framebuffers dirty for
				// reasons of its own — another module calling handleDirty(), a
				// subpixel move, its frame-budget gate — and every one of those
				// re-renders showed as the background flashing. Now only a change
				// of geometry, or a lost texture, redraws it.
				int handle = cache->getImageHandle();
				if (stale || handle < 0) {
					cache->render(math::Vec(1.f, 1.f), math::Vec(0.f, 0.f),
						math::Rect(Vec(0.f, 0.f), c.size));
					stale = false;
					handle = cache->getImageHandle();
				}

				if (handle >= 0) {
					// Straight blit: the texture already holds the final colours.
					nvgSave(args.vg);
					nvgBeginPath(args.vg);
					nvgRect(args.vg, c.pos.x, c.pos.y, c.size.x, c.size.y);
					nvgFillPaint(args.vg, nvgImagePattern(args.vg,
						c.pos.x, c.pos.y, c.size.x, c.size.y, 0.f, handle, 1.f));
					nvgFill(args.vg);
					nvgRestore(args.vg);
					drawn = true;
				}
				else {
					stale = true;   // no texture yet, try again next frame
				}
			}
		}

		if (!drawn)
			drawAreas(args.vg, c, false);   // background already filled above

		float ms = (float) ((system::getTime() - t0) * 1000.0);
		module->paintMs = module->paintMs * 0.9f + ms * 0.1f;
		module->paintCached = drawn;
		if (cache)
			module->cacheRenders = cache->renders;
	}
};


/* ---------------------------------------------------------------- widget */

/**
	PB61303 push button drawn at a size that fits a 4 HP panel. The stock
	component is 28 px and has no press feedback at this scale, so it is drawn
	from its SVG with the transform scaled and the cap dimmed while held.
	*/
struct LitPushButton : app::ParamWidget {
	std::shared_ptr<window::Svg> cap;

	LitPushButton() {
		cap = window::Svg::load(asset::system("res/ComponentLibrary/PB61303.svg"));
		box.size = Vec(16.f, 16.f);
	}

	void draw(const DrawArgs& args) override {
		if (!cap)
			return;
		engine::ParamQuantity* pq = getParamQuantity();
		bool pressed = pq && pq->getValue() > 0.5f;
		bool hovered = (APP->event && APP->event->hoveredWidget == this);

		Vec svgSize = cap->getSize();
		if (svgSize.x <= 0.f || svgSize.y <= 0.f)
			return;
		float k = box.size.x / svgSize.x;

		nvgSave(args.vg);
		// Scale about the centre, and shrink a touch while held.
		float kk = pressed ? k * 0.94f : k;
		nvgTranslate(args.vg, box.size.x * 0.5f, box.size.y * 0.5f);
		nvgScale(args.vg, kk, kk);
		nvgTranslate(args.vg, -svgSize.x * 0.5f, -svgSize.y * 0.5f);
		window::svgDraw(args.vg, cap->handle);

		if (pressed) {
			nvgBeginPath(args.vg);
			nvgCircle(args.vg, svgSize.x * 0.5f, svgSize.y * 0.5f, svgSize.x * 0.40f);
			nvgFillColor(args.vg, nvgRGBAf(0.f, 0.f, 0.f, 0.38f));
			nvgFill(args.vg);
		}
		nvgRestore(args.vg);

		if (hovered) {
			nvgBeginPath(args.vg);
			nvgCircle(args.vg, box.size.x * 0.5f, box.size.y * 0.5f, box.size.x * 0.5f - 0.5f);
			nvgStrokeWidth(args.vg, 1.f);
			nvgStrokeColor(args.vg, nvgRGBAf(1.f, 1.f, 1.f, 0.22f));
			nvgStroke(args.vg);
		}
	}
};

/**
	The standard PB61303 illuminated button light, but tinted with the module's
	pattern colour instead of the fixed white the component ships with.
	*/
struct ActiveLightWidget : app::ModuleLightWidget {
	SqueegeeBackground* bgModule = nullptr;

	ActiveLightWidget() {
		addBaseColor(nvgRGBf(1.f, 1.f, 1.f));
		bgColor = color::BLACK_TRANSPARENT;
		borderColor = color::BLACK_TRANSPARENT;
		box.size = Vec(9.f, 9.f);
	}

	void step() override {
		if (bgModule && !baseColors.empty())
			baseColors[0] = bgModule->patternColor();
		ModuleLightWidget::step();
	}
};

struct SqueegeeBackgroundWidget : ModuleWidget {
	RackBackgroundPainter* painter = nullptr;
	bool panelButtonDown = false;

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

		// On/off: PB61303 drawn at 16 px (the stock component is 28 px), with the
		// LED inside following the pattern colour.
		Vec buttonPos(cx, knobY + stepY * 3.f + jackDy + 44.f);
		addParam(createParamCentered<LitPushButton>(buttonPos, module, ACTIVE_PARAM));
		ActiveLightWidget* light = new ActiveLightWidget;
		light->module = module;
		light->firstLightId = ACTIVE_LIGHT;
		light->bgModule = module;
		light->box.size = Vec(9.f, 9.f);
		light->box.pos = buttonPos.minus(light->box.size.div(2.f));
		addChild(light);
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

		// Momentary panel button: a press flips the module on or off.
		SqueegeeBackground* m = getModule<SqueegeeBackground>();
		if (m) {
			bool down = m->params[ACTIVE_PARAM].getValue() > 0.5f;
			if (down && !panelButtonDown)
				m->active = !m->active;
			panelButtonDown = down;
		}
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
			// The panel is a 1:1 preview of what the module does to the rack.
			drawBackgroundArea(args.vg, m, 0.f, 0.f, box.size.x, box.size.y);

			NVGcolor line = contrastColour(m->bgColor());
			line.a = 0.10f;
			nvgBeginPath(args.vg);
			nvgRect(args.vg, 0.5f, 0.5f, box.size.x - 1.f, box.size.y - 1.f);
			nvgStrokeColor(args.vg, line);
			nvgStrokeWidth(args.vg, 1.f);
			nvgStroke(args.vg);

			NVGcolor logo = contrastColour(m->bgColor());
			logo.a = 0.35f;
			drawSqueegeeLogo(args.vg, box.size.x * 0.5f, 3.f + 8.f, 16.f, logo);

			// Tiny section labels, so four identical knobs are not a guessing game.
			{
				static const char* LABELS[4] = {"SIZE", "SPACING", "BG", "FG"};
				// Bold, and far enough above the knob that the two do not touch.
				std::shared_ptr<Font> font = APP->window->loadFont(
					asset::plugin(pluginInstance, "res/fonts/iAWriterDuoS-Bold.ttf"));
				if (!font)
					font = APP->window->loadFont(asset::system("res/fonts/DejaVuSans.ttf"));
				if (font) {
					NVGcolor txt = contrastColour(m->bgColor());
					txt.a = 0.45f;
					nvgFontFaceId(args.vg, font->handle);
					nvgFontSize(args.vg, 7.f);
					nvgTextLetterSpacing(args.vg, 0.3f);
					nvgTextAlign(args.vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
					nvgFillColor(args.vg, txt);
					for (int i = 0; i < 4; i++) {
						float ly = BG_KNOB_Y + BG_STEP_Y * (float) i - 16.f;
						nvgText(args.vg, box.size.x * 0.5f, ly, LABELS[i], NULL);
					}
					nvgText(args.vg, box.size.x * 0.5f,
						BG_KNOB_Y + BG_STEP_Y * 3.f + BG_JACK_DY + 44.f - 24.f, "ACTIVE", NULL);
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

	void appendContextMenu(ui::Menu* menu) override {
		SqueegeeBackground* m = getModule<SqueegeeBackground>();
		if (!m)
			return;

		// Off switch first, on its own, then everything else.
		menu->addChild(createCheckMenuItem("Active", "", [=]() { return m->active; }, [=]() { m->active = !m->active; }));

		menu->addChild(new ui::MenuSeparator);
		menu->addChild(createCheckMenuItem("Cache background (B+)", "",
			[=]() { return m->cacheEnabled; }, [=]() { m->cacheEnabled = !m->cacheEnabled; }));
		menu->addChild(createMenuLabel(string::f("Paint %.2f ms — %s, %d rebuilds", m->paintMs,
			m->paintCached ? "cached" : "direct", m->cacheRenders)));
		if (m->cacheEnabled && (m->inputs[SIZE_INPUT].isConnected() || m->inputs[SPACING_INPUT].isConnected()
				|| m->inputs[BG_INPUT].isConnected() || m->inputs[FG_INPUT].isConnected()))
			menu->addChild(createMenuLabel("Cache idle: a CV input is connected"));

		menu->addChild(new ui::MenuSeparator);

		// Background colour
		menu->addChild(createSubmenuItem("Background", swatchName(m->bgId), [=](ui::Menu* menu) {
			for (int i = 0; i < NUM_SWATCHES; i++) {
				ui::ColorDotMenuItem* item = createCheckMenuItem<ui::ColorDotMenuItem>(swatchName(i), "",
					[=]() { return m->bgId == i; },
					[=]() { m->params[BG_PARAM].setValue((float) i); m->sync(); }
				);
				item->color = swatchColor(i);
				menu->addChild(item);
			}
		}));

		// Pattern
		menu->addChild(createIndexSubmenuItem(
			"Pattern",
			{"Solid", "Polka dots", "Stripes", "Grid", "Hearts", "Lips", "Starfield",
				"Brutalist", "Houndstooth", "F-hole", "Circles", "Maze",
				"Mushroom", "Star", "Tree", "Umbrella", "Cloud", "Lightning",
				"Globe", "Recycle", "Radioactive", "Custom symbol"},
			[=]() { return (size_t) m->patternId; },
			[=](size_t i) { m->patternId = (int) i; }
		));

		// Pattern colour
		menu->addChild(createSubmenuItem("Pattern colour", swatchName(m->fgId), [=](ui::Menu* menu) {
			for (int i = 0; i < NUM_SWATCHES; i++) {
				ui::ColorDotMenuItem* item = createCheckMenuItem<ui::ColorDotMenuItem>(swatchName(i), "",
					[=]() { return m->fgId == i; },
					[=]() { m->params[FG_PARAM].setValue((float) i); m->sync(); }
				);
				item->color = swatchColor(i);
				menu->addChild(item);
			}
		}));

		// Lattice spacing
		std::vector<std::string> spacingLabels;
		for (int i = 0; i < NUM_SPACINGS; i++)
			spacingLabels.push_back(string::f("%d px", SPACINGS[i]));
		menu->addChild(createIndexSubmenuItem(
			"Spacing",
			spacingLabels,
			[=]() { return (size_t) SqueegeeBackground::spacingToIndex(m->spacing); },
			[=](size_t i) { m->params[SPACING_PARAM].setValue((float) SPACINGS[i]); m->sync(); }
		));

		// Pattern size
		std::vector<std::string> sizeLabels;
		for (int i = 0; i < NUM_SIZES; i++)
			sizeLabels.push_back(string::f("%d px", SIZES[i]));
		menu->addChild(createIndexSubmenuItem(
			"Pattern size",
			sizeLabels,
			[=]() { return (size_t) SqueegeeBackground::sizeToIndex(m->size); },
			[=](size_t i) { m->params[SIZE_PARAM].setValue((float) SIZES[i]); m->sync(); }
		));

		// Mode
		menu->addChild(createIndexSubmenuItem(
			"Mode",
			{"Full bleed", "Interior (keep rails)"},
			[=]() { return (size_t) m->modeId; },
			[=](size_t i) { m->modeId = (int) i; }
		));

		// CV input range: how volts map onto each parameter's full range
		menu->addChild(new ui::MenuSeparator);
		menu->addChild(createIndexSubmenuItem(
			"CV input range",
			{"0V / +10V", "-5V / +5V", "0V / +5V", "0V / +1V", "-1V / +1V"},
			[=]() { return (size_t) m->cvRangeId; },
			[=](size_t i) { m->cvRangeId = (int) i; m->sync(); }
		));

		menu->addChild(new ui::MenuSeparator);
		menu->addChild(createMenuItem("Reset to defaults", "Eggplant, Strawberry, Mushroom", [=]() {
			m->patternId = PATTERN_MUSHROOM;
			m->modeId = MODE_FULL_BLEED;
			m->active = true;
			m->params[BG_PARAM].setValue((float) findSwatch(0x531b93));
			m->params[FG_PARAM].setValue((float) findSwatch(0xff2f92));
			m->params[SIZE_PARAM].setValue(24.f);
			m->params[SPACING_PARAM].setValue(48.f);
			m->sync();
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
				m->svgPath = picked;
				m->patternId = PATTERN_CUSTOM;
				free(picked);
				// A detailed symbol at the default 24 px reads as a blob; give it a
				// size where its interior is actually visible.
				if (m->params[SIZE_PARAM].getValue() < 48.f)
					m->params[SIZE_PARAM].setValue(96.f);
				m->sync();
			}
		}));
		menu->addChild(createMenuItem("Clear symbol", m->svgPath.empty() ? "none" : "", [=]() {
			m->svgPath.clear();
			if (m->patternId == PATTERN_CUSTOM)
				m->patternId = PATTERN_SOLID;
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
	// `cache` is a child widget, deleted with us by Widget's destructor.
	cache = nullptr;
}


} // namespace squeegee


Model* modelSqueegeeBackground = createModel<squeegee::SqueegeeBackground, squeegee::SqueegeeBackgroundWidget>("Backdrop");
