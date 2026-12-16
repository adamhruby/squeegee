// DualSense Feedback — expander that drives the controller: rumble, adaptive triggers,
// lightbar, player LEDs and the Mute LED. It can sit anywhere in the row of DualSense
// panels (next to DualSense or next to its Gates) and talks to the controller the
// DualSense module follows. Values are sent by the HID thread (DsHid.cpp), at most every
// 8 ms over USB and 16 ms over Bluetooth.
//
// Every knob has a CV input next to it that adds to it. Each CV input has the usual range
// choice (Ranges.hpp): the range's span covers the knob's whole travel, and with a bipolar
// range 0 V adds nothing. The trigger and rumble CVs have an attenuverter, at 0 by default: turn
// it up (or down, for the inverse) to let a patched CV in.

#include "PanelKit.hpp"
#include "Ranges.hpp"
#include "DsHid.hpp"

namespace {

enum Effect { RESIST, CLICK, VIBRATE, EFFECT_N };

} // namespace


struct DualSenseFeedback : Module, panelkit::Painted {
	enum ParamId {
		ENUMS(MODE_PARAM, 2),    // effect of L2, R2: 3-way switch
		ENUMS(START_PARAM, 2),
		ENUMS(FORCE_PARAM, 2),
		ENUMS(RATE_PARAM, 2),
		ENUMS(RUMBLE_PARAM, 2),  // heavy (left motor), light (right motor)
		LEVEL_PARAM,
		ENUMS(START_ATT_PARAM, 2),   // attenuverters of the CV inputs
		ENUMS(FORCE_ATT_PARAM, 2),
		ENUMS(RATE_ATT_PARAM, 2),
		ENUMS(RUMBLE_ATT_PARAM, 2),
		PARAMS_LEN
	};
	enum InputId {
		ENUMS(START_INPUT, 2),
		ENUMS(FORCE_INPUT, 2),
		ENUMS(RATE_INPUT, 2),
		ENUMS(RUMBLE_INPUT, 2),
		ENUMS(RGB_INPUT, 3),
		LEDS_INPUT,
		MUTE_INPUT,
		LEVEL_INPUT,
		INPUTS_LEN
	};
	enum OutputId {
		OUTPUTS_LEN
	};
	enum LightId {
		LIGHTS_LEN
	};
	enum LightbarSource { LIGHTBAR_FG, LIGHTBAR_BG };

	// Saved
	bool flashOnMap = true;
	int lightbarSource = LIGHTBAR_FG;  // lightbar colour while R, G and B are all unpatched
	int inRange = 0;                   // module default CV range, index into ranges::RANGES
	int inputRange[INPUTS_LEN];        // per input: -1 = module default
	bool invertIn[INPUTS_LEN];         // per input: mirrored within its range (MUTE: gate inverted)

	// Shown on the panel (UI thread reads, engine thread writes)
	std::atomic<uint32_t> shownRgb{0};
	std::atomic<int> shownLeds{0};
	std::atomic<bool> shownMute{false};
	std::atomic<float> shownRumble[2] = {{0.f}, {0.f}};  // heavy, light: 0..1
	std::atomic<bool> linked{false};

	dsp::ClockDivider divider;
	int slot = -1;  // the slot we drive, -1 none
	ds::Output last = {};
	bool haveLast = false;

	DualSenseFeedback() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		const char* side[2] = {"L2", "R2"};
		for (int t = 0; t < 2; t++) {
			std::string n = side[t];
			configSwitch(MODE_PARAM + t, 0.f, EFFECT_N - 1, RESIST, n + " effect", {"Resist", "Click", "Vibrate"});
			configParam(START_PARAM + t, 0.f, 1.f, 0.f, n + " start", "%", 0.f, 100.f)->description =
				"Where along the trigger's travel the effect begins.";
			configParam(FORCE_PARAM + t, 0.f, 1.f, 0.f, n + " force", "%", 0.f, 100.f)->description =
				"Strength of the resistance, click or vibration. 0 = no effect.";
			configParam(RATE_PARAM + t, 0.f, 1.f, 0.2f, n + " vibration rate", " Hz", 0.f, 195.f, 5.f)->description =
				"Vibrate only: 5 to 200 Hz.";
			configInput(START_INPUT + t, n + " start CV");
			configInput(FORCE_INPUT + t, n + " force CV");
			configInput(RATE_INPUT + t, n + " rate CV");
			configParam(START_ATT_PARAM + t, -1.f, 1.f, 0.f, n + " start CV amount", "%", 0.f, 100.f);
			configParam(FORCE_ATT_PARAM + t, -1.f, 1.f, 0.f, n + " force CV amount", "%", 0.f, 100.f);
			configParam(RATE_ATT_PARAM + t, -1.f, 1.f, 0.f, n + " rate CV amount", "%", 0.f, 100.f);
		}
		configParam(RUMBLE_PARAM + 0, 0.f, 1.f, 0.f, "Heavy rumble (left motor)", "%", 0.f, 100.f);
		configParam(RUMBLE_PARAM + 1, 0.f, 1.f, 0.f, "Light rumble (right motor)", "%", 0.f, 100.f);
		configInput(RUMBLE_INPUT + 0, "Heavy rumble CV");
		configInput(RUMBLE_INPUT + 1, "Light rumble CV");
		configParam(RUMBLE_ATT_PARAM + 0, -1.f, 1.f, 0.f, "Heavy rumble CV amount", "%", 0.f, 100.f);
		configParam(RUMBLE_ATT_PARAM + 1, -1.f, 1.f, 0.f, "Light rumble CV amount", "%", 0.f, 100.f);
		configParam(LEVEL_PARAM, 0.f, 1.f, 1.f, "Lightbar level", "%", 0.f, 100.f);
		configInput(LEVEL_INPUT, "Lightbar level CV");
		const char* rgb[3] = {"red", "green", "blue"};
		for (int c = 0; c < 3; c++)
			configInput(RGB_INPUT + c, std::string("Lightbar ") + rgb[c])->description =
				"With R, G and B all unpatched the lightbar shows the panel colour picked in the menu. "
				"Once any of them is patched, the unpatched channels are 0.";
		configInput(LEDS_INPUT, "Player LEDs")->description = "The range lights 0 to 5 LEDs from the left.";
		configInput(MUTE_INPUT, "Mute LED (gate)");
		for (int i = 0; i < INPUTS_LEN; i++) {
			inputRange[i] = -1;
			invertIn[i] = false;
		}
		divider.setDivision(64);
	}

	~DualSenseFeedback() {
		release();
	}

	void release() {
		if (slot >= 0)
			ds::releaseOutput(slot);
		slot = -1;
		haveLast = false;
	}

	void onBypass(const BypassEvent& e) override {
		release();
	}

	void onReset() override {
		flashOnMap = true;
		lightbarSource = LIGHTBAR_FG;
		inRange = 0;
		for (int i = 0; i < INPUTS_LEN; i++) {
			inputRange[i] = -1;
			invertIn[i] = false;
		}
	}

	static bool hasRange(int input) {
		return input != MUTE_INPUT;
	}

	const ranges::Range& range(int input, bool moduleDefault = false) {
		int r = moduleDefault ? -1 : inputRange[input];
		return ranges::get(r < 0 ? inRange : r);
	}

	/** The input's voltage, mirrored within its range if the input is inverted. */
	float voltage(int input) {
		float v = inputs[input].getVoltage();
		if (!invertIn[input])
			return v;
		return hasRange(input) ? ranges::flip(v, range(input)) : ranges::flipGate(v);
	}

	/** Patched input as 0..1 over its range (absolute inputs: R, G, B, LEDS). */
	float unit(int input) {
		const ranges::Range& r = range(input);
		return clamp((voltage(input) - r.lo) / (r.hi - r.lo), 0.f, 1.f);
	}

	/** Knob plus its CV (times its attenuverter, if any): the range's span covers the knob's
	travel; bipolar ranges centre on 0 V. */
	float knob(int param, int input, int att = -1) {
		ParamQuantity* pq = paramQuantities[param];
		float v = params[param].getValue();
		if (inputs[input].isConnected()) {
			const ranges::Range& r = range(input);
			float n = (voltage(input) - r.lo) / (r.hi - r.lo);
			if (r.bipolar())
				n -= 0.5f;
			if (att >= 0)
				n *= params[att].getValue();
			v += n * (pq->getMaxValue() - pq->getMinValue());
		}
		return clamp(v, pq->getMinValue(), pq->getMaxValue());
	}

	/** Adaptive trigger effect bytes (formats as documented by the DualSense community). */
	void triggerEffect(int t, uint8_t* out) {
		std::memset(out, 0, 11);
		float force = knob(FORCE_PARAM + t, FORCE_INPUT + t, FORCE_ATT_PARAM + t);
		float start = knob(START_PARAM + t, START_INPUT + t, START_ATT_PARAM + t);
		int effect = clamp((int) std::round(params[MODE_PARAM + t].getValue()), 0, EFFECT_N - 1);
		if (force < 0.01f) {
			out[0] = 0x05;  // off
			return;
		}
		int strength = 1 + (int) std::round(force * 7.f);  // 1..8
		if (effect == CLICK) {
			// "Weapon": resistance from the start zone that gives way at the end zone.
			int a = 2 + (int) std::round(start * 4.f);  // 2..6
			int b = a + 2;
			uint16_t zones = (1 << a) | (1 << b);
			out[0] = 0x25;
			out[1] = zones & 0xff;
			out[2] = zones >> 8;
			out[3] = strength - 1;
			return;
		}
		int zone = (int) std::round(start * 9.f);  // 0..9
		uint16_t zones = 0;
		uint32_t forces = 0;
		for (int i = zone; i < 10; i++) {
			zones |= 1 << i;
			forces |= (uint32_t) (strength - 1) << (3 * i);
		}
		out[0] = (effect == VIBRATE) ? 0x26 : 0x21;
		out[1] = zones & 0xff;
		out[2] = zones >> 8;
		out[3] = forces & 0xff;
		out[4] = (forces >> 8) & 0xff;
		out[5] = (forces >> 16) & 0xff;
		out[6] = (forces >> 24) & 0xff;
		if (effect == VIBRATE) {
			float hz = 5.f + knob(RATE_PARAM + t, RATE_INPUT + t, RATE_ATT_PARAM + t) * 195.f;
			out[9] = (uint8_t) clamp((int) std::round(hz), 1, 255);
		}
	}

	void process(const ProcessArgs& args) override {
		if (!divider.process())
			return;

		Module* ds = dsFind(this);
		int want = ds ? dsSlot(ds) : -1;
		linked = (ds != NULL);
		if (want != slot) {
			release();
			slot = want;
		}

		ds::Output o = {};
		for (int t = 0; t < 2; t++)
			triggerEffect(t, o.trigger[t]);
		float rumble[2];
		for (int m = 0; m < 2; m++) {
			rumble[m] = knob(RUMBLE_PARAM + m, RUMBLE_INPUT + m, RUMBLE_ATT_PARAM + m);
			shownRumble[m] = rumble[m];
		}
		o.rumbleHeavy = (uint8_t) std::round(rumble[0] * 255.f);
		o.rumbleLight = (uint8_t) std::round(rumble[1] * 255.f);

		// Lightbar: with nothing in R, G or B it shows the chosen panel colour. Once any of
		// them is patched the panel colour is gone: patched channels come from CV, the others are 0.
		bool anyRgb = false;
		for (int c = 0; c < 3; c++)
			anyRgb |= inputs[RGB_INPUT + c].isConnected();
		float rgb[3] = {0.f, 0.f, 0.f};
		if (anyRgb) {
			for (int c = 0; c < 3; c++) {
				if (inputs[RGB_INPUT + c].isConnected())
					rgb[c] = unit(RGB_INPUT + c);
			}
		}
		else {
			NVGcolor base = (lightbarSource == LIGHTBAR_BG) ? panelkit::bgColor(this) : panelkit::fgColor(this);
			rgb[0] = base.r;
			rgb[1] = base.g;
			rgb[2] = base.b;
		}
		float level = knob(LEVEL_PARAM, LEVEL_INPUT);
		bool blink;
		if (flashOnMap && ds && dsMapWaiting(ds, &blink))
			level = blink ? 1.f : 0.f;
		o.r = (uint8_t) std::round(rgb[0] * level * 255.f);
		o.g = (uint8_t) std::round(rgb[1] * level * 255.f);
		o.b = (uint8_t) std::round(rgb[2] * level * 255.f);

		int leds = 0;
		if (inputs[LEDS_INPUT].isConnected())
			leds = (int) std::round(unit(LEDS_INPUT) * 5.f);
		o.playerLeds = (uint8_t) ((1 << leds) - 1);
		bool mute = inputs[MUTE_INPUT].isConnected() && voltage(MUTE_INPUT) >= 1.f;
		o.muteLed = mute ? 1 : 0;

		shownRgb = ((uint32_t) o.r << 16) | ((uint32_t) o.g << 8) | o.b;
		shownLeds = leds;
		shownMute = mute;

		if (slot < 0)
			return;
		if (haveLast && std::memcmp(&o, &last, sizeof(o)) == 0)
			return;
		last = o;
		haveLast = true;
		ds::write(slot, o);
	}

	json_t* dataToJson() override {
		json_t* rootJ = json_object();
		json_object_set_new(rootJ, "flashOnMap", json_boolean(flashOnMap));
		json_object_set_new(rootJ, "lightbar", json_string(lightbarSource == LIGHTBAR_BG ? "background" : "foreground"));
		json_object_set_new(rootJ, "inRange", json_integer(inRange));
		json_t* rangeJ = json_array();
		for (int i = 0; i < INPUTS_LEN; i++)
			json_array_append_new(rangeJ, json_integer(inputRange[i]));
		json_object_set_new(rootJ, "inputRange", rangeJ);
		json_object_set_new(rootJ, "invertIn", ranges::boolsToJson(invertIn, INPUTS_LEN));
		coloursToJson(rootJ);
		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		coloursFromJson(rootJ);
		if (json_t* j = json_object_get(rootJ, "flashOnMap"))
			flashOnMap = json_boolean_value(j);
		if (json_t* j = json_object_get(rootJ, "lightbar"))
			lightbarSource = (std::string(json_string_value(j)) == "background") ? LIGHTBAR_BG : LIGHTBAR_FG;
		if (json_t* j = json_object_get(rootJ, "inRange"))
			inRange = clamp((int) json_integer_value(j), 0, ranges::RANGE_N - 1);
		json_t* rangeJ = json_object_get(rootJ, "inputRange");
		for (int i = 0; i < INPUTS_LEN; i++) {
			if (json_t* j = json_array_get(rangeJ, i))
				inputRange[i] = clamp((int) json_integer_value(j), -1, ranges::RANGE_N - 1);
		}
		ranges::boolsFromJson(json_object_get(rootJ, "invertIn"), invertIn, INPUTS_LEN);
	}
};


namespace {

// Layout in px from the Figma design (RANDOM / Dualsense, "DualSense Feedback"), 18 HP =
// 270 px, centre CX. Left half: L2 and the heavy (left) motor, right half: R2 and the light
// (right) motor; lightbar, LEDs and Mute at the bottom.
const float CX = 135.f;
const float COL[2][3] = {{36.f, 70.f, 104.f}, {166.f, 200.f, 234.f}};  // 34 px apart
const float LABEL = 9.f;                    // lettering size
const float HEAD_Y = 40.f;                  // L2, R2
const float MODE_Y = 56.f, MODE_LABEL_Y = 71.f;  // switch with RESIST, VIBRATE beside it; CLICK below
const float MODE_HALF_W = 14.2f, MODE_GAP = 4.f; // half the switch width; gap to the side labels
const float KNOB_LABEL_Y = 92.f, KNOB_Y = 110.f, KNOB_JACK_Y = 142.f;
const float ATT_Y = 167.65f;                 // attenuverters under the CV jacks
const float RULE_Y0 = 39.75f, RULE_Y1 = 173.9f; // centre rule between L2 and R2
const float RUMBLE_LABEL_Y = 201.59f, RUMBLE_Y = 219.59f;  // RUMBLE MOTORS, HEAVY, LIGHT; knobs and jacks
const float RUMBLE_ATT_Y = 238.1f;           // attenuverters between knob and jack (Figma 234.74; Rack's Trimpot is bigger)
const float MOTOR_DX = 25.f, MOTOR_W = 40.f, MOTOR_H = 18.f;  // motor meters at CX -/+ MOTOR_DX
const float BAR_LABEL_Y = 264.f, BAR_Y = 274.f; // lightbar heading and preview strip
const float BAR_W = 84.f;
const float RGB_DX = 30.f;
const float LIGHT_LABEL_Y = 285.f, LIGHT_Y = 303.f, PREVIEW_Y = 323.f;
const float LEVEL_Y = 335.f;                // LEVEL label (under R), knob (G), CV jack (B)

void paintFeedback(NVGcontext* vg, NVGcolor bg, NVGcolor fg) {
	using panelkit::text;
	nvgFillColor(vg, fg);
	text(vg, true, 14.f, CX, 17.72f, "DualSense Feedback");
	nvgStrokeColor(vg, panelkit::ruleColor(bg));
	nvgStrokeWidth(vg, 1.2f);
	nvgLineCap(vg, NVG_ROUND);
	nvgBeginPath(vg);
	nvgMoveTo(vg, CX, RULE_Y0);
	nvgLineTo(vg, CX, RULE_Y1);
	nvgStroke(vg);

	nvgFillColor(vg, panelkit::ink(bg));
	const char* head[2] = {"L2", "R2"};
	const char* mode[3] = {"RESIST", "CLICK", "VIBRATE"};
	const char* knob[3] = {"START", "FORCE", "RATE"};
	for (int t = 0; t < 2; t++) {
		text(vg, true, LABEL, COL[t][1], HEAD_Y, head[t]);
		float sx = COL[t][1];
		text(vg, false, LABEL, sx - MODE_HALF_W - MODE_GAP, MODE_Y, mode[0], NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
		text(vg, false, LABEL, sx, MODE_LABEL_Y, mode[1]);
		text(vg, false, LABEL, sx + MODE_HALF_W + MODE_GAP, MODE_Y, mode[2], NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
		for (int i = 0; i < 3; i++)
			text(vg, false, LABEL, COL[t][i], KNOB_LABEL_Y, knob[i]);
	}
	text(vg, true, LABEL, CX, RUMBLE_LABEL_Y, "RUMBLE MOTORS");
	text(vg, false, LABEL, (COL[0][0] + COL[0][1]) / 2, RUMBLE_LABEL_Y, "HEAVY");
	text(vg, false, LABEL, (COL[1][1] + COL[1][2]) / 2, RUMBLE_LABEL_Y, "LIGHT");
	text(vg, true, LABEL, CX, BAR_LABEL_Y, "LIGHTBAR");
	const char* rgb[3] = {"R", "G", "B"};
	for (int c = 0; c < 3; c++)
		text(vg, true, LABEL, CX + (c - 1) * RGB_DX, LIGHT_LABEL_Y, rgb[c]);
	text(vg, true, LABEL, COL[0][0], LIGHT_LABEL_Y, "LEDS");
	text(vg, true, LABEL, COL[1][2], LIGHT_LABEL_Y, "MUTE");
	text(vg, false, LABEL, CX - RGB_DX, LEVEL_Y, "LEVEL");
}

void appendLightbarMenu(ui::Menu* menu, DualSenseFeedback* module) {
	menu->addChild(createCheckMenuItem("Make lightbar Foreground colour", "",
		[=]() { return module->lightbarSource == DualSenseFeedback::LIGHTBAR_FG; },
		[=]() { module->lightbarSource = DualSenseFeedback::LIGHTBAR_FG; }));
	menu->addChild(createCheckMenuItem("Make lightbar Background colour", "",
		[=]() { return module->lightbarSource == DualSenseFeedback::LIGHTBAR_BG; },
		[=]() { module->lightbarSource = DualSenseFeedback::LIGHTBAR_BG; }));
	menu->addChild(createMenuLabel("Patched R, G, B follow their CV"));
	menu->addChild(createBoolPtrMenuItem("Lightbar flashes while MAP waits", "", &module->flashOnMap));
}

/** What the controller shows: the player LEDs and the Mute LED. */
struct Preview : widget::TransparentWidget {
	DualSenseFeedback* module = NULL;

	void drawLayer(const DrawArgs& args, int layer) override {
		if (layer != 1)
			return;
		NVGcontext* vg = args.vg;
		NVGcolor ink = panelkit::ink(panelkit::bgColor(module));
		NVGcolor dim = ink;
		dim.a *= 0.25f;
		int leds = module ? (int) module->shownLeds : 0;
		bool mute = module && module->shownMute;
		for (int i = 0; i < 5; i++) {
			nvgBeginPath(vg);
			nvgCircle(vg, COL[0][0] + (i - 2) * 5.f, PREVIEW_Y, 1.4f);
			nvgFillColor(vg, i < leds ? ink : dim);
			nvgFill(vg);
		}
		nvgBeginPath(vg);
		nvgRoundedRect(vg, COL[1][2] - 5.f, PREVIEW_Y - 1.4f, 10.f, 2.8f, 1.4f);
		nvgFillColor(vg, mute ? ink : dim);
		nvgFill(vg);

		// Motor meters: heavy left, light right, filled from the bottom
		for (int m = 0; m < 2; m++) {
			float x = CX + (m ? MOTOR_DX : -MOTOR_DX) - MOTOR_W / 2, y = RUMBLE_Y - MOTOR_H / 2;
			nvgBeginPath(vg);
			nvgRoundedRect(vg, x + 0.4f, y + 0.4f, MOTOR_W - 0.8f, MOTOR_H - 0.8f, 2.f);
			nvgStrokeColor(vg, dim);
			nvgStrokeWidth(vg, 0.8f);
			nvgStroke(vg);
			float level = module ? (float) module->shownRumble[m] : (m ? 0.2f : 0.6f);
			float h = level * (MOTOR_H - 2.f);
			if (h > 0.2f) {
				nvgBeginPath(vg);
				nvgRoundedRect(vg, x + 1.f, y + MOTOR_H - 1.f - h, MOTOR_W - 2.f, h, std::min(1.2f, h / 2));
				nvgFillColor(vg, ink);
				nvgFill(vg);
			}
		}
	}
};

/** The lightbar strip: shows the lightbar's colour; right-click picks its panel colour. */
struct LightbarStrip : widget::OpaqueWidget {
	DualSenseFeedback* module = NULL;
	const float h = 4.f;  // drawn height; the box is taller for an easier right-click

	void drawLayer(const DrawArgs& args, int layer) override {
		if (layer != 1)
			return;
		NVGcontext* vg = args.vg;
		NVGcolor col;
		if (module) {
			uint32_t rgb = module->shownRgb;
			col = nvgRGB((rgb >> 16) & 0xff, (rgb >> 8) & 0xff, rgb & 0xff);
		}
		else
			col = panelkit::fgColor(NULL);
		NVGcolor dim = panelkit::ink(panelkit::bgColor(module));
		dim.a *= 0.25f;
		float y = (box.size.y - h) / 2;
		nvgBeginPath(vg);
		nvgRoundedRect(vg, 0, y, box.size.x, h, h / 2);
		nvgFillColor(vg, col);
		nvgFill(vg);
		nvgStrokeColor(vg, dim);
		nvgStrokeWidth(vg, 0.8f);
		nvgStroke(vg);
	}

	void onButton(const ButtonEvent& e) override {
		if (e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_RIGHT && module) {
			e.consume(this);
			ui::Menu* menu = createMenu();
			menu->addChild(createMenuLabel("Lightbar"));
			appendLightbarMenu(menu, module);
		}
	}
};

/** Input with Invert and (CV inputs) its own range in the right-click menu. */
struct RangePort : ThemedPJ301MPort {
	void appendContextMenu(ui::Menu* menu) override {
		DualSenseFeedback* module = dynamic_cast<DualSenseFeedback*>(this->module);
		if (!module)
			return;
		ranges::appendInvertItem(menu, &module->invertIn[portId], false);
		if (!DualSenseFeedback::hasRange(portId))
			return;
		menu->addChild(new ui::MenuSeparator);
		menu->addChild(createMenuLabel("Voltage range"));
		ranges::appendJackMenu(menu, &module->inputRange[portId], module->range(portId, true).name);
	}
};

} // namespace


struct DualSenseFeedbackWidget : ModuleWidget {
	panelkit::Art* art = NULL;

	DualSenseFeedbackWidget(DualSenseFeedback* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/DualSenseFeedback.svg")));
		art = panelkit::installArt(this, paintFeedback);

		addChild(createWidget<ThemedScrew>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ThemedScrew>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		using F = DualSenseFeedback;
		auto in = [&](float x, float y, int id) {
			addInput(createInputCentered<RangePort>(Vec(x, y), module, id));
		};
		auto knob = [&](float x, float y, int id) {
			addParam(createParamCentered<RoundSmallBlackKnob>(Vec(x, y), module, id));
		};
		auto att = [&](float x, float y, int id) {
			addParam(createParamCentered<Trimpot>(Vec(x, y), module, id));
		};
		for (int t = 0; t < 2; t++) {
			att(COL[t][0], ATT_Y, F::START_ATT_PARAM + t);
			att(COL[t][1], ATT_Y, F::FORCE_ATT_PARAM + t);
			att(COL[t][2], ATT_Y, F::RATE_ATT_PARAM + t);
			addParam(createParamCentered<CKSSThreeHorizontal>(Vec(COL[t][1], MODE_Y), module, F::MODE_PARAM + t));
			const int knobs[3] = {F::START_PARAM + t, F::FORCE_PARAM + t, F::RATE_PARAM + t};
			const int jacks[3] = {F::START_INPUT + t, F::FORCE_INPUT + t, F::RATE_INPUT + t};
			for (int i = 0; i < 3; i++) {
				knob(COL[t][i], KNOB_Y, knobs[i]);
				in(COL[t][i], KNOB_JACK_Y, jacks[i]);
			}
		}
		// Rumble: knob outside, jack inside, as the heavy motor sits left and the light one right
		knob(COL[0][0], RUMBLE_Y, F::RUMBLE_PARAM + 0);
		in(COL[0][1], RUMBLE_Y, F::RUMBLE_INPUT + 0);
		in(COL[1][1], RUMBLE_Y, F::RUMBLE_INPUT + 1);
		knob(COL[1][2], RUMBLE_Y, F::RUMBLE_PARAM + 1);
		att((COL[0][0] + COL[0][1]) / 2, RUMBLE_ATT_Y, F::RUMBLE_ATT_PARAM + 0);
		att((COL[1][1] + COL[1][2]) / 2, RUMBLE_ATT_Y, F::RUMBLE_ATT_PARAM + 1);

		LightbarStrip* strip = createWidget<LightbarStrip>(Vec(CX - BAR_W / 2, BAR_Y - 5.f));
		strip->box.size = Vec(BAR_W, 10.f);
		strip->module = module;
		addChild(strip);

		for (int c = 0; c < 3; c++)
			in(CX + (c - 1) * RGB_DX, LIGHT_Y, F::RGB_INPUT + c);
		in(COL[0][0], LIGHT_Y, F::LEDS_INPUT);
		in(COL[1][2], LIGHT_Y, F::MUTE_INPUT);
		knob(CX, LEVEL_Y, F::LEVEL_PARAM);
		in(CX + RGB_DX, LEVEL_Y, F::LEVEL_INPUT);

		Preview* preview = createWidget<Preview>(Vec(0, 0));
		preview->box.size = box.size;
		preview->module = module;
		addChild(preview);
	}

	void step() override {
		ModuleWidget::step();
		panelkit::updateArt(this, art);
	}

	void appendContextMenu(Menu* menu) override {
		DualSenseFeedback* module = getModule<DualSenseFeedback>();
		if (!module)
			return;
		menu->addChild(new MenuSeparator);
		if (!module->linked)
			menu->addChild(createMenuLabel("Not linked: place next to DualSense or its Gates"));
		panelkit::appendColourMenu(menu, module, dsFamily());

		menu->addChild(new MenuSeparator);
		appendLightbarMenu(menu, module);

		menu->addChild(new MenuSeparator);
		menu->addChild(createSubmenuItem("CV input range", ranges::get(module->inRange).name, [=](Menu* menu) {
			menu->addChild(createMenuLabel("Module default"));
			for (int r = 0; r < ranges::RANGE_N; r++) {
				menu->addChild(createCheckMenuItem(ranges::RANGES[r].name, "",
					[=]() { return module->inRange == r; },
					[=]() { module->inRange = r; }));
			}
			menu->addChild(new MenuSeparator);
			menu->addChild(createMenuItem("Set every input to the module default", "", [=]() {
				for (int i = 0; i < DualSenseFeedback::INPUTS_LEN; i++) module->inputRange[i] = -1;
			}));
			menu->addChild(createMenuLabel("Single inputs: right-click a jack"));
		}));
	}
};


Model* modelDualSenseFeedback = createModel<DualSenseFeedback, DualSenseFeedbackWidget>("DualSenseFeedback");
