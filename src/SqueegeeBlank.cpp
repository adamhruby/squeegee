#include "plugin.hpp"
#include "Swatches.hpp"
#include "History.hpp"

// Squeegee Blank — an empty panel for filling gaps in a patch.
//
//   * flat, borderless background from the shared crayon palette
//   * no logo, no text, no ports: the whole panel drags the module
//   * freely resizable by dragging the right edge, 1 HP .. BLANK_MAX_HP


namespace squeegee {


/** Width presets/reach of the blank panel, in HP. */
static const int BLANK_DEFAULT_HP = 8;
static const int BLANK_MIN_HP = 1;
static const int BLANK_MAX_HP = 100;


/* ----------------------------------------------------------------- module */

struct SqueegeeBlank : Module {
	/** Panel width in HP. */
	int widthHP = BLANK_DEFAULT_HP;
	int bgId = findSwatch(0x531b93);   // Eggplant

	SqueegeeBlank() {
		config(0, 0, 0, 0);
	}

	static float widthPx(int hp) {
		return clampInt(hp, BLANK_MIN_HP, BLANK_MAX_HP) * (float) RACK_GRID_WIDTH;
	}

	NVGcolor bgColor() const {
		return swatchColor(bgId);
	}

	json_t* dataToJson() override {
		json_t* rootJ = json_object();
		json_object_set_new(rootJ, "widthHP", json_integer(widthHP));
		json_object_set_new(rootJ, "bgHex", json_string(hexString(bgId).c_str()));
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

	void draw(const DrawArgs& args) override {
		SqueegeeBlank* m = getModule<SqueegeeBlank>();
		if (!m) {
			// Module browser preview: Rack builds the widget with a NULL module.
			static SqueegeeBlank* preview = new SqueegeeBlank;
			m = preview;
		}
		NVGcontext* vg = args.vg;

		nvgBeginPath(vg);
		nvgRect(vg, 0.f, 0.f, box.size.x, box.size.y);
		nvgFillColor(vg, m->bgColor());
		nvgFill(vg);

		ModuleWidget::draw(args);
	}

	void appendContextMenu(ui::Menu* menu) override {
		SqueegeeBlank* m = getModule<SqueegeeBlank>();
		if (!m)
			return;

		menu->addChild(new ui::MenuSeparator);

		// Background colour — the whole crayon box, in palette order
		menu->addChild(createSubmenuItem("Background", swatchName(m->bgId), [=](ui::Menu* menu) {
			for (int i = 0; i < NUM_SWATCHES; i++) {
				ui::ColorDotMenuItem* item = createCheckMenuItem<ui::ColorDotMenuItem>(swatchName(i), "",
					[=]() { return m->bgId == i; },
					[=]() { undoable(m, "set Blank colour", [=]() { m->bgId = i; }); }
				);
				item->color = swatchColor(i);
				menu->addChild(item);
			}
		}));

		// This Blank's background onto the other Blanks (and Typos) in the patch
		menu->addChild(new ui::MenuSeparator);
		struct CopyItem {
			const char* label;
			std::vector<Model*> models;
		};
		std::vector<CopyItem> copyItems = {
			{"Make other Blank modules the same background", {modelSqueegeeBlank}},
			{"Make other Blank & Typo modules the same background", {modelSqueegeeBlank, modelSqueegeeLabel}},
		};
		for (const CopyItem& c : copyItems) {
			std::string label = c.label;
			std::vector<Model*> models = c.models;
			ui::MenuItem* item = createMenuItem(label, "", [=]() {
				copySettingsToOthers(m, models, {"bgHex"}, undoName(label));
			});
			item->disabled = otherModules(m, models).empty();
			menu->addChild(item);
		}
	}
};

constexpr float SqueegeeBlankWidget::HANDLE_W;


} // namespace squeegee


Model* modelSqueegeeBlank = createModel<squeegee::SqueegeeBlank, squeegee::SqueegeeBlankWidget>("Blank");
