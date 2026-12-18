// Gamepad Gates — expander with one output per Gamepad button, plus one-finger and
// two-finger touch (TOUCH 1F / 2F, never both at once).
// Placed directly next to a Gamepad module (either side), it outputs
//   Gate mode:    10 V while the button is on (momentary: while held, toggle: while on)
//   Trigger mode: a 1 ms 10 V pulse on every change of the button's state (on and off)
// The mode is set for the whole module and can be overridden per output (right-click a jack).
// Each output can also be inverted there: 10 V at rest, 0 V while on (or for the pulse).
// The Gamepad module sends its button states every engine tick through Rack's expander
// message double buffer (Module::Expander::producerMessage / requestMessageFlip).

#include "PanelKit.hpp"
#include "Ranges.hpp"


struct GamepadGates : Module, panelkit::Painted {
	enum ParamId {
		PARAMS_LEN
	};
	enum InputId {
		INPUTS_LEN
	};
	enum OutputId {
		GATE_OUTPUT,  // indexed by gpad::Button
		OUTPUTS_LEN = GATE_OUTPUT + DS_GATE_N
	};
	enum LightId {
		LIGHTS_LEN
	};

	GamepadGatesMessage messages[2][2] = {};  // [left, right][producer, consumer]

	bool triggerMode = false;  // saved: module default
	int mode[DS_GATE_N];       // saved: per output, -1 = module default, 0 = gate, 1 = trigger
	bool invert[DS_GATE_N] = {};  // saved: per output, 10 V at rest and 0 V when on

	bool synced = false;
	uint32_t seen[DS_GATE_N] = {};
	dsp::PulseGenerator pulse[DS_GATE_N];
	std::atomic<bool> linked{false};

	GamepadGates() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		for (int b = 0; b < DS_GATE_N; b++) {
			configOutput(GATE_OUTPUT + b, dsButtonName(b));
			mode[b] = -1;
		}
		leftExpander.producerMessage = &messages[0][0];
		leftExpander.consumerMessage = &messages[0][1];
		rightExpander.producerMessage = &messages[1][0];
		rightExpander.consumerMessage = &messages[1][1];
	}

	void onReset() override {
		triggerMode = false;
		for (int b = 0; b < DS_GATE_N; b++) {
			mode[b] = -1;
			invert[b] = false;
		}
	}

	bool isTrigger(int b) {
		return mode[b] < 0 ? triggerMode : mode[b] == 1;
	}

	/** The Gamepad module next to us (left preferred) and the buffer it fills, or NULL. */
	const GamepadGatesMessage* source() {
		Module* l = leftExpander.module;
		if (l && l->model == modelGamepad)
			return l->isBypassed() ? NULL : (const GamepadGatesMessage*) leftExpander.consumerMessage;
		Module* r = rightExpander.module;
		if (r && r->model == modelGamepad)
			return r->isBypassed() ? NULL : (const GamepadGatesMessage*) rightExpander.consumerMessage;
		return NULL;
	}

	void process(const ProcessArgs& args) override {
		const GamepadGatesMessage* msg = source();
		if (!msg || !msg->valid) {
			linked = false;
			synced = false;
			for (int b = 0; b < DS_GATE_N; b++) {
				pulse[b].reset();
				outputs[GATE_OUTPUT + b].setVoltage(invert[b] ? 10.f : 0.f);
			}
			return;
		}
		linked = true;
		if (!synced) {
			// Just attached: take over the counters, don't fire for the history.
			for (int b = 0; b < DS_GATE_N; b++)
				seen[b] = msg->changes[b];
			synced = true;
		}
		for (int b = 0; b < DS_GATE_N; b++) {
			if (msg->changes[b] != seen[b]) {
				seen[b] = msg->changes[b];
				pulse[b].trigger(1e-3f);
			}
			bool high = pulse[b].process(args.sampleTime);
			if (!isTrigger(b))
				high = msg->gate[b];
			outputs[GATE_OUTPUT + b].setVoltage(high != invert[b] ? 10.f : 0.f);
		}
	}

	json_t* dataToJson() override {
		json_t* rootJ = json_object();
		json_object_set_new(rootJ, "trigger", json_boolean(triggerMode));
		json_t* modeJ = json_array();
		for (int b = 0; b < DS_GATE_N; b++)
			json_array_append_new(modeJ, json_integer(mode[b]));
		json_object_set_new(rootJ, "mode", modeJ);
		json_object_set_new(rootJ, "invert", ranges::boolsToJson(invert, DS_GATE_N));
		coloursToJson(rootJ);
		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		coloursFromJson(rootJ);
		if (json_t* j = json_object_get(rootJ, "trigger"))
			triggerMode = json_boolean_value(j);
		json_t* modeJ = json_object_get(rootJ, "mode");
		for (int b = 0; b < DS_GATE_N; b++) {
			if (json_t* j = json_array_get(modeJ, b))
				mode[b] = clamp((int) json_integer_value(j), -1, 1);
		}
		ranges::boolsFromJson(json_object_get(rootJ, "invert"), invert, DS_GATE_N);
	}
};


namespace {

// Layout in px, taken from the Figma design ("Gamepad Gates"):
// shoulder row, Create/Options, d-pad and face buttons as crosses, PS/Mute with L3/R3.
// Panel 18 HP = 270 px, centre CX.
const float CX = 135.f;
struct Spot {
	int button;
	float x, y;      // jack centre
	float lx, ly;    // label anchor
	int align;       // label alignment (horizontal)
};
const int C = NVG_ALIGN_CENTER, L = NVG_ALIGN_LEFT, R = NVG_ALIGN_RIGHT;
const Spot SPOTS[DS_GATE_N] = {
	{gpad::BTN_L1, 38.15f, 64.96f, 38.15f, 44.88f, C},
	{gpad::BTN_TOUCH1, 94.84f, 64.96f, 94.84f, 44.88f, C},
	{gpad::BTN_PAD, CX, 64.96f, CX, 44.88f, C},
	{gpad::BTN_TOUCH2, 175.16f, 64.96f, 175.16f, 44.88f, C},
	{gpad::BTN_R1, 231.85f, 64.96f, 231.85f, 44.88f, C},
	{gpad::BTN_CREATE, 94.84f, 120.18f, 94.84f, 140.55f, C},
	{gpad::BTN_OPTIONS, 175.16f, 120.18f, 175.16f, 140.55f, C},
	{gpad::BTN_UP, 71.22f, 190.16f, 71.22f, 169.78f, C},
	{gpad::BTN_DOWN, 71.22f, 235.63f, 71.22f, 256.f, C},
	{gpad::BTN_LEFT, 47.89f, 212.89f, 32.36f, 212.89f, R},
	{gpad::BTN_RIGHT, 94.55f, 212.89f, 110.65f, 212.89f, L},
	{gpad::BTN_TRIANGLE, 198.78f, 190.16f, 198.78f, 169.78f, C},
	{gpad::BTN_CROSS, 198.78f, 235.63f, 198.78f, 256.f, C},
	{gpad::BTN_SQUARE, 175.45f, 212.89f, 155.08f, 212.89f, C},
	{gpad::BTN_CIRCLE, 222.11f, 212.89f, 242.48f, 212.89f, C},
	{gpad::BTN_PS, CX, 293.21f, CX, 274.61f, C},
	{gpad::BTN_MUTE, CX, 323.92f, CX, 343.11f, C},
	{gpad::BTN_L3, 94.84f, 308.56f, 94.84f, 328.35f, C},
	{gpad::BTN_R3, 175.16f, 308.56f, 175.16f, 328.35f, C},
};
const char* const LABELS[gpad::BTN_N] = {
	"", "", "", "", "L1", "R1", "L3", "R3", "UP", "DOWN", "LEFT", "RIGHT",
	"CREATE", "OPTIONS", "PS", "MUTE", "CLICK", "T1F", "T2F"};
const float LABEL = 9.f;   // lettering size

/** Face button symbols as shapes, about the size of the lettering. */
void symbol(NVGcontext* vg, int b, float cx, float cy) {
	nvgSave(vg);
	nvgTranslate(vg, cx, cy);
	nvgScale(vg, LABEL / 6.f, LABEL / 6.f);
	cx = cy = 0.f;
	nvgBeginPath(vg);
	switch (b) {
		case gpad::BTN_TRIANGLE:
			nvgMoveTo(vg, cx, cy - 2.5f);
			nvgLineTo(vg, cx + 2.7f, cy + 2.1f);
			nvgLineTo(vg, cx - 2.7f, cy + 2.1f);
			nvgClosePath(vg);
			break;
		case gpad::BTN_CIRCLE:
			nvgCircle(vg, cx, cy, 2.5f);
			break;
		case gpad::BTN_CROSS:
			nvgMoveTo(vg, cx - 2.2f, cy - 2.2f);
			nvgLineTo(vg, cx + 2.2f, cy + 2.2f);
			nvgMoveTo(vg, cx + 2.2f, cy - 2.2f);
			nvgLineTo(vg, cx - 2.2f, cy + 2.2f);
			break;
		case gpad::BTN_SQUARE:
			nvgRect(vg, cx - 2.3f, cy - 2.3f, 4.6f, 4.6f);
			break;
	}
	nvgLineJoin(vg, NVG_MITER);
	nvgStrokeWidth(vg, 0.8f);
	nvgStroke(vg);
	nvgRestore(vg);
}

/** Static panel artwork: title and labels (drawn into the panel's framebuffer). */
void paintGates(NVGcontext* vg, NVGcolor bg, NVGcolor fg) {
	nvgFillColor(vg, fg);
	panelkit::text(vg, true, 14.f, CX, 17.72f, "Gamepad Gates");
	NVGcolor ink = panelkit::ink(bg);
	nvgFillColor(vg, ink);
	nvgStrokeColor(vg, ink);
	for (const Spot& s : SPOTS) {
		if (LABELS[s.button][0])
			panelkit::text(vg, false, LABEL, s.lx, s.ly, LABELS[s.button], s.align | NVG_ALIGN_MIDDLE);
		else
			symbol(vg, s.button, s.lx, s.ly);
	}
}

/** Outputs switched to triggers get a small mark at the top right of the jack. */
struct TriggerMarks : widget::TransparentWidget {
	GamepadGates* module = NULL;

	void draw(const DrawArgs& args) override {
		if (!module)
			return;
		NVGcontext* vg = args.vg;
		nvgFillColor(vg, panelkit::ink(panelkit::bgColor(module)));
		for (const Spot& s : SPOTS) {
			if (!module->isTrigger(s.button))
				continue;
			float x = s.x + 15.6f, y = s.y - 9.4f;
			nvgBeginPath(vg);
			nvgMoveTo(vg, x - 2.5f, y + 2.5f);
			nvgLineTo(vg, x, y - 2.5f);
			nvgLineTo(vg, x + 2.5f, y + 2.5f);
			nvgClosePath(vg);
			nvgFill(vg);
		}
	}
};

void appendModeMenu(ui::Menu* menu, GamepadGates* module, int b) {
	menu->addChild(createCheckMenuItem(std::string("Module default (") + (module->triggerMode ? "trigger" : "gate") + ")", "",
		[=]() { return module->mode[b] < 0; },
		[=]() { module->mode[b] = -1; }));
	menu->addChild(createCheckMenuItem("Gate (10 V while the button is on)", "",
		[=]() { return module->mode[b] == 0; },
		[=]() { module->mode[b] = 0; }));
	menu->addChild(createCheckMenuItem("Trigger (1 ms on every change)", "",
		[=]() { return module->mode[b] == 1; },
		[=]() { module->mode[b] = 1; }));
}

/** Output jack with Invert and its own gate/trigger choice in the right-click menu. */
struct GatePort : ThemedPJ301MPort {
	void appendContextMenu(ui::Menu* menu) override {
		GamepadGates* module = dynamic_cast<GamepadGates*>(this->module);
		if (!module)
			return;
		int b = portId - GamepadGates::GATE_OUTPUT;
		ranges::appendInvertItem(menu, &module->invert[b], true);
		menu->addChild(new ui::MenuSeparator);
		menu->addChild(createMenuLabel("This output"));
		appendModeMenu(menu, module, b);
	}
};

} // namespace


struct GamepadGatesWidget : ModuleWidget {
	panelkit::Art* art = NULL;

	GamepadGatesWidget(GamepadGates* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/GamepadGates.svg")));
		art = panelkit::installArt(this, paintGates);

		// Screws on the right only: the left edge joins the Gamepad module.
		addChild(createWidget<ThemedScrew>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ThemedScrew>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		TriggerMarks* marks = createWidget<TriggerMarks>(Vec(0, 0));
		marks->box.size = box.size;
		marks->module = module;
		addChild(marks);

		for (const Spot& s : SPOTS)
			addOutput(createOutputCentered<GatePort>(Vec(s.x, s.y), module, GamepadGates::GATE_OUTPUT + s.button));
	}

	void step() override {
		ModuleWidget::step();
		panelkit::updateArt(this, art);
	}

	void appendContextMenu(Menu* menu) override {
		GamepadGates* module = getModule<GamepadGates>();
		if (!module)
			return;
		menu->addChild(new MenuSeparator);
		panelkit::appendColourMenu(menu, module, dsFamily());

		menu->addChild(new MenuSeparator);
		menu->addChild(createMenuLabel("Module default"));
		menu->addChild(createCheckMenuItem("Gate (10 V while the button is on)", "",
			[=]() { return !module->triggerMode; },
			[=]() { module->triggerMode = false; }));
		menu->addChild(createCheckMenuItem("Trigger (1 ms on every change)", "",
			[=]() { return module->triggerMode; },
			[=]() { module->triggerMode = true; }));
		menu->addChild(new MenuSeparator);
		menu->addChild(createMenuItem("Set every output to the module default", "", [=]() {
			for (int b = 0; b < DS_GATE_N; b++) module->mode[b] = -1;
		}));
		menu->addChild(createMenuLabel("Single outputs: right-click a jack"));
	}
};


Model* modelGamepadGates = createModel<GamepadGates, GamepadGatesWidget>("GamepadGates");
