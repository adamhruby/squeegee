#include "plugin.hpp"
#include "Logo.hpp"
#include "Swatches.hpp"
#include "History.hpp"

// Squeegee Typo — a rewritable label for VCV Rack 2.
//
// Design goals (inspired by the NYSTHI Label / LabelSlim modules, with different visuals):
//   * the panel itself is the text input — click it and type
//   * iA Writer Duo S typeface (SIL OFL 1.1, bundled in res/fonts)
//   * flat, borderless background: the whole crayon box, palette order
//   * same palette for the text colour (default: white on black)
//   * widths Slim 1 / Mid 2 / Fat 4 / Mega 8 / Notes 16 / Duo 32 / Signpost 64 HP,
//     plus free resizing between 1 and 64 HP
//     by dragging the right edge
//   * vertical (default) or horizontal with top/mid/bottom cross alignment,
//     plus 180° rotation; horizontal wraps text and takes Enter as a newline


namespace squeegee {


/** Panel widths, in HP. */
static const int WIDTH_SLIM = 1;
static const int WIDTH_MID = 2;
static const int WIDTH_FAT = 4;
static const int WIDTH_MEGA = 8;
static const int WIDTH_NOTES = 16;
static const int WIDTH_DUO = 32;
static const int WIDTH_SIGNPOST = 64;
static const int WIDTH_MIN = 1;
static const int WIDTH_MAX = 64;
/** Horizontal text needs room for wrapped lines. */
static const int WIDTH_MIN_HORIZONTAL = 8;
/** Side padding of horizontal text, in px. The grip logo lines up with it. */
static const float TEXT_PAD_X = 16.f;
static const int NUM_WIDTH_PRESETS = 7;
static const int WIDTH_PRESETS[NUM_WIDTH_PRESETS] = {WIDTH_SLIM, WIDTH_MID, WIDTH_FAT, WIDTH_MEGA,
	WIDTH_NOTES, WIDTH_DUO, WIDTH_SIGNPOST};

/** Longest label kept, in bytes. Layout is superlinear in the text length, so an
accidental paste of a whole document must not reach it. */
static const size_t LABEL_MAX_BYTES = 4096;

/** Cuts `s` to LABEL_MAX_BYTES on a UTF-8 codepoint boundary. */
static bool truncateLabel(std::string& s) {
	if (s.size() <= LABEL_MAX_BYTES)
		return false;
	size_t n = LABEL_MAX_BYTES;
	while (n > 0 && ((unsigned char) s[n] & 0xC0) == 0x80)
		n--;
	s.resize(n);
	return true;
}

static std::string widthPresetName(int hp) {
	switch (hp) {
		case WIDTH_SLIM: return "Slim (1 HP)";
		case WIDTH_MID: return "Mid (2 HP)";
		case WIDTH_FAT: return "Fat (4 HP)";
		case WIDTH_MEGA: return "Mega (8 HP)";
		case WIDTH_NOTES: return "Notes (16 HP)";
		case WIDTH_DUO: return "Duo (32 HP)";
		case WIDTH_SIGNPOST: return "Signpost (64 HP)";
		default: return string::f("%d HP", hp);
	}
}


/* ----------------------------------------------------------------- module */

struct SqueegeeLabel : Module {
	enum OrientationId {
		ORIENT_VERTICAL,
		ORIENT_HORIZONTAL_TOP,
		ORIENT_HORIZONTAL_MID,
		ORIENT_HORIZONTAL_BOTTOM,
	};
	enum AlignId { ALIGN_START, ALIGN_CENTER, ALIGN_END };

	static const int NUM_FONT_SIZES = 15;
	static const int FONT_SIZES[NUM_FONT_SIZES];

	std::string label = "Typo";
	/** Panel width in HP. */
	int widthHP = WIDTH_MEGA;
	int bgId = findSwatch(0x531b93);      // Eggplant
	int fgId = findSwatch(0xff2f92);      // Strawberry
	/** No panel fill: the text sits straight on the rack. */
	bool bgTransparent = false;
	int orientationId = ORIENT_VERTICAL;
	int fontSize = 64;
	bool bold = true;
	int alignId = ALIGN_START;
	/** Turn the text 180°: the baseline sits on the left instead of the right. */
	bool flip = false;

	/** Set when the text was changed from outside the text field (patch/preset load). */
	bool textDirty = false;

	SqueegeeLabel() {
		config(0, 0, 0, 0);
	}

	bool horizontal() const {
		return orientationId != ORIENT_VERTICAL;
	}

	int minWidthHP() const {
		return horizontal() ? WIDTH_MIN_HORIZONTAL : WIDTH_MIN;
	}

	static float widthPx(int hp) {
		return clampInt(hp, WIDTH_MIN, WIDTH_MAX) * (float) RACK_GRID_WIDTH;
	}

	static int fontSizeToIndex(int fs) {
		int best = 0;
		for (int i = 1; i < NUM_FONT_SIZES; i++) {
			if (std::abs(FONT_SIZES[i] - fs) < std::abs(FONT_SIZES[best] - fs))
				best = i;
		}
		return best;
	}

	NVGcolor bgColor() const {
		return swatchColor(bgId);
	}

	NVGcolor fgColor() const {
		return swatchColor(fgId);
	}

	/** Absolute font path. asset::plugin() builds a new string, so do it once
	instead of on every frame of every Typo. */
	const std::string& fontPath() const {
		static const std::string boldPath = asset::plugin(pluginInstance, "res/fonts/iAWriterDuoS-Bold.ttf");
		static const std::string regularPath = asset::plugin(pluginInstance, "res/fonts/iAWriterDuoS-Regular.ttf");
		return bold ? boldPath : regularPath;
	}

	json_t* dataToJson() override {
		json_t* rootJ = json_object();
		json_object_set_new(rootJ, "label", json_string(label.c_str()));
		json_object_set_new(rootJ, "widthHP", json_integer(widthHP));
		// Colours as hex, so future palette edits cannot shift saved patches.
		json_object_set_new(rootJ, "bgHex", json_string(hexString(bgId).c_str()));
		json_object_set_new(rootJ, "fgHex", json_string(hexString(fgId).c_str()));
		json_object_set_new(rootJ, "bgTransparent", json_boolean(bgTransparent));
		json_object_set_new(rootJ, "orientation", json_integer(orientationId));
		json_object_set_new(rootJ, "fontSize", json_integer(fontSize));
		json_object_set_new(rootJ, "bold", json_boolean(bold));
		json_object_set_new(rootJ, "align", json_integer(alignId));
		json_object_set_new(rootJ, "flip", json_boolean(flip));
		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		json_t* labelJ = json_object_get(rootJ, "label");
		if (json_is_string(labelJ)) {
			label = json_string_value(labelJ);
			truncateLabel(label);
		}

		json_t* widthJ = json_object_get(rootJ, "widthHP");
		if (widthJ) {
			widthHP = clampInt((int) json_integer_value(widthJ), WIDTH_MIN, WIDTH_MAX);
		}
		else {
			// Compatibility with the first layout, which saved a preset index.
			json_t* legacyJ = json_object_get(rootJ, "width");
			if (legacyJ) {
				int idx = clampInt((int) json_integer_value(legacyJ), 0, NUM_WIDTH_PRESETS - 1);
				widthHP = WIDTH_PRESETS[idx];
			}
		}

		json_t* bgHexJ = json_object_get(rootJ, "bgHex");
		json_t* bgJ = json_object_get(rootJ, "bg");
		if (json_is_string(bgHexJ))
			bgId = findSwatch(parseHex(json_string_value(bgHexJ)));
		else if (bgJ)
			bgId = findSwatch(LEGACY_SWATCHES[clampInt((int) json_integer_value(bgJ), 0, 7)]);

		json_t* fgHexJ = json_object_get(rootJ, "fgHex");
		json_t* fgJ = json_object_get(rootJ, "fg");
		if (json_is_string(fgHexJ))
			fgId = findSwatch(parseHex(json_string_value(fgHexJ)));
		else if (fgJ)
			fgId = findSwatch(LEGACY_SWATCHES[clampInt((int) json_integer_value(fgJ), 0, 7)]);

		json_t* bgTransparentJ = json_object_get(rootJ, "bgTransparent");
		if (bgTransparentJ)
			bgTransparent = json_boolean_value(bgTransparentJ);

		json_t* orientJ = json_object_get(rootJ, "orientation");
		if (orientJ)
			orientationId = clampInt((int) json_integer_value(orientJ), 0, 3);

		json_t* sizeJ = json_object_get(rootJ, "fontSize");
		if (sizeJ)
			fontSize = clampInt((int) json_integer_value(sizeJ), 6, 256);

		json_t* boldJ = json_object_get(rootJ, "bold");
		if (boldJ)
			bold = json_boolean_value(boldJ);

		json_t* alignJ = json_object_get(rootJ, "align");
		if (alignJ)
			alignId = clampInt((int) json_integer_value(alignJ), 0, 2);

		json_t* flipJ = json_object_get(rootJ, "flip");
		if (flipJ)
			flip = json_boolean_value(flipJ);

		textDirty = true;
	}
};

const int SqueegeeLabel::FONT_SIZES[SqueegeeLabel::NUM_FONT_SIZES] = {12, 16, 20, 24, 32, 40, 52, 64,
	96, 112, 128, 160, 192, 224, 256};


/* ------------------------------------------------------- the text field --
 * A TextField with no background: it renders the label itself, in iA Writer
 * Duo S, with the module's colours, size, alignment, rotation, caret and
 * selection highlight. Clicking the panel selects it, so the panel is the
 * input field.
 */

struct LabelLine {
	int start = 0;
	int len = 0;
};

static std::vector<LabelLine> splitLines(const std::string& s) {
	std::vector<LabelLine> out;
	int start = 0;
	for (int i = 0; i <= (int) s.size(); i++) {
		if (i == (int) s.size() || s[i] == '\n') {
			LabelLine line;
			line.start = start;
			line.len = i - start;
			out.push_back(line);
			start = i + 1;
		}
	}
	return out;
}

/** Byte index of the next UTF-8 codepoint boundary after i. */
static int nextUtf8(const std::string& s, int i) {
	int n = (int) s.size();
	if (i >= n)
		return n;
	i++;
	while (i < n && ((unsigned char) s[i] & 0xC0) == 0x80)
		i++;
	return i;
}

struct SqueegeeLabelField : ui::TextField {
	/** Line pitch, in multiples of the font size. */
	static constexpr float LINE_H = 1.25f;

	SqueegeeLabel* module = nullptr;
	/** Typing between focusing and leaving the field is one undo step. */
	std::unique_ptr<UndoStep> typing;

	struct Insets {
		float l, r, t, b;
	};

	struct Layout {
		float fs = 12.f;
		float lh = 15.f;
		float blockH = 12.f;
		/** Local y of the top of the text block. */
		float crossStart = 0.f;
		std::vector<LabelLine> lines;
		/** Width of each line, measured once per layout instead of per frame. */
		std::vector<float> widths;
	};

	/** Cached layout: a full re-layout costs a dozen wrap passes. */
	mutable Layout cache;
	mutable bool cacheValid = false;
	// Key parts kept as members: building a key string every frame allocates.
	mutable std::string cacheText;
	mutable int cacheFs = 0;
	mutable int cacheAlign = 0;
	mutable int cacheOrient = 0;
	mutable int cacheFlip = 0;
	mutable int cacheBold = 0;
	mutable float cacheW = 0.f;
	mutable float cacheH = 0.f;

	SqueegeeLabelField() {
		box.size = Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT);
		multiline = false;
		placeholder = "";
	}

	/* ------------------------------------------------------------ geometry */

	bool isVertical() const {
		return !module || !module->horizontal();
	}

	/** Vertical: no side inset at 1 HP, 1 px from 2 HP up, 16 px at the bottom.
	Horizontal: 16 px left/right/bottom, nothing on top. */
	Insets insets() const {
		if (isVertical()) {
			float side = (module && module->widthHP >= 2) ? 1.f : 0.f;
			return {side, side, 0.f, 16.f};
		}
		return {TEXT_PAD_X, TEXT_PAD_X, 0.f, 16.f};
	}

	float areaW() const {
		Insets in = insets();
		return std::max(box.size.x - in.l - in.r, 1.f);
	}

	float areaH() const {
		Insets in = insets();
		return std::max(box.size.y - in.t - in.b, 1.f);
	}

	/** Size along the reading direction. */
	float lenSize() const {
		return isVertical() ? areaH() : areaW();
	}

	/** Size across the reading direction. */
	float crossSize() const {
		return isVertical() ? areaW() : areaH();
	}

	/** Centre of the drawing area, in local coordinates. */
	Vec areaCentre() const {
		Insets in = insets();
		return Vec(in.l + areaW() * 0.5f, in.t + areaH() * 0.5f);
	}

	/** Cross alignment: 0 start, 1 centre, 2 end. */
	int crossAlignId() const {
		if (!module || isVertical())
			return 1;
		if (module->orientationId == SqueegeeLabel::ORIENT_HORIZONTAL_TOP)
			return 0;
		if (module->orientationId == SqueegeeLabel::ORIENT_HORIZONTAL_BOTTOM)
			return 2;
		return 1;
	}

	float measure(const std::string& s, NVGcontext* vg) const {
		return measureRange(s, 0, (int) s.size(), vg);
	}

	/**
		Width of s[start, start + len), measured in place: no substring copy.
		The larger of the pen advance and the ink: the ink alone ignores spaces,
		so a typed space did not move the caret and a trailing space measured
		nothing; the advance alone could let an overhanging glyph past the edge.
		*/
	static float measureRange(const std::string& s, int start, int len, NVGcontext* vg) {
		if (len <= 0)
			return 0.f;
		const char* b = s.data() + start;
		float bounds[4] = {0.f, 0.f, 0.f, 0.f};
		float advance = nvgTextBounds(vg, 0.f, 0.f, b, b + len, bounds);
		return std::max(advance, bounds[2]);
	}

	void setupFont(NVGcontext* vg, std::shared_ptr<Font> font) const {
		nvgFontFaceId(vg, font->handle);
		nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
		nvgTextLetterSpacing(vg, 0.f);
		nvgTextLineHeight(vg, 1.f);
	}

	/** Local x where a line of width `w` starts. */
	float lineStartX(float w) const {
		if (!module)
			return -w * 0.5f;
		if (module->alignId == SqueegeeLabel::ALIGN_START)
			return -lenSize() * 0.5f;
		if (module->alignId == SqueegeeLabel::ALIGN_END)
			return lenSize() * 0.5f - w;
		return -w * 0.5f;
	}

	/** Greedy word wrap of one explicit line, hard-breaking overlong words. */
	void wrapSegment(const std::string& s, int segStart, int segLen, NVGcontext* vg,
			float maxW, std::vector<LabelLine>& out) const {
		int segEnd = segStart + segLen;
		if (segLen <= 0) {
			LabelLine empty;
			empty.start = segStart;
			empty.len = 0;
			out.push_back(empty);
			return;
		}

		// Atoms are words, or the chunks of a word too wide to fit at all. Each is
		// measured once, so wrapping costs a couple of text bounds per word.
		struct Atom {
			int start;
			int len;
			float w;
		};
		std::vector<Atom> atoms;

		int i = segStart;
		while (i < segEnd) {
			while (i < segEnd && s[i] == ' ')
				i++;
			if (i >= segEnd)
				break;
			int ws = i;
			int we = i;
			while (we < segEnd && s[we] != ' ')
				we = nextUtf8(s, we);
			float wWord = measureRange(s, ws, we - ws, vg);

			if (wWord <= maxW) {
				atoms.push_back({ws, we - ws, wWord});
			}
			else {
				int a = ws;
				int j = ws;
				while (j < we) {
					int k = nextUtf8(s, j);
					float w = measureRange(s, a, k - a, vg);
					if (w > maxW && j > a) {
						atoms.push_back({a, j - a, measureRange(s, a, j - a, vg)});
						a = j;
					}
					j = k;
				}
				if (a < we)
					atoms.push_back({a, we - a, measureRange(s, a, we - a, vg)});
			}
			i = we;
		}

		if (atoms.empty()) {
			// Only spaces: keep them, so the caret can sit after each one.
			LabelLine blank;
			blank.start = segStart;
			blank.len = segLen;
			out.push_back(blank);
			return;
		}

		// The first line keeps its leading spaces (indentation the user typed);
		// only the spaces a wrap breaks on are dropped.
		int lineStart = segStart;
		int lineEnd = atoms[0].start + atoms[0].len;
		for (size_t k = 1; k < atoms.size(); k++) {
			int atomEnd = atoms[k].start + atoms[k].len;
			// Measure the real substring (spaces included), so a rendered line can
			// never overrun the right edge.
			if (measureRange(s, lineStart, atomEnd - lineStart, vg) > maxW) {
				LabelLine line;
				line.start = lineStart;
				line.len = lineEnd - lineStart;
				out.push_back(line);
				lineStart = atoms[k].start;
				lineEnd = atomEnd;
			}
			else {
				lineEnd = atomEnd;
			}
		}

		// The last line runs to the end of the segment, trailing spaces included,
		// so the caret moves with every space typed at the end.
		LabelLine last;
		last.start = lineStart;
		last.len = segEnd - lineStart;
		out.push_back(last);
	}

	std::vector<LabelLine> buildLines(NVGcontext* vg) const {
		std::vector<LabelLine> explicitLines = splitLines(text);
		if (isVertical())
			return explicitLines;

		std::vector<LabelLine> out;
		float maxW = lenSize();
		for (const LabelLine& seg : explicitLines)
			wrapSegment(text, seg.start, seg.len, vg, maxW, out);
		if (out.empty()) {
			LabelLine empty;
			out.push_back(empty);
		}
		return out;
	}

	/** How many lines fit across the panel at the chosen type size. */
	int maxLinesAllowed() const {
		if (!module)
			return 1;
		float fs = (float) clampInt(module->fontSize, 6, 256);
		float room = crossSize() * 0.96f / fs;
		if (room <= 1.f)
			return 1;
		return 1 + (int) std::floor((room - 1.f) / LINE_H);
	}

	/** One layout pass at a given font size, without cross positioning. */
	Layout layoutAt(NVGcontext* vg, float fs) const {
		Layout L;
		nvgFontSize(vg, fs);
		L.lines = buildLines(vg);
		L.widths.reserve(L.lines.size());
		for (const LabelLine& ln : L.lines)
			L.widths.push_back(ln.len > 0 ? measureRange(text, ln.start, ln.len, vg) : 0.f);
		L.fs = fs;
		L.lh = fs * LINE_H;
		int n = std::max((int) L.lines.size(), 1);
		L.blockH = fs + (float) (n - 1) * L.lh;
		return L;
	}

	/** True when the layout fits the drawing area at its own font size. */
	bool fitsAt(NVGcontext* vg, const Layout& L) const {
		float len = lenSize();
		float cross = crossSize();
		if (isVertical()) {
			// Vertical text never wraps: the widest line must fit along the panel
			// and the tallest ink must fit across it.
			float inkTop = 0.f;
			float inkBottom = 0.f;
			for (const LabelLine& ln : L.lines) {
				if (ln.len <= 0)
					continue;
				const char* b = text.data() + ln.start;
				float bounds[4] = {0.f, 0.f, 0.f, 0.f};
				nvgTextBounds(vg, 0.f, 0.f, b, b + ln.len, bounds);
				if (bounds[2] > len * 0.995f)
					return false;
				inkTop = std::min(inkTop, bounds[1]);
				inkBottom = std::max(inkBottom, bounds[3]);
			}
			return (inkBottom - inkTop) <= cross * 0.995f;
		}
		return L.blockH <= cross * 0.995f;
	}

	/** The layout for the current state, from the cache when nothing changed.
	Returned by reference: copying it cost two vector allocations per frame. */
	const Layout& computeLayout(NVGcontext* vg, std::shared_ptr<Font> font) const {
		// Bind face/alignment first: on a cache hit nothing else would set it and
		// nanoVG would fall back to whatever face was current (Rack's default).
		setupFont(vg, font);

		// A full re-layout runs a dozen wrap passes, so cache it per state. The key
		// is compared field by field: formatting a key string here allocated on
		// every frame of every Typo in the patch.
		int keyFs = module ? module->fontSize : 32;
		int keyAlign = module ? module->alignId : 0;
		int keyOrient = module ? module->orientationId : 0;
		int keyFlip = (module && module->flip) ? 1 : 0;
		int keyBold = (module && module->bold) ? 1 : 0;
		if (cacheValid && cacheText == text && cacheFs == keyFs && cacheAlign == keyAlign
				&& cacheOrient == keyOrient && cacheFlip == keyFlip && cacheBold == keyBold
				&& cacheW == box.size.x && cacheH == box.size.y) {
			nvgFontSize(vg, cache.fs);
			return cache;
		}

		float requested = (float) clampInt(module ? module->fontSize : 32, 6, 256);
		Layout best = layoutAt(vg, requested);

		if (!fitsAt(vg, best)) {
			// Bisect for the largest size that still fits. Asking for a bigger
			// size than fits must never end up smaller than a smaller request.
			float lo = 4.f;
			float hi = requested;
			best = layoutAt(vg, lo);
			for (int i = 0; i < 14; i++) {
				float mid = 0.5f * (lo + hi);
				Layout candidate = layoutAt(vg, mid);
				if (fitsAt(vg, candidate)) {
					lo = mid;
					best = candidate;
				}
				else {
					hi = mid;
				}
			}
		}

		float cross = crossSize();
		int ca = crossAlignId();
		if (ca == 0)
			best.crossStart = -cross * 0.5f;
		else if (ca == 2)
			best.crossStart = cross * 0.5f - best.blockH;
		else
			best.crossStart = -best.blockH * 0.5f;

		nvgFontSize(vg, best.fs);
		cache = best;
		cacheText = text;
		cacheFs = keyFs;
		cacheAlign = keyAlign;
		cacheOrient = keyOrient;
		cacheFlip = keyFlip;
		cacheBold = keyBold;
		cacheW = box.size.x;
		cacheH = box.size.y;
		cacheValid = true;
		return cache;
	}

	float lineCentreY(const Layout& L, int i) const {
		return L.crossStart + L.fs * 0.5f + (float) i * L.lh;
	}

	/** Line width from the layout cache (no text measurement on the draw path). */
	float lineWidth(const Layout& L, int i) const {
		if (i >= 0 && i < (int) L.widths.size())
			return L.widths[i];
		return 0.f;
	}

	/**
	 * Line that owns byte offset `c`. Line ranges are not contiguous: the spaces
	 * a wrap breaks on, and the newline itself, belong to no line. Picking the
	 * last line that starts at or before `c` keeps the caret on the line the
	 * user is actually typing in instead of falling back to the first one.
	 */
	static int lineIndexOf(const std::vector<LabelLine>& lines, int c) {
		int idx = 0;
		for (int i = 0; i < (int) lines.size(); i++) {
			if (c >= lines[i].start)
				idx = i;
		}
		return idx;
	}

	/** Nearest byte column in text[start, start + len) to pixel offset `x` from its start. */
	int columnAtPixel(int start, int len, float x, NVGcontext* vg) const {
		int best = 0;
		float bestDist = std::fabs(x);
		for (int col = 1; col <= len; col++) {
			if (col < len && ((unsigned char) text[start + col] & 0xC0) == 0x80)
				continue;
			float d = std::fabs(measureRange(text, start, col, vg) - x);
			if (d < bestDist) {
				bestDist = d;
				best = col;
			}
		}
		return best;
	}

	/* -------------------------------------------------------------- events */

	void step() override {
		if (truncateLabel(text)) {
			// A paste overshot the limit: keep the head, park the caret at the end.
			cursor = clampInt(cursor, 0, (int) text.size());
			selection = clampInt(selection, 0, (int) text.size());
		}
		if (module) {
			if (module->textDirty) {
				// Text was set from outside (patch, preset, menu, undo) — adopt it.
				text = module->label;
				cursor = selection = (int) text.size();
				module->textDirty = false;
				// An edit in progress now starts from the new text, so leaving the
				// field never records a step that undoes the outside change.
				if (typing)
					beginTyping();
			}
			else if (text != module->label) {
				// User typed — push it to the module so the patch saves it.
				module->label = text;
			}
		}
		ui::TextField::step();
	}

	/** True for a Typo in the rack (the browser preview has no engine module). */
	bool inEngine() const {
		return module && module->id >= 0 && APP->engine->getModule(module->id) == module;
	}

	void beginTyping() {
		typing.reset(inEngine() ? new UndoStep(module, "edit Typo text") : nullptr);
	}

	void onSelect(const SelectEvent& e) override {
		beginTyping();
		ui::TextField::onSelect(e);
	}

	/** Records the typing done so far as its own undo step. */
	void flushTyping() {
		if (module && text != module->label)
			module->label = text;
		if (typing) {
			typing->commit();
			typing.reset();
		}
	}

	void onDeselect(const DeselectEvent& e) override {
		flushTyping();
		ui::TextField::onDeselect(e);
	}

	void onButton(const ButtonEvent& e) override {
		// Right-click must reach the ModuleWidget so its context menu opens.
		if (e.button == GLFW_MOUSE_BUTTON_RIGHT)
			return;
		ui::TextField::onButton(e);
	}

	void onSelectKey(const SelectKeyEvent& e) override {
		if (e.action == GLFW_PRESS && module) {
			bool enterKey = (e.key == GLFW_KEY_ENTER || e.key == GLFW_KEY_KP_ENTER);
			bool shift = (e.mods & GLFW_MOD_SHIFT) != 0;

			if (enterKey) {
				// Horizontal: Enter is a line break. Vertical: Shift+Enter, and
				// only while another line still fits.
				if (module->horizontal() || shift) {
					if (module->horizontal()
							|| (int) splitLines(text).size() < maxLinesAllowed())
						insertText("\n");
					e.consume(this);
					return;
				}
				module->label = text;
				APP->event->setSelectedWidget(NULL);
				e.consume(this);
				return;
			}

			// Up/Down/Home/End must follow the *visual* lines. Rack's own handlers
			// walk newline-delimited lines, which in wrapped text means line 0 only:
			// pressing Up there dropped the caret at the end of the first line.
			if (e.key == GLFW_KEY_UP || e.key == GLFW_KEY_DOWN
					|| e.key == GLFW_KEY_HOME || e.key == GLFW_KEY_END) {
				if ((e.mods & ~GLFW_MOD_SHIFT) == 0 && moveByVisualLine(e)) {
					e.consume(this);
					return;
				}
			}

			if (e.isKeyCommand(GLFW_KEY_ESCAPE)) {
				module->label = text;
				APP->event->setSelectedWidget(NULL);
				e.consume(this);
				return;
			}
		}
		ui::TextField::onSelectKey(e);
	}

	/** Moves the caret one visual line up/down, or to the line's ends. */
	bool moveByVisualLine(const SelectKeyEvent& e) {
		if (!module || !APP->window)
			return false;
		NVGcontext* vg = APP->window->vg;
		std::shared_ptr<Font> font = APP->window->loadFont(module->fontPath());
		if (!vg || !font)
			return false;

		const Layout& L = computeLayout(vg, font);
		int n = (int) L.lines.size();
		if (n <= 1)
			return false;   // a single visual line: Rack's own logic is correct

		int c = clampInt(cursor, 0, (int) text.size());
		int ci = lineIndexOf(L.lines, c);
		const LabelLine& ln = L.lines[ci];
		int col = clampInt(c - ln.start, 0, ln.len);
		bool extend = (e.mods & GLFW_MOD_SHIFT) != 0;

		if (e.key == GLFW_KEY_HOME) {
			cursor = ln.start;
			if (!extend)
				selection = cursor;
			return true;
		}
		if (e.key == GLFW_KEY_END) {
			cursor = ln.start + ln.len;
			if (!extend)
				selection = cursor;
			return true;
		}

		// Keep the pixel column across the jump, like any text editor.
		float x = measureRange(text, ln.start, col, vg);
		int target = clampInt(ci + (e.key == GLFW_KEY_UP ? -1 : 1), 0, n - 1);
		const LabelLine& tl = L.lines[target];
		float tx = clamp(x, 0.f, measureRange(text, tl.start, tl.len, vg));
		cursor = tl.start + columnAtPixel(tl.start, tl.len, tx, vg);
		if (!extend)
			selection = cursor;
		return true;
	}

	/** Maps a click position to a byte offset in the text. */
	int getTextPosition(math::Vec mousePos) override {
		if (!module)
			return 0;
		NVGcontext* vg = APP->window->vg;
		std::shared_ptr<Font> font = APP->window->loadFont(module->fontPath());
		if (!vg || !font)
			return (int) text.size();

		// Undo the translation and rotation to get text-local coordinates.
		Vec centre = areaCentre();
		float lx = mousePos.x - centre.x;
		float ly = mousePos.y - centre.y;
		if (isVertical()) {
			float a = (module->flip ? 1.f : -1.f) * ((float) M_PI) * 0.5f;
			float c = std::cos(a);
			float s = std::sin(a);
			float nx = c * lx + s * ly;
			float ny = -s * lx + c * ly;
			lx = nx;
			ly = ny;
		}

		const Layout& L = computeLayout(vg, font);
		int n = std::max((int) L.lines.size(), 1);

		// Nearest line centre: tolerant of clicks above/below the block and of
		// rounding, where floor((ly - crossStart) / lh) can land a line off.
		int i = 0;
		float bestDist = 1e30f;
		for (int k = 0; k < n; k++) {
			float d = std::fabs(ly - lineCentreY(L, k));
			if (d < bestDist) {
				bestDist = d;
				i = k;
			}
		}

		const LabelLine& ln = L.lines[i];
		float target = lx - lineStartX(measureRange(text, ln.start, ln.len, vg));
		return ln.start + columnAtPixel(ln.start, ln.len, target, vg);
	}

	/* ---------------------------------------------------------------- draw */

	void draw(const DrawArgs& args) override {
		if (!module)
			return;

		std::shared_ptr<Font> font = APP->window->loadFont(module->fontPath());
		if (!font)
			return;

		NVGcontext* vg = args.vg;
		if (lenSize() < 1.f || crossSize() < 1.f)
			return;

		nvgSave(vg);
		nvgScissor(vg, 0.f, 0.f, box.size.x, box.size.y);
		Vec centre = areaCentre();
		nvgTranslate(vg, centre.x, centre.y);
		if (isVertical())
			nvgRotate(vg, (module->flip ? 1.f : -1.f) * ((float) M_PI) * 0.5f);

		const Layout& L = computeLayout(vg, font);
		bool focused = (this == APP->event->selectedWidget);
		int n = std::max((int) L.lines.size(), 1);
		int textLen = (int) text.size();
		NVGcolor fg = module->fgColor();

		// Selection highlight, line by line, under the glyphs.
		if (focused) {
			int selMin = clampInt(std::min(cursor, selection), 0, textLen);
			int selMax = clampInt(std::max(cursor, selection), 0, textLen);
			if (selMax > selMin) {
				NVGcolor sel = fg;
				sel.a = 0.28f;
				nvgFillColor(vg, sel);
				for (int i = 0; i < n; i++) {
					const LabelLine& ln = L.lines[i];
					int a = std::max(ln.start, selMin);
					int b = std::min(ln.start + ln.len, selMax);
					if (b <= a)
						continue;
					float wFull = lineWidth(L, i);
					float x0 = lineStartX(wFull) + measureRange(text, ln.start, a - ln.start, vg);
					float x1 = lineStartX(wFull) + measureRange(text, ln.start, b - ln.start, vg);
					float y = lineCentreY(L, i);
					nvgBeginPath(vg);
					nvgRect(vg, x0, y - L.fs * 0.55f, x1 - x0, L.fs * 1.1f);
					nvgFill(vg);
				}
			}
		}

		// Glyphs.
		nvgFillColor(vg, fg);
		nvgFontSize(vg, L.fs);
		for (int i = 0; i < n; i++) {
			const LabelLine& ln = L.lines[i];
			if (ln.len <= 0)
				continue;
			const char* b = text.data() + ln.start;
			nvgText(vg, lineStartX(lineWidth(L, i)), lineCentreY(L, i), b, b + ln.len);
		}

		// Faint hint while the label is empty and not being edited.
		if (text.empty() && !focused) {
			NVGcolor hint = fg;
			hint.a = 0.30f;
			nvgFontSize(vg, std::min(L.fs, 13.f));
			const char* hintText = "text";
			float bounds[4] = {0.f, 0.f, 0.f, 0.f};
			nvgTextBounds(vg, 0.f, 0.f, hintText, NULL, bounds);
			nvgFillColor(vg, hint);
			nvgText(vg, -bounds[2] * 0.5f, lineCentreY(L, 0), hintText, NULL);
			nvgFontSize(vg, L.fs);
		}

		// Caret.
		if (focused) {
			int c = clampInt(cursor, 0, textLen);
			int ci = lineIndexOf(L.lines, c);
			const LabelLine& ln = L.lines[ci];
			int col = clampInt(c - ln.start, 0, ln.len);
			float wFull = lineWidth(L, ci);
			float cx = lineStartX(wFull) + measureRange(text, ln.start, col, vg);
			float y = lineCentreY(L, ci);
			nvgFontSize(vg, L.fs);
			nvgBeginPath(vg);
			nvgRect(vg, cx - 1.f, y - L.fs * 0.58f, 2.f, L.fs * 1.16f);
			nvgFillColor(vg, fg);
			nvgFill(vg);
		}

		nvgRestore(vg);
	}
};

constexpr float SqueegeeLabelField::LINE_H;


/* --------------------------------------------------------- text cache --
 * Holds the text field and keeps its rendering in a texture: an idle label is
 * one textured quad per frame instead of a full text layout and glyph pass.
 * It re-renders when anything the field draws changes, and Rack re-renders it
 * on its own when the zoom or the subpixel position changes.
 */

struct SqueegeeLabelCache : widget::FramebufferWidget {
	SqueegeeLabelField* field = nullptr;

	/** What the field drew last time, apart from the text itself. */
	struct State {
		int cursor = 0;
		int selection = 0;
		bool focused = false;
		int fgId = -1;
		int fontSize = 0;
		int alignId = 0;
		int orientationId = 0;
		bool flip = false;
		bool bold = false;
		int widthHP = 0;
		math::Vec size;

		bool operator==(const State& o) const {
			return cursor == o.cursor && selection == o.selection && focused == o.focused
				&& fgId == o.fgId && fontSize == o.fontSize && alignId == o.alignId
				&& orientationId == o.orientationId && flip == o.flip && bold == o.bold
				&& widthHP == o.widthHP && size.equals(o.size);
		}
	};
	State last;
	std::string lastText;

	void draw(const DrawArgs& args) override {
		if (field) {
			State now;
			now.focused = (APP->event->selectedWidget == field);
			// Caret and selection only show while editing.
			if (now.focused) {
				now.cursor = field->cursor;
				now.selection = field->selection;
			}
			if (SqueegeeLabel* m = field->module) {
				now.fgId = m->fgId;
				now.fontSize = m->fontSize;
				now.alignId = m->alignId;
				now.orientationId = m->orientationId;
				now.flip = m->flip;
				now.bold = m->bold;
				now.widthHP = m->widthHP;
			}
			now.size = field->box.size;
			if (!(now == last) || field->text != lastText) {
				last = now;
				lastText = field->text;
				setDirty();
			}
		}
		FramebufferWidget::draw(args);
	}
};


/* ------------------------------------------------------- resize handle --
 * Dragging the right edge changes the panel width; the left edge stays put.
 * Invisible — it only grabs the pointer. Nothing changes until the mouse
 * actually moves, and the size stops changing when the button is released.
 */

struct SqueegeeLabelResizeHandle : widget::OpaqueWidget {
	SqueegeeLabel* module = nullptr;
	app::ModuleWidget* mw = nullptr;
	bool dragging = false;
	float startWidth = 0.f;
	float startMouseX = 0.f;
	/** The resize as one undo step, from press to release. */
	std::unique_ptr<UndoStep> undo;

	void beginDrag() {
		dragging = true;
		startWidth = mw ? mw->box.size.x : 0.f;
		startMouseX = (APP->scene && APP->scene->rack) ? APP->scene->rack->getMousePos().x : 0.f;
		if (module && APP->scene && APP->scene->rack)
			undo.reset(new UndoStep(module, "resize Typo", true));
	}

	void onButton(const ButtonEvent& e) override {
		if (e.button == GLFW_MOUSE_BUTTON_LEFT && e.action == GLFW_PRESS) {
			beginDrag();
			e.consume(this);
		}
	}

	void onDragStart(const DragStartEvent& e) override {
		if (!dragging)
			beginDrag();
	}

	void onDragMove(const DragMoveEvent& e) override {
		if (!dragging || !module || !mw)
			return;
		if (!APP->scene || !APP->scene->rack)
			return;

		// The size follows the absolute mouse offset from the press position, so
		// holding still changes nothing and frame-to-frame accumulation cannot
		// drift (a cumulative delta applied to the live width compounds).
		float dx = APP->scene->rack->getMousePos().x - startMouseX;
		float wantPx = startWidth + dx;
		int hp = clampInt((int) std::lround(wantPx / RACK_GRID_WIDTH), module->minWidthHP(), WIDTH_MAX);
		float px = hp * RACK_GRID_WIDTH;
		if (std::fabs(px - mw->box.size.x) < 0.5f)
			return;

		mw->box.size.x = px;
		module->widthHP = hp;
		APP->scene->rack->setModulePosForce(mw, mw->box.pos);
	}

	void onDragEnd(const DragEndEvent& e) override {
		dragging = false;
		if (undo) {
			undo->commit();
			undo.reset();
		}
	}
};


/* ---------------------------------------------------------------- widget */

/** Rack builds the browser preview with a NULL module, so draw the defaults. */
static SqueegeeLabel* labelPreviewModule() {
	static SqueegeeLabel* inst = new SqueegeeLabel;
	return inst;
}

struct SqueegeeLabelWidget : ModuleWidget {
	/** Height of the strip at the top that drags the module instead of typing. */
	static constexpr float GRIP_H = 32.f;
	/** Width of the invisible resize strip on the right edge. Narrow panels keep
	it thin so the text stays clickable; from 5 HP up it is easier to grab. */
	static constexpr float HANDLE_W = 5.f;
	static constexpr float HANDLE_W_WIDE = 12.f;
	static const int HANDLE_WIDE_FROM_HP = 5;
	/** Opacity of the grip logo. */
	static constexpr float GRIP_LOGO_ALPHA = 0.45f;
	/** Logo edge length in px, identical for every module width. */
	static constexpr float GRIP_LOGO_SIZE = 16.f;
	/** Gap between the logo and the top edge. */
	static constexpr float GRIP_LOGO_PAD_TOP = 3.f;

	SqueegeeLabelField* field = nullptr;
	SqueegeeLabelCache* textCache = nullptr;
	SqueegeeLabelResizeHandle* handle = nullptr;

	SqueegeeLabelWidget(SqueegeeLabel* module) {
		setModule(module);

		SqueegeeLabel* view = module ? module : labelPreviewModule();
		box.size = Vec(SqueegeeLabel::widthPx(view->widthHP), RACK_GRID_HEIGHT);

		field = new SqueegeeLabelField;
		field->module = view;
		field->text = view->label;
		field->cursor = field->selection = (int) field->text.size();
		textCache = new SqueegeeLabelCache;
		textCache->field = field;
		textCache->addChild(field);
		addChild(textCache);

		// Invisible resize strip on the right edge, added last so it is on top.
		handle = new SqueegeeLabelResizeHandle;
		handle->module = module;
		handle->mw = this;
		addChild(handle);

		layout();
	}

	void layout() {
		if (textCache) {
			textCache->box.pos = Vec(0.f, 0.f);
			textCache->box.size = box.size;
		}
		if (field) {
			field->box.pos = Vec(0.f, GRIP_H);
			field->box.size = Vec(box.size.x, std::max(box.size.y - GRIP_H, 1.f));
		}
		if (handle) {
			SqueegeeLabel* m = getModule<SqueegeeLabel>();
			float hw = (m && m->widthHP >= HANDLE_WIDE_FROM_HP) ? HANDLE_W_WIDE : HANDLE_W;
			hw = std::min(hw, box.size.x);
			handle->box.pos = Vec(std::max(box.size.x - hw, 0.f), 0.f);
			handle->box.size = Vec(hw, box.size.y);
		}
	}

	/** Brings the panel to the module's width, growing or shrinking to the
	right and pushing neighbours aside. */
	void syncWidth() {
		SqueegeeLabel* m = getModule<SqueegeeLabel>();
		if (!m)
			return;
		// Horizontal text needs at least 8 HP; vertical accepts 1 HP.
		if (m->widthHP < m->minWidthHP())
			m->widthHP = m->minWidthHP();
		float w = SqueegeeLabel::widthPx(m->widthHP);
		if (std::fabs(box.size.x - w) > 0.5f) {
			box.size.x = w;
			if (APP->scene && APP->scene->rack)
				APP->scene->rack->setModulePosForce(this, box.pos);
		}
	}

	void step() override {
		// The width can also change by undo, redo or loading a preset.
		syncWidth();
		layout();
		ModuleWidget::step();
	}

	/** Runs a menu change as one undo step. A change that can resize the panel
	resizes it at once, so the neighbours it pushes are part of the same step. */
	void change(const std::string& name, std::function<void()> f, bool resizes = false) {
		SqueegeeLabel* m = getModule<SqueegeeLabel>();
		if (!m)
			return;
		// Text typed before the menu opened is its own step, so undoing this
		// change never reverts the typing too (or the other way round).
		bool editing = field && field->typing;
		if (editing)
			field->flushTyping();
		undoable(m, name, [&]() {
			f();
			if (resizes)
				syncWidth();
		}, resizes);
		if (editing && field->typing == nullptr && APP->event->selectedWidget == field)
			field->beginTyping();
	}

	/** Copies this Typo's settings named `keys` to the other modules made from
	`models`, as one undo step. */
	void copyToOthers(const std::vector<Model*>& models, const std::vector<const char*>& keys,
			const std::string& name) {
		if (!getModule<SqueegeeLabel>())
			return;
		// A Blank (it saves "fill") keeps at most one transparent triangle: a
		// transparent background copied onto it clears its transparent foreground.
		copySettingsToOthers(getModule<SqueegeeLabel>(), models, keys, name, [](json_t* data) {
			if (json_object_get(data, "fill") && json_is_true(json_object_get(data, "bgTransparent")))
				json_object_set_new(data, "fgTransparent", json_false());
		});
	}

	/** Semi-transparent, single-colour Squeegee logo in the grip strip. */
	void drawGripLogo(NVGcontext* vg, SqueegeeLabel* m) {
		NVGcolor col = m->fgColor();
		col.a = GRIP_LOGO_ALPHA;

		// Vertically: always 16 px, GRIP_LOGO_PAD_TOP below the top edge.
		// Horizontally: vertical text keeps it centred; horizontal text aligns it
		// with the text edge, padding included (Start -> left, End -> right).
		float half = GRIP_LOGO_SIZE * 0.5f;
		float cx = box.size.x * 0.5f;
		if (m->horizontal()) {
			if (m->alignId == SqueegeeLabel::ALIGN_START)
				cx = TEXT_PAD_X + half;
			else if (m->alignId == SqueegeeLabel::ALIGN_END)
				cx = box.size.x - TEXT_PAD_X - half;
		}
		// Never let the logo hang out of a very narrow panel.
		cx = clamp(cx, half, std::max(half, box.size.x - half));

		drawSqueegeeLogo(vg, cx, GRIP_LOGO_PAD_TOP + half, GRIP_LOGO_SIZE, col);
	}

	void draw(const DrawArgs& args) override {
		SqueegeeLabel* m = getModule<SqueegeeLabel>();
		if (!m)
			m = labelPreviewModule();
		NVGcontext* vg = args.vg;

		// Flat, borderless background, unless it is transparent.
		if (!m || !m->bgTransparent) {
			nvgBeginPath(vg);
			nvgRect(vg, 0.f, 0.f, box.size.x, box.size.y);
			nvgFillColor(vg, m ? m->bgColor() : swatchColor(SWATCH_BLACK));
			nvgFill(vg);
		}

		if (m)
			drawGripLogo(vg, m);

		ModuleWidget::draw(args);
	}

	/** Rack draws a soft shadow under every module (layer -1). Under a
	transparent panel it would darken the rack, so it is left out. */
	void drawLayer(const DrawArgs& args, int layer) override {
		SqueegeeLabel* m = getModule<SqueegeeLabel>();
		if (layer == -1 && m && m->bgTransparent)
			return;
		ModuleWidget::drawLayer(args, layer);
	}

	void appendContextMenu(ui::Menu* menu) override {
		SqueegeeLabel* m = getModule<SqueegeeLabel>();
		if (!m)
			return;

		menu->addChild(new ui::MenuSeparator);

		// Width
		menu->addChild(createSubmenuItem("Width", widthPresetName(m->widthHP), [=](ui::Menu* menu) {
			for (int i = 0; i < NUM_WIDTH_PRESETS; i++) {
				int hp = WIDTH_PRESETS[i];
				menu->addChild(createCheckMenuItem(widthPresetName(hp), "",
					[=]() { return m->widthHP == hp; },
					[=]() { change("set Typo width", [=]() { m->widthHP = hp; }, true); }
				));
			}
			menu->addChild(new ui::MenuSeparator);
			menu->addChild(createMenuLabel(string::f("Drag the right edge for %d-%d HP", m->minWidthHP(), WIDTH_MAX)));
		}));

		// Background colour — the whole crayon box, in palette order. Picking a
		// colour also switches transparency off.
		menu->addChild(createSubmenuItem("Background", m->bgTransparent ? "Transparent" : swatchName(m->bgId), [=](ui::Menu* menu) {
			for (int i = 0; i < NUM_SWATCHES; i++) {
				ui::ColorDotMenuItem* item = createCheckMenuItem<ui::ColorDotMenuItem>(swatchName(i), "",
					[=]() { return !m->bgTransparent && m->bgId == i; },
					[=]() { change("set Typo background", [=]() { m->bgId = i; m->bgTransparent = false; }); }
				);
				item->color = swatchColor(i);
				menu->addChild(item);
			}
		}));
		menu->addChild(createCheckMenuItem("Transparent background", "", [=]() { return m->bgTransparent; },
			[=]() { change("switch Typo transparent background", [=]() { m->bgTransparent = !m->bgTransparent; }); }));

		// Font size
		std::vector<std::string> sizeLabels;
		for (int i = 0; i < SqueegeeLabel::NUM_FONT_SIZES; i++)
			sizeLabels.push_back(string::f("%d px", SqueegeeLabel::FONT_SIZES[i]));
		menu->addChild(createIndexSubmenuItem(
			"Text size",
			sizeLabels,
			[=]() { return (size_t) SqueegeeLabel::fontSizeToIndex(m->fontSize); },
			[=](size_t i) { change("set Typo text size", [=]() { m->fontSize = SqueegeeLabel::FONT_SIZES[i]; }); }
		));

		// Text colour — the whole crayon box, in palette order
		menu->addChild(createSubmenuItem("Text colour", swatchName(m->fgId), [=](ui::Menu* menu) {
			for (int i = 0; i < NUM_SWATCHES; i++) {
				ui::ColorDotMenuItem* item = createCheckMenuItem<ui::ColorDotMenuItem>(swatchName(i), "",
					[=]() { return m->fgId == i; },
					[=]() { change("set Typo text colour", [=]() { m->fgId = i; }); }
				);
				item->color = swatchColor(i);
				menu->addChild(item);
			}
		}));

		// Weight
		menu->addChild(createSubmenuItem("Typeface weight", m->bold ? "Bold" : "Regular", [=](ui::Menu* menu) {
			menu->addChild(createCheckMenuItem("Regular", "", [=]() { return !m->bold; },
				[=]() { change("set Typo weight", [=]() { m->bold = false; }); }));
			menu->addChild(createCheckMenuItem("Bold", "", [=]() { return m->bold; },
				[=]() { change("set Typo weight", [=]() { m->bold = true; }); }));
		}));

		// Orientation (horizontal widens the panel to at least 8 HP)
		menu->addChild(createIndexSubmenuItem(
			"Orientation",
			{"Vertical", "Horizontal top", "Horizontal mid", "Horizontal bottom"},
			[=]() { return (size_t) m->orientationId; },
			[=](size_t i) { change("set Typo orientation", [=]() { m->orientationId = (int) i; }, true); }
		));

		// 180° rotation: baseline on the left instead of the right
		menu->addChild(createCheckMenuItem("Rotate 180 (vertical)", "", [=]() { return m->flip; },
			[=]() { change("rotate Typo", [=]() { m->flip = !m->flip; }); }));

		// Alignment along the text direction
		menu->addChild(createIndexSubmenuItem(
			"Alignment",
			{"Start", "Centre", "End"},
			[=]() { return (size_t) m->alignId; },
			[=](size_t i) { change("set Typo alignment", [=]() { m->alignId = (int) i; }); }
		));

		// This Typo's colours onto every other Typo (and Blank) in the patch
		menu->addChild(new ui::MenuSeparator);
		bool noTypos = otherModules(m, {modelSqueegeeLabel}).empty();
		bool noPanels = otherModules(m, {modelSqueegeeLabel, modelSqueegeeBlank}).empty();
		struct CopyItem {
			const char* label;
			std::vector<Model*> models;
			std::vector<const char*> keys;
			bool disabled;
		};
		std::vector<CopyItem> copyItems = {
			{"Make other Typo modules the same text colour", {modelSqueegeeLabel}, {"fgHex"}, noTypos},
			{"Make other Typo modules the same background", {modelSqueegeeLabel}, {"bgHex", "bgTransparent"}, noTypos},
			{"Make other Typo modules the same colours", {modelSqueegeeLabel}, {"bgHex", "bgTransparent", "fgHex"}, noTypos},
			{"Make other Typo & Blank modules the same background",
				{modelSqueegeeLabel, modelSqueegeeBlank}, {"bgHex", "bgTransparent"}, noPanels},
		};
		for (const CopyItem& c : copyItems) {
			std::string label = c.label;
			std::vector<Model*> models = c.models;
			std::vector<const char*> keys = c.keys;
			ui::MenuItem* item = createMenuItem(label, "", [=]() {
				copyToOthers(models, keys, undoName(label));
			});
			item->disabled = c.disabled;
			menu->addChild(item);
		}

		// Background and text colour swap places. Text cannot be transparent, so
		// a transparent background stays transparent.
		menu->addChild(createMenuItem("Flip colours", "", [=]() {
			change("flip Typo colours", [=]() { std::swap(m->bgId, m->fgId); });
		}));

		menu->addChild(new ui::MenuSeparator);
		menu->addChild(createMenuItem("Clear text", "", [=]() {
			change("clear Typo text", [=]() {
				m->label = "";
				m->textDirty = true;
			});
		}));
		menu->addChild(createMenuItem("Reset to defaults", "Strawberry on Eggplant, Mega, Bold 64", [=]() {
			change("reset Typo", [=]() {
				m->label = "Typo";
				m->widthHP = WIDTH_MEGA;
				m->bgId = findSwatch(0x531b93);
				m->fgId = findSwatch(0xff2f92);
				m->bgTransparent = false;
				m->orientationId = SqueegeeLabel::ORIENT_VERTICAL;
				m->fontSize = 64;
				m->bold = true;
				m->alignId = SqueegeeLabel::ALIGN_START;
				m->flip = false;
				m->textDirty = true;
			}, true);
		}));
	}
};

constexpr float SqueegeeLabelWidget::GRIP_H;
constexpr float SqueegeeLabelWidget::HANDLE_W;
constexpr float SqueegeeLabelWidget::HANDLE_W_WIDE;
constexpr float SqueegeeLabelWidget::GRIP_LOGO_ALPHA;
constexpr float SqueegeeLabelWidget::GRIP_LOGO_SIZE;
constexpr float SqueegeeLabelWidget::GRIP_LOGO_PAD_TOP;


} // namespace squeegee


Model* modelSqueegeeLabel = createModel<squeegee::SqueegeeLabel, squeegee::SqueegeeLabelWidget>("Typo");
