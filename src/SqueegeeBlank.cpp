#include "plugin.hpp"
#include "Swatches.hpp"
#include "History.hpp"

// Squeegee Blank — an empty panel for filling gaps in a patch.
//
//   * flat, borderless background from the shared crayon palette, or split
//     diagonally corner to corner into a background and a foreground triangle
//   * either colour can be transparent, showing the rack behind the panel
//   * no logo, no text, no ports: the whole panel drags the module
//   * freely resizable by dragging the right edge, 1 HP .. BLANK_MAX_HP


namespace squeegee {


/** Width presets/reach of the blank panel, in HP. */
static const int BLANK_DEFAULT_HP = 8;
static const int BLANK_MIN_HP = 1;
static const int BLANK_MAX_HP = 300;


/* ----------------------------------------------------------------- module */

struct SqueegeeBlank : Module {
	/** Panel width in HP. */
	int widthHP = BLANK_DEFAULT_HP;
	int bgId = findSwatch(0x531b93);   // Eggplant
	int fgId = findSwatch(0xff2f92);   // Strawberry
	bool bgTransparent = false;
	bool fgTransparent = false;

	/** How the panel is filled. The diagonal runs corner to corner whatever the
	width; the background is the triangle above it, the foreground the one below. */
	enum Fill {
		FILL_SOLID,
		/** Diagonal from the top-left to the bottom-right corner. */
		FILL_DIAGONAL_LEFT,
		/** Diagonal from the top-right to the bottom-left corner. */
		FILL_DIAGONAL_RIGHT,
		NUM_FILLS
	};
	int fillId = FILL_SOLID;

	SqueegeeBlank() {
		config(0, 0, 0, 0);
	}

	static float widthPx(int hp) {
		return clampInt(hp, BLANK_MIN_HP, BLANK_MAX_HP) * (float) RACK_GRID_WIDTH;
	}

	NVGcolor bgColor() const {
		return swatchColor(bgId);
	}

	NVGcolor fgColor() const {
		return swatchColor(fgId);
	}

	bool split() const {
		return fillId != FILL_SOLID;
	}

	/** Transparency rules: a solid panel is never transparent, and a split one
	has at most one transparent triangle. `keepForeground` says which one wins
	when both are set. */
	void enforceTransparency(bool keepForeground = false) {
		if (!split()) {
			bgTransparent = false;
			fgTransparent = false;
		}
		else if (bgTransparent && fgTransparent) {
			if (keepForeground)
				bgTransparent = false;
			else
				fgTransparent = false;
		}
	}

	/** Swaps the two colours, transparency included. */
	void flipColours() {
		std::swap(bgId, fgId);
		std::swap(bgTransparent, fgTransparent);
	}

	/** True when some of the panel shows the rack through. */
	bool seeThrough() const {
		return bgTransparent || (split() && fgTransparent);
	}

	json_t* dataToJson() override {
		json_t* rootJ = json_object();
		json_object_set_new(rootJ, "widthHP", json_integer(widthHP));
		json_object_set_new(rootJ, "bgHex", json_string(hexString(bgId).c_str()));
		json_object_set_new(rootJ, "fgHex", json_string(hexString(fgId).c_str()));
		json_object_set_new(rootJ, "bgTransparent", json_boolean(bgTransparent));
		json_object_set_new(rootJ, "fgTransparent", json_boolean(fgTransparent));
		json_object_set_new(rootJ, "fill", json_integer(fillId));
		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		json_t* widthJ = json_object_get(rootJ, "widthHP");
		if (widthJ)
			widthHP = clampInt((int) json_integer_value(widthJ), BLANK_MIN_HP, BLANK_MAX_HP);

		// Older files stored a palette index; current files store the colour.
		json_t* bgHexJ = json_object_get(rootJ, "bgHex");
		json_t* bgJ = json_object_get(rootJ, "bg");
		if (json_is_string(bgHexJ))
			bgId = findSwatch(parseHex(json_string_value(bgHexJ)));
		else if (bgJ)
			bgId = findSwatch(LEGACY_SWATCHES[clampInt((int) json_integer_value(bgJ), 0, 7)]);

		json_t* fgHexJ = json_object_get(rootJ, "fgHex");
		if (json_is_string(fgHexJ))
			fgId = findSwatch(parseHex(json_string_value(fgHexJ)));
		json_t* bgTransparentJ = json_object_get(rootJ, "bgTransparent");
		if (bgTransparentJ)
			bgTransparent = json_boolean_value(bgTransparentJ);
		json_t* fgTransparentJ = json_object_get(rootJ, "fgTransparent");
		if (fgTransparentJ)
			fgTransparent = json_boolean_value(fgTransparentJ);
		json_t* fillJ = json_object_get(rootJ, "fill");
		if (fillJ)
			fillId = clampInt((int) json_integer_value(fillJ), 0, NUM_FILLS - 1);
		enforceTransparency();
	}
};


/* ------------------------------------------------------- resize handle --
 * Dragging the right edge changes the panel width; the left edge stays put.
 * Invisible — it only grabs the pointer.
 */

struct SqueegeeBlankResizeHandle : widget::OpaqueWidget {
	/** True for the left edge (grows leftwards), false for the right edge. */
	bool leftEdge = false;
	SqueegeeBlank* module = nullptr;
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
			undo.reset(new UndoStep(module, "resize Blank", true));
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

		// Absolute offset from the press: holding still changes nothing.
		float dx = APP->scene->rack->getMousePos().x - startMouseX;
		float wantPx = leftEdge ? startWidth - dx : startWidth + dx;
		int hp = clampInt((int) std::lround(wantPx / RACK_GRID_WIDTH), BLANK_MIN_HP, BLANK_MAX_HP);
		float px = hp * RACK_GRID_WIDTH;
		if (std::fabs(px - mw->box.size.x) < 0.5f)
			return;

		if (leftEdge) {
			// Keep the right edge where it is and move the panel's origin.
			float rightEdge = mw->box.pos.x + mw->box.size.x;
			mw->box.size.x = px;
			mw->box.pos.x = rightEdge - px;
		}
		else {
			mw->box.size.x = px;
		}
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

struct SqueegeeBlankWidget : ModuleWidget {
	/** Width of each invisible resize strip. Blank has no text to click, so the
	strips are wide; on a narrow panel each takes at most a quarter of it, so the
	middle half still moves the module. */
	static constexpr float HANDLE_W = 12.f;

	SqueegeeBlankResizeHandle* leftHandle = nullptr;
	SqueegeeBlankResizeHandle* rightHandle = nullptr;

	SqueegeeBlankWidget(SqueegeeBlank* module) {
		setModule(module);

		int hp = module ? module->widthHP : BLANK_DEFAULT_HP;
		box.size = Vec(SqueegeeBlank::widthPx(hp), RACK_GRID_HEIGHT);

		leftHandle = new SqueegeeBlankResizeHandle;
		leftHandle->leftEdge = true;
		leftHandle->module = module;
		leftHandle->mw = this;
		addChild(leftHandle);

		rightHandle = new SqueegeeBlankResizeHandle;
		rightHandle->leftEdge = false;
		rightHandle->module = module;
		rightHandle->mw = this;
		addChild(rightHandle);

		layout();
	}

	void layout() {
		float w = std::min(HANDLE_W, box.size.x * 0.25f);
		float h = box.size.y;
		if (leftHandle) {
			leftHandle->box.pos = Vec(0.f, 0.f);
			leftHandle->box.size = Vec(w, h);
		}
		if (rightHandle) {
			rightHandle->box.pos = Vec(std::max(box.size.x - w, 0.f), 0.f);
			rightHandle->box.size = Vec(w, h);
		}
	}

	void step() override {
		SqueegeeBlank* m = getModule<SqueegeeBlank>();
		if (m) {
			float w = SqueegeeBlank::widthPx(m->widthHP);
			if (std::fabs(box.size.x - w) > 0.5f) {
				box.size.x = w;
				if (APP->scene && APP->scene->rack)
					APP->scene->rack->setModulePosForce(this, box.pos);
			}
		}
		layout();
		ModuleWidget::step();
	}

	/** Path of one half of a split panel: the background triangle above the
	diagonal (`upper`) or the foreground triangle below it. The diagonal always
	runs corner to corner, so its angle follows the panel width. */
	void triangle(NVGcontext* vg, int fillId, bool upper) {
		float w = box.size.x, h = box.size.y;
		if (fillId == SqueegeeBlank::FILL_DIAGONAL_LEFT) {
			// Diagonal from top-left to bottom-right.
			nvgMoveTo(vg, 0.f, 0.f);
			nvgLineTo(vg, w, h);
			nvgLineTo(vg, upper ? w : 0.f, upper ? 0.f : h);
		}
		else {
			// Diagonal from top-right to bottom-left.
			nvgMoveTo(vg, w, 0.f);
			nvgLineTo(vg, 0.f, h);
			nvgLineTo(vg, upper ? 0.f : w, upper ? 0.f : h);
		}
		nvgClosePath(vg);
	}

	void draw(const DrawArgs& args) override {
		SqueegeeBlank* m = getModule<SqueegeeBlank>();
		if (!m) {
			// Module browser preview: Rack builds the widget with a NULL module.
			static SqueegeeBlank* preview = new SqueegeeBlank;
			m = preview;
		}
		NVGcontext* vg = args.vg;
		float w = box.size.x, h = box.size.y;
		bool bg = !m->bgTransparent;
		bool fg = m->split() && !m->fgTransparent;

		if (bg && (fg || !m->split())) {
			// Whole panel in the background colour; an opaque foreground triangle
			// then goes on top, so the two colours meet without a seam.
			nvgBeginPath(vg);
			nvgRect(vg, 0.f, 0.f, w, h);
			nvgFillColor(vg, m->bgColor());
			nvgFill(vg);
		}
		else if (bg) {
			// Transparent foreground: only the background triangle.
			nvgBeginPath(vg);
			triangle(vg, m->fillId, true);
			nvgFillColor(vg, m->bgColor());
			nvgFill(vg);
		}
		if (fg) {
			nvgBeginPath(vg);
			triangle(vg, m->fillId, false);
			nvgFillColor(vg, m->fgColor());
			nvgFill(vg);
		}

		ModuleWidget::draw(args);
	}

	/** Rack draws a soft shadow under every module (layer -1). Under a panel
	that is partly see-through it would darken the rack, so it is left out. */
	void drawLayer(const DrawArgs& args, int layer) override {
		SqueegeeBlank* m = getModule<SqueegeeBlank>();
		if (layer == -1 && m && m->seeThrough())
			return;
		ModuleWidget::drawLayer(args, layer);
	}

	void appendContextMenu(ui::Menu* menu) override {
		SqueegeeBlank* m = getModule<SqueegeeBlank>();
		if (!m)
			return;

		menu->addChild(new ui::MenuSeparator);

		// Fill: one colour, or two triangles split corner to corner
		menu->addChild(createIndexSubmenuItem(
			"Fill",
			{"Solid", "Diagonal from top left", "Diagonal from top right"},
			[=]() { return (size_t) m->fillId; },
			[=](size_t i) { undoable(m, "set Blank fill", [=]() { m->fillId = (int) i; m->enforceTransparency(); }); }
		));

		// Colours — the whole crayon box, in palette order. Picking a colour also
		// switches transparency off: a colour you cannot see is no use.
		auto colourMenu = [=](const char* title, bool foreground) {
			int id = foreground ? m->fgId : m->bgId;
			bool transparent = foreground ? m->fgTransparent : m->bgTransparent;
			ui::MenuItem* sub = createSubmenuItem(title, transparent ? "Transparent" : swatchName(id), [=](ui::Menu* menu) {
				for (int i = 0; i < NUM_SWATCHES; i++) {
					ui::ColorDotMenuItem* item = createCheckMenuItem<ui::ColorDotMenuItem>(swatchName(i), "",
						[=]() {
							return foreground ? (!m->fgTransparent && m->fgId == i)
							                  : (!m->bgTransparent && m->bgId == i);
						},
						[=]() {
							undoable(m, foreground ? "set Blank foreground" : "set Blank colour", [=]() {
								if (foreground) { m->fgId = i; m->fgTransparent = false; }
								else { m->bgId = i; m->bgTransparent = false; }
							});
						}
					);
					item->color = swatchColor(i);
					menu->addChild(item);
				}
			});
			return sub;
		};
		menu->addChild(colourMenu("Background", false));
		ui::MenuItem* fgItem = colourMenu("Foreground", true);
		fgItem->disabled = !m->split();
		menu->addChild(fgItem);

		// Transparency, kept apart from the colours. Only a split panel can be
		// transparent, and only one of its triangles at a time.
		ui::MenuItem* bgTransparentItem = createCheckMenuItem("Transparent background", "", [=]() { return m->bgTransparent; },
			[=]() { undoable(m, "switch Blank transparent background", [=]() {
				m->bgTransparent = !m->bgTransparent;
				m->enforceTransparency(false);
			}); });
		bgTransparentItem->disabled = !m->split();
		menu->addChild(bgTransparentItem);
		ui::MenuItem* fgTransparentItem = createCheckMenuItem("Transparent foreground", "", [=]() { return m->fgTransparent; },
			[=]() { undoable(m, "switch Blank transparent foreground", [=]() {
				m->fgTransparent = !m->fgTransparent;
				m->enforceTransparency(true);
			}); });
		fgTransparentItem->disabled = !m->split();
		menu->addChild(fgTransparentItem);

		menu->addChild(createMenuItem("Flip colours", "", [=]() {
			undoable(m, "flip Blank colours", [=]() { m->flipColours(); });
		}));

		// This Blank's colours onto the other Blanks (and Typos) in the patch.
		// A transparent triangle copied onto a Blank clears the other triangle's
		// transparency there, so it never ends up with both.
		menu->addChild(new ui::MenuSeparator);
		auto onlyOne = [](const char* copied, const char* other) {
			return [=](json_t* data) {
				// Only Blanks have the rule; a Typo (no "fill") is left alone.
				if (json_object_get(data, "fill") && json_is_true(json_object_get(data, copied)))
					json_object_set_new(data, other, json_false());
			};
		};
		struct CopyItem {
			const char* label;
			std::vector<Model*> models;
			std::vector<const char*> keys;
			std::function<void(json_t*)> adjust;
		};
		std::vector<CopyItem> copyItems = {
			{"Make other Blank modules the same background", {modelSqueegeeBlank},
				{"bgHex", "bgTransparent"}, onlyOne("bgTransparent", "fgTransparent")},
			{"Make other Blank & Typo modules the same background", {modelSqueegeeBlank, modelSqueegeeLabel},
				{"bgHex", "bgTransparent"}, onlyOne("bgTransparent", "fgTransparent")},
			{"Make other Blank modules the same foreground", {modelSqueegeeBlank},
				{"fgHex", "fgTransparent"}, onlyOne("fgTransparent", "bgTransparent")},
			// Typo's foreground is its text colour, which cannot be transparent.
			{"Make other Blank & Typo modules the same foreground", {modelSqueegeeBlank, modelSqueegeeLabel},
				{"fgHex", "fgTransparent"}, onlyOne("fgTransparent", "bgTransparent")},
		};
		for (const CopyItem& c : copyItems) {
			std::string label = c.label;
			std::vector<Model*> models = c.models;
			std::vector<const char*> keys = c.keys;
			std::function<void(json_t*)> adjust = c.adjust;
			ui::MenuItem* item = createMenuItem(label, "", [=]() {
				copySettingsToOthers(m, models, keys, undoName(label), adjust);
			});
			item->disabled = otherModules(m, models).empty();
			menu->addChild(item);
		}
	}
};

constexpr float SqueegeeBlankWidget::HANDLE_W;


} // namespace squeegee


Model* modelSqueegeeBlank = createModel<squeegee::SqueegeeBlank, squeegee::SqueegeeBlankWidget>("Blank");
