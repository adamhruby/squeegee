// DualSense — maps a Sony DualSense (PS5) controller to any parameter in the patch,
// with CV outputs for the axes. Gates for the buttons come from the DualSense Gates expander.
//
// Mapping works like the APC mini module (and VCV MIDI-Map): every control owns an engine
// ParamHandle; learning a target uses APP->scene->rack->touchedParam (the last parameter
// clicked). The controller is read directly over HID (DsHid.cpp), no MIDI in between.
//
// Each hardware control has a panel param: the controller writes it when it changes, the
// mouse can move it too, and the module writes the mapped target only when the panel
// param moves (so the target stays editable with the mouse).

#include "DualSenseFamily.hpp"
#include "DsHid.hpp"
#include "PanelKit.hpp"
#include "Ranges.hpp"
#include <atomic>
#include <cctype>


namespace {

// Axes, in control id order
enum Axis {
	AX_LX, AX_LY, AX_RX, AX_RY, AX_L2, AX_R2, AX_T1X, AX_T1Y, AX_T2X, AX_T2Y,
	AXIS_N
};
enum AxisKind { STICK, TRIGGER, TOUCH };

const int BUTTON_ID = AXIS_N;             // first button control id
const int CONTROL_N = AXIS_N + ds::BTN_N;  // 29
const int PANEL_BUTTON_N = ds::BTN_TOUCH1;  // buttons with a panel button (not the fingers)

const char* const AXIS_NAMES[AXIS_N] = {
	"Left stick X", "Left stick Y", "Right stick X", "Right stick Y", "L2", "R2",
	"Touch 1F X", "Touch 1F Y", "Touch 2F X", "Touch 2F Y"};
const char* const BUTTON_NAMES[ds::BTN_N] = {
	"Cross", "Circle", "Square", "Triangle", "L1", "R1", "L3", "R3",
	"D-pad up", "D-pad down", "D-pad left", "D-pad right", "Create", "Options", "PS", "Mute",
	"Touchpad click", "Touch 1F", "Touch 2F"};

const float DEADZONES[] = {0.f, 0.04f, 0.08f, 0.12f, 0.16f};
const int DEADZONE_N = sizeof(DEADZONES) / sizeof(DEADZONES[0]);

using ranges::Range;
using ranges::RANGES;
using ranges::RANGE_N;
/** One more choice for the module default only: sticks -5..+5 V, everything else 0..10 V. */
const int RANGE_MIXED = RANGE_N;
const char* const RANGE_MIXED_NAME = "0 to 10 V, sticks -5 to +5 V";

const char* moduleRangeName(int r) {
	return r == RANGE_MIXED ? RANGE_MIXED_NAME : RANGES[r].name;
}

/** A first finger waits this long for a second one before it counts as a one-finger touch,
so a two-finger touch never starts with a blip on the 1F outputs and gate. */
const float TOUCH_SETTLE = 0.03f;

/** Touchpad as a mouse: pointer points per touchpad unit (1920 units across) at a slow finger,
for Slow, Normal, Fast. A faster finger moves the pointer further, like a laptop trackpad. */
const float POINTER_SPEEDS[3] = {0.25f, 0.4f, 0.65f};

AxisKind axisKind(int a) {
	if (a <= AX_RY)
		return STICK;
	if (a <= AX_R2)
		return TRIGGER;
	return TOUCH;
}

bool isAxis(int id) {
	return id >= 0 && id < AXIS_N;
}

bool isBipolar(int a) {
	return axisKind(a) != TRIGGER;
}

std::string controlName(int id) {
	if (isAxis(id))
		return AXIS_NAMES[id];
	if (id >= BUTTON_ID && id < CONTROL_N)
		return BUTTON_NAMES[id - BUTTON_ID];
	return "";
}

/** Lowercase hex digits only, so "34-6F-3F-..." and "346f3f..." compare equal. */
std::string normSerial(const std::string& s) {
	std::string out;
	for (char c : s) {
		if (std::isxdigit((unsigned char) c))
			out += (char) std::tolower((unsigned char) c);
	}
	return out;
}

} // namespace

std::string dsButtonName(int button) {
	if (button < 0 || button >= ds::BTN_N)
		return "";
	return BUTTON_NAMES[button];
}


struct DualSense : Module, panelkit::Painted {
	enum ParamId {
		CTRL_PARAM,  // one per control, indexed by control id
		MAP_PARAM = CTRL_PARAM + CONTROL_N,
		PARAMS_LEN
	};
	enum InputId {
		INPUTS_LEN
	};
	enum OutputId {
		AXIS_OUTPUT,
		OUTPUTS_LEN = AXIS_OUTPUT + AXIS_N
	};
	enum LightId {
		BUTTON_LIGHT,  // panel buttons, indexed by ds::Button
		MAP_LIGHT = BUTTON_LIGHT + PANEL_BUTTON_N,
		LIGHTS_LEN
	};
	enum LearnState {
		LEARN_OFF,
		LEARN_CONTROL,  // MAP pressed: waiting for a control
		LEARN_PARAM     // control chosen: waiting for a parameter to be touched
	};

	ParamHandle paramHandles[CONTROL_N];

	// Settings (saved)
	bool toggle[ds::BTN_N];
	bool latch[ds::BTN_N];      // on/off of unmapped buttons
	bool invert[AXIS_N];
	bool relative[AXIS_N];
	bool smooth;                // smooth target writes (absolute axes)
	bool smoothOut;             // smooth the CV outputs
	int deadzone;               // index into DEADZONES
	int outRange;               // module default for the CV outputs: index into RANGES, or RANGE_MIXED
	int axisRange[AXIS_N];      // per output: -1 = module default, else index into RANGES
	bool invertOut[AXIS_N];     // per output: mirrored within its range (not the mapping's Invert)
	bool showIndicators;
	enum TouchpadMode { TOUCHPAD_CV, TOUCHPAD_MOUSE, TOUCHPAD_HOLD };
	int touchpadMode;           // CV: outputs and mappings; MOUSE: moves Rack's mouse pointer;
	                            // HOLD: MOUSE while cursorButton is held, CV otherwise
	int cursorButton;           // HOLD: the button; it is taken for this and fires nothing else
	int pointerSpeed;           // MOUSE: index into POINTER_SPEEDS
	std::string wantSerial;     // UI thread only: the controller this module follows

	// Device (set by the widget on the UI thread)
	std::atomic<int> slot{-1};

	// Learning (shared by engine and UI thread)
	std::atomic<int> learnState{LEARN_OFF};
	std::atomic<int> learningId{-1};
	std::atomic<int> learnSerial{0};
	std::atomic<int> lastTouched{-1};
	std::atomic<bool> blinkOn{false};
	std::atomic<bool> fingerShown[2];
	std::atomic<bool> connected{false};

	// Engine-thread state
	bool hwDown[ds::BTN_N] = {};
	bool panelDown[ds::BTN_N] = {};
	bool held[ds::BTN_N] = {};
	bool swallow[ds::BTN_N] = {};
	bool mapDown = false;
	bool hadDevice = false;
	uint32_t lastReports = 0;
	float hwLast[AXIS_N] = {};
	float axisLast[AXIS_N];
	float relPrev[AXIS_N] = {};
	bool axisDirty[AXIS_N] = {};
	bool filterReady[AXIS_N] = {};
	dsp::ExponentialFilter filter[AXIS_N];
	float learnRef[AXIS_N] = {};
	bool fingerWas[2] = {};
	bool fingerLearn[2] = {};   // a touch gate is waiting to be picked by MAP on release
	enum Gesture { G_NONE, G_WAIT, G_ONE, G_TWO };
	int gesture = G_NONE;
	float gestureT = 0.f;
	float singleX = 0.f, singleY = 0.f;  // last one-finger position
	int prevLearn = LEARN_OFF;
	float outValue[AXIS_N] = {};
	uint32_t latchChanges[ds::BTN_N] = {};
	float blinkPhase = 0.f;
	bool firstTick = true;
	dsp::ClockDivider divider;

	DualSense() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		for (int a = 0; a < AXIS_N; a++) {
			if (isBipolar(a))
				configParam(CTRL_PARAM + a, -1.f, 1.f, 0.f, AXIS_NAMES[a], "%", 0.f, 100.f);
			else
				configParam(CTRL_PARAM + a, 0.f, 1.f, 0.f, AXIS_NAMES[a], "%", 0.f, 100.f);
			configOutput(AXIS_OUTPUT + a, AXIS_NAMES[a]);
		}
		for (int b = 0; b < ds::BTN_N; b++)
			configButton(CTRL_PARAM + BUTTON_ID + b, BUTTON_NAMES[b]);
		configButton(MAP_PARAM, "Map")->description =
			"Order matters: 1. press MAP, 2. move a stick, trigger or finger on the touchpad, or "
			"press a button (on the controller or on this panel), tap the touchpad with one or two "
			"fingers for a touch gate, 3. click the target parameter on another module. "
			"Press MAP again, or the same button again, to cancel.";

		for (int id = 0; id < CONTROL_N; id++) {
			paramHandles[id].color = nvgRGB(0x23, 0x40, 0xff);
			paramHandles[id].text = "DualSense " + controlName(id);
			APP->engine->addParamHandle(&paramHandles[id]);
		}
		for (int a = 0; a < AXIS_N; a++) {
			filter[a].setTau(1 / 30.f);
			axisLast[a] = 0.f;
		}
		fingerShown[0] = false;
		fingerShown[1] = false;
		divider.setDivision(32);
		onReset();
		ds::acquire();
	}

	~DualSense() {
		for (int id = 0; id < CONTROL_N; id++)
			APP->engine->removeParamHandle(&paramHandles[id]);
		ds::release();
	}

	void onReset() override {
		for (int b = 0; b < ds::BTN_N; b++) {
			toggle[b] = false;
			latch[b] = false;
		}
		for (int a = 0; a < AXIS_N; a++) {
			invert[a] = false;
			relative[a] = false;
		}
		smooth = true;
		smoothOut = true;
		deadzone = 2;
		outRange = RANGE_MIXED;
		for (int a = 0; a < AXIS_N; a++) {
			axisRange[a] = -1;
			invertOut[a] = false;
		}
		showIndicators = true;
		touchpadMode = TOUCHPAD_CV;
		cursorButton = ds::BTN_CREATE;
		pointerSpeed = 1;
		learnState = LEARN_OFF;
		learningId = -1;
		lastTouched = -1;
		// NoLock: Engine::resetModule() already holds the engine lock, and in the constructor
		// no handle points anywhere yet.
		for (int id = 0; id < CONTROL_N; id++)
			APP->engine->updateParamHandle_NoLock(&paramHandles[id], -1, 0, true);
	}

	// ---------------------------------------------------------------- targets

	ParamQuantity* target(int id) {
		Module* m = paramHandles[id].module;
		if (!m)
			return NULL;
		int paramId = paramHandles[id].paramId;
		if (paramId < 0 || paramId >= (int) m->paramQuantities.size())
			return NULL;
		ParamQuantity* pq = m->paramQuantities[paramId];
		if (!pq || !pq->isBounded())
			return NULL;
		return pq;
	}

	bool isOn(int b) {
		ParamQuantity* pq = target(BUTTON_ID + b);
		if (pq)
			return pq->getScaledValue() > 0.5f;
		return latch[b];
	}

	void setLatch(int b, bool on) {
		if (latch[b] == on)
			return;
		latch[b] = on;
		latchChanges[b]++;
	}

	void setButton(int b, bool on) {
		setLatch(b, on);
		ParamQuantity* pq = target(BUTTON_ID + b);
		if (pq)
			APP->engine->setParamValue(pq->module, pq->paramId, on ? pq->getMaxValue() : pq->getMinValue());
	}

	// ---------------------------------------------------------------- learning

	/** UI thread: "Map to a parameter..." from a context menu. */
	void startLearn(int id) {
		learningId = id;
		learnState = LEARN_PARAM;
		learnSerial++;
	}

	void cancelLearn() {
		learnState = LEARN_OFF;
		learningId = -1;
	}

	/** UI thread: a parameter was touched while learning. */
	void learnParam(int id, int64_t moduleId, int paramId) {
		if (id < 0 || id >= CONTROL_N)
			return;
		APP->engine->updateParamHandle(&paramHandles[id], moduleId, paramId, true);
		if (isAxis(id))
			filterReady[id] = false;
		cancelLearn();
		lastTouched = id;
	}

	void clearMap(int id) {
		if (learningId == id)
			cancelLearn();
		APP->engine->updateParamHandle(&paramHandles[id], -1, 0, true);
	}

	void clearAllMaps() {
		cancelLearn();
		for (int id = 0; id < CONTROL_N; id++)
			APP->engine->updateParamHandle(&paramHandles[id], -1, 0, true);
	}

	/** Engine thread: a control was pressed/moved while MAP was waiting for one. */
	void pickControl(int id) {
		learningId = id;
		lastTouched = id;
		learnState = LEARN_PARAM;
		learnSerial++;
	}

	// ---------------------------------------------------------------- buttons

	void press(int b) {
		int id = BUTTON_ID + b;
		bool finger = (b == ds::BTN_TOUCH1 || b == ds::BTN_TOUCH2);
		if (learnState == LEARN_CONTROL) {
			// A touch picks its gate only on release, and only if it didn't move far
			// enough to pick a touch axis meanwhile (learnAxes).
			if (finger) {
				fingerLearn[b - ds::BTN_TOUCH1] = true;
				return;
			}
			pickControl(id);
			swallow[b] = true;
			return;
		}
		if (learnState == LEARN_PARAM && learningId == id) {
			cancelLearn();
			swallow[b] = true;
			return;
		}
		lastTouched = id;
		held[b] = true;
		if (toggle[b])
			setButton(b, !isOn(b));
		else
			setButton(b, true);
	}

	void release(int b) {
		if (b == ds::BTN_TOUCH1 || b == ds::BTN_TOUCH2) {
			bool& pending = fingerLearn[b - ds::BTN_TOUCH1];
			if (pending) {
				pending = false;
				if (learnState == LEARN_CONTROL) {
					pickControl(BUTTON_ID + b);
					swallow[b] = false;
				}
				return;
			}
		}
		if (swallow[b]) {
			swallow[b] = false;
			return;
		}
		if (!held[b])
			return;
		held[b] = false;
		if (!toggle[b])
			setButton(b, false);
	}

	void setDown(int b, bool* source, bool down) {
		bool before = hwDown[b] || panelDown[b];
		source[b] = down;
		bool after = hwDown[b] || panelDown[b];
		if (after && !before)
			press(b);
		else if (!after && before)
			release(b);
	}

	bool fingerDown(int f) {
		int b = ds::BTN_TOUCH1 + f;
		return hwDown[b] || panelDown[b];
	}

	// ---------------------------------------------------------------- controller

	void setHwAxis(int a, float v) {
		if (v == hwLast[a])
			return;
		hwLast[a] = v;
		params[CTRL_PARAM + a].setValue(v);
	}

	/** Touchpad as gestures: 1F = exactly one finger (its position), 2F = two fingers (the
	point between them). They never run together: a second finger ends the one-finger touch
	(its outputs hold), and after a two-finger touch 1F waits until every finger is lifted. */
	void updateTouch(const ds::State& st, float dt) {
		int n = 0;
		for (int f = 0; f < 2; f++) {
			if (!st.touch[f].down)
				continue;
			n++;
			singleX = clamp(st.touch[f].x / (ds::TOUCH_W - 1.f), 0.f, 1.f) * 2.f - 1.f;
			singleY = 1.f - clamp(st.touch[f].y / (ds::TOUCH_H - 1.f), 0.f, 1.f) * 2.f;
		}
		switch (gesture) {
			case G_NONE:
				if (n == 2)
					gesture = G_TWO;
				else if (n == 1) {
					gesture = G_WAIT;
					gestureT = 0.f;
				}
				break;
			case G_WAIT:
				gestureT += dt;
				if (n == 2)
					gesture = G_TWO;
				else if (n == 0 || gestureT >= TOUCH_SETTLE)
					gesture = G_ONE;  // n == 0: a tap shorter than the wait, 1F for one tick
				break;
			case G_ONE:
				if (n == 2)
					gesture = G_TWO;
				else if (n == 0)
					gesture = G_NONE;
				break;
			case G_TWO:
				if (n == 0)
					gesture = G_NONE;
				break;
		}
		if (gesture == G_ONE) {
			setHwAxis(AX_T1X, singleX);
			setHwAxis(AX_T1Y, singleY);
		}
		if (gesture == G_TWO && n == 2) {
			float x = (st.touch[0].x + st.touch[1].x) * 0.5f;
			float y = (st.touch[0].y + st.touch[1].y) * 0.5f;
			setHwAxis(AX_T2X, clamp(x / (ds::TOUCH_W - 1.f), 0.f, 1.f) * 2.f - 1.f);
			setHwAxis(AX_T2Y, 1.f - clamp(y / (ds::TOUCH_H - 1.f), 0.f, 1.f) * 2.f);
		}
		setDown(ds::BTN_TOUCH1, hwDown, gesture == G_ONE);
		// 2F is on only while both fingers touch (a finger put back after lifting restarts it,
		// so relative mode doesn't jump), but 1F stays off until every finger is up.
		setDown(ds::BTN_TOUCH2, hwDown, gesture == G_TWO && n == 2);
	}

	/** Any thread: the touchpad moves the mouse pointer now (buttons: ds::State::buttons). */
	bool cursorOn(uint32_t buttons) const {
		return touchpadMode == TOUCHPAD_MOUSE
			|| (touchpadMode == TOUCHPAD_HOLD && ((buttons >> cursorButton) & 1));
	}

	void readController(float dt) {
		ds::State st;
		bool have = ds::read(slot, &st);
		connected = have;
		if (!have) {
			gesture = G_NONE;
			if (hadDevice) {
				// Unplugged: release everything, sticks back to the centre.
				for (int b = 0; b < ds::BTN_N; b++)
					setDown(b, hwDown, false);
				for (int a = 0; a < AXIS_N; a++) {
					if (axisKind(a) != TOUCH)
						setHwAxis(a, 0.f);
				}
				hadDevice = false;
			}
			return;
		}
		hadDevice = true;
		bool mouse = cursorOn(st.buttons);
		if (mouse) {
			// The widget moves the mouse pointer: the touch outputs and gates hold still.
			gesture = G_NONE;
			setDown(ds::BTN_TOUCH1, hwDown, false);
			setDown(ds::BTN_TOUCH2, hwDown, false);
		}
		else
			updateTouch(st, dt);
		if (st.reports == lastReports)
			return;
		lastReports = st.reports;

		// Sticks: centre 128, Y grows downwards on the controller, up = + here. Radial dead zone.
		float dz = DEADZONES[clamp(deadzone, 0, DEADZONE_N - 1)];
		uint8_t raw[2][2] = {{st.lx, st.ly}, {st.rx, st.ry}};
		for (int s = 0; s < 2; s++) {
			float x = clamp((raw[s][0] - 128.f) / 127.f, -1.f, 1.f);
			float y = clamp((128.f - raw[s][1]) / 127.f, -1.f, 1.f);
			float mag = std::hypot(x, y);
			if (mag <= dz) {
				x = 0.f;
				y = 0.f;
			}
			else {
				float k = std::min((mag - dz) / (1.f - dz), 1.f) / mag;
				x = clamp(x * k, -1.f, 1.f);
				y = clamp(y * k, -1.f, 1.f);
			}
			setHwAxis(AX_LX + 2 * s, x);
			setHwAxis(AX_LY + 2 * s, y);
		}
		setHwAxis(AX_L2, st.l2 / 255.f);
		setHwAxis(AX_R2, st.r2 / 255.f);
		// Touch gates and positions: updateTouch()
		for (int b = 0; b < ds::BTN_TOUCH1; b++)
			setDown(b, hwDown, ((st.buttons >> b) & 1) && !(mouse && b == ds::BTN_PAD)
				&& !(touchpadMode == TOUCHPAD_HOLD && b == cursorButton));
	}

	// ---------------------------------------------------------------- axes

	/** While MAP waits for a control: the axis that moved most since learning started. */
	void learnAxes() {
		for (int f = 0; f < 2; f++) {
			bool down = fingerDown(f);
			if (down && !fingerWas[f]) {
				learnRef[AX_T1X + 2 * f] = params[CTRL_PARAM + AX_T1X + 2 * f].getValue();
				learnRef[AX_T1Y + 2 * f] = params[CTRL_PARAM + AX_T1Y + 2 * f].getValue();
			}
		}
		int best = -1;
		float bestD = 0.2f;  // a fifth of the axis range
		for (int a = 0; a < AXIS_N; a++) {
			if (axisKind(a) == TOUCH && !fingerDown((a - AX_T1X) / 2))
				continue;
			float range = isBipolar(a) ? 2.f : 1.f;
			float d = std::fabs(params[CTRL_PARAM + a].getValue() - learnRef[a]) / range;
			if (d > bestD) {
				bestD = d;
				best = a;
			}
		}
		if (best >= 0)
			pickControl(best);
	}

	void processAxes(float dt) {
		for (int a = 0; a < AXIS_N; a++) {
			float v = params[CTRL_PARAM + a].getValue();
			bool changed = false;
			if (firstTick)
				axisLast[a] = v;
			else if (v != axisLast[a]) {
				changed = true;
				axisLast[a] = v;
				if (!(learnState == LEARN_PARAM && learningId == a)) {
					if (learnState != LEARN_CONTROL)
						lastTouched = a;
					axisDirty[a] = true;
				}
			}
			float prev = relPrev[a];
			relPrev[a] = v;

			ParamQuantity* pq = target(a);
			if (!pq || (learnState == LEARN_PARAM && learningId == a)) {
				filterReady[a] = false;
				axisDirty[a] = false;
				continue;
			}
			float sign = invert[a] ? -1.f : 1.f;

			if (relative[a] && axisKind(a) == STICK) {
				// Deflection = speed: full deflection crosses the whole range in 2 s.
				axisDirty[a] = false;
				filterReady[a] = false;
				if (v == 0.f)
					continue;
				float s = clamp(pq->getScaledValue() + sign * v * dt * 0.5f, 0.f, 1.f);
				APP->engine->setParamValue(pq->module, pq->paramId, pq->fromScaled(s));
				continue;
			}
			if (relative[a] && axisKind(a) == TOUCH) {
				// Like a trackpad: finger movement moves the target, the full pad = the full range.
				axisDirty[a] = false;
				filterReady[a] = false;
				int f = (a - AX_T1X) / 2;
				bool down = fingerDown(f);
				if (changed && down && fingerWas[f]) {
					float s = clamp(pq->getScaledValue() + sign * (v - prev) / 2.f, 0.f, 1.f);
					APP->engine->setParamValue(pq->module, pq->paramId, pq->fromScaled(s));
				}
				continue;
			}

			// Absolute: the axis position is the target position.
			float n = isBipolar(a) ? (v + 1.f) / 2.f : v;
			if (invert[a])
				n = 1.f - n;
			if (!filterReady[a]) {
				filter[a].out = clamp(pq->getScaledValue(), 0.f, 1.f);
				filterReady[a] = true;
			}
			if (!axisDirty[a])
				continue;
			float out = n;
			if (smooth) {
				out = filter[a].process(dt, n);
				if (std::fabs(out - n) < 1e-3f) {
					out = n;
					filter[a].out = n;
					axisDirty[a] = false;
				}
			}
			else {
				filter[a].out = n;
				axisDirty[a] = false;
			}
			float value = pq->fromScaled(out);
			if (pq->snapEnabled)
				value = std::round(value);
			APP->engine->setParamValue(pq->module, pq->paramId, value);
		}
	}

	// ---------------------------------------------------------------- Gates expander

	/** A mapped toggle follows its target, so a mouse click on the target moves its gate too. */
	void syncToggles() {
		for (int b = 0; b < ds::BTN_N; b++) {
			if (toggle[b] && target(BUTTON_ID + b))
				setLatch(b, isOn(b));
		}
	}

	/** weAreLeft: the expander sits to our right, so we fill its left-side buffer. */
	void feedExpander(Module* m, bool weAreLeft) {
		if (!m || m->model != modelDualSenseGates)
			return;
		Expander& e = weAreLeft ? m->leftExpander : m->rightExpander;
		DualSenseGatesMessage* msg = (DualSenseGatesMessage*) e.producerMessage;
		if (!msg)
			return;
		for (int b = 0; b < ds::BTN_N; b++) {
			msg->gate[b] = latch[b];
			msg->changes[b] = latchChanges[b];
		}
		msg->valid = true;
		e.requestMessageFlip();
	}

	// ---------------------------------------------------------------- process

	/** The output's range; moduleDefault: what it gets when it follows the module default. */
	const Range& range(int a, bool moduleDefault = false) {
		int r = moduleDefault ? -1 : axisRange[a];
		if (r < 0)
			r = (outRange == RANGE_MIXED) ? (axisKind(a) == STICK ? 1 : 0) : outRange;
		return RANGES[clamp(r, 0, RANGE_N - 1)];
	}

	void updateLights(bool blink) {
		int ls = learnState;
		int lid = learningId;
		for (int b = 0; b < PANEL_BUTTON_N; b++) {
			bool on = (ls == LEARN_PARAM && lid == BUTTON_ID + b) ? blink : isOn(b);
			lights[BUTTON_LIGHT + b].setBrightness(on ? 1.f : 0.f);
		}
		float mapLight = 0.f;
		if (ls == LEARN_CONTROL)
			mapLight = blink ? 1.f : 0.f;
		else if (ls == LEARN_PARAM)
			mapLight = 1.f;
		lights[MAP_LIGHT].setBrightness(mapLight);
	}

	void process(const ProcessArgs& args) override {
		if (divider.process()) {
			float dt = args.sampleTime * divider.getDivision();

			readController(dt);

			bool map = params[MAP_PARAM].getValue() > 0.5f;
			if (map && !mapDown) {
				if (learnState == LEARN_OFF)
					learnState = LEARN_CONTROL;
				else
					cancelLearn();
			}
			mapDown = map;

			for (int b = 0; b < ds::BTN_N; b++) {
				bool down = params[CTRL_PARAM + BUTTON_ID + b].getValue() > 0.5f;
				if (down != panelDown[b])
					setDown(b, panelDown, down);
			}

			int ls = learnState;
			if (ls == LEARN_CONTROL && prevLearn != LEARN_CONTROL) {
				for (int a = 0; a < AXIS_N; a++)
					learnRef[a] = params[CTRL_PARAM + a].getValue();
			}
			if (ls == LEARN_CONTROL)
				learnAxes();
			prevLearn = learnState;

			processAxes(dt);
			for (int f = 0; f < 2; f++) {
				fingerWas[f] = fingerDown(f);
				fingerShown[f] = fingerWas[f];
			}
			syncToggles();
			feedExpander(rightExpander.module, true);
			feedExpander(leftExpander.module, false);

			blinkPhase += dt * 2.f;
			if (blinkPhase >= 1.f)
				blinkPhase -= 1.f;
			blinkOn = blinkPhase < 0.5f;
			updateLights(blinkOn);
			firstTick = false;
		}

		// CV outputs every sample, optionally smoothed (the controller reports at ~250 Hz).
		float k = smoothOut ? clamp(args.sampleTime / 0.004f, 0.f, 1.f) : 1.f;
		for (int a = 0; a < AXIS_N; a++) {
			float v = params[CTRL_PARAM + a].getValue();
			const Range& r = range(a);
			float n = isBipolar(a) ? (v + 1.f) * 0.5f : v;
			float volts = r.lo + n * (r.hi - r.lo);
			if (invertOut[a])
				volts = ranges::flip(volts, r);
			outValue[a] += (volts - outValue[a]) * k;
			outputs[AXIS_OUTPUT + a].setVoltage(outValue[a]);
		}
	}

	// ---------------------------------------------------------------- patch storage

	json_t* dataToJson() override {
		json_t* rootJ = json_object();

		json_t* mapsJ = json_array();
		for (int id = 0; id < CONTROL_N; id++) {
			if (paramHandles[id].moduleId < 0)
				continue;
			json_t* mapJ = json_object();
			json_object_set_new(mapJ, "control", json_integer(id));
			json_object_set_new(mapJ, "moduleId", json_integer(paramHandles[id].moduleId));
			json_object_set_new(mapJ, "paramId", json_integer(paramHandles[id].paramId));
			json_array_append_new(mapsJ, mapJ);
		}
		json_object_set_new(rootJ, "maps", mapsJ);

		json_t* toggleJ = json_array();
		json_t* latchJ = json_array();
		for (int b = 0; b < ds::BTN_N; b++) {
			json_array_append_new(toggleJ, json_boolean(toggle[b]));
			json_array_append_new(latchJ, json_boolean(latch[b]));
		}
		json_object_set_new(rootJ, "toggle", toggleJ);
		json_object_set_new(rootJ, "latch", latchJ);

		json_t* invertJ = json_array();
		json_t* relativeJ = json_array();
		for (int a = 0; a < AXIS_N; a++) {
			json_array_append_new(invertJ, json_boolean(invert[a]));
			json_array_append_new(relativeJ, json_boolean(relative[a]));
		}
		json_object_set_new(rootJ, "invert", invertJ);
		json_object_set_new(rootJ, "relative", relativeJ);

		json_object_set_new(rootJ, "smooth", json_boolean(smooth));
		json_object_set_new(rootJ, "smoothOut", json_boolean(smoothOut));
		json_object_set_new(rootJ, "deadzone", json_integer(deadzone));
		json_object_set_new(rootJ, "outRange", json_integer(outRange));
		json_t* axisRangeJ = json_array();
		for (int a = 0; a < AXIS_N; a++)
			json_array_append_new(axisRangeJ, json_integer(axisRange[a]));
		json_object_set_new(rootJ, "axisRange", axisRangeJ);
		json_object_set_new(rootJ, "invertOut", ranges::boolsToJson(invertOut, AXIS_N));
		json_object_set_new(rootJ, "showIndicators", json_boolean(showIndicators));
		const char* touchpadNames[3] = {"cv", "mouse", "hold"};
		json_object_set_new(rootJ, "touchpad", json_string(touchpadNames[clamp(touchpadMode, 0, 2)]));
		json_object_set_new(rootJ, "cursorButton", json_integer(cursorButton));
		json_object_set_new(rootJ, "pointerSpeed", json_integer(pointerSpeed));
		json_object_set_new(rootJ, "device", json_string(wantSerial.c_str()));
		coloursToJson(rootJ);
		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		coloursFromJson(rootJ);
		// NoLock: we're already inside an engine write-lock.
		for (int id = 0; id < CONTROL_N; id++)
			APP->engine->updateParamHandle_NoLock(&paramHandles[id], -1, 0, true);

		json_t* mapsJ = json_object_get(rootJ, "maps");
		size_t i;
		json_t* mapJ;
		json_array_foreach(mapsJ, i, mapJ) {
			json_t* idJ = json_object_get(mapJ, "control");
			json_t* moduleIdJ = json_object_get(mapJ, "moduleId");
			json_t* paramIdJ = json_object_get(mapJ, "paramId");
			if (!(idJ && moduleIdJ && paramIdJ))
				continue;
			int id = json_integer_value(idJ);
			if (id < 0 || id >= CONTROL_N)
				continue;
			APP->engine->updateParamHandle_NoLock(&paramHandles[id], json_integer_value(moduleIdJ), json_integer_value(paramIdJ), false);
		}

		json_t* toggleJ = json_object_get(rootJ, "toggle");
		json_t* latchJ = json_object_get(rootJ, "latch");
		for (int b = 0; b < ds::BTN_N; b++) {
			if (json_t* j = json_array_get(toggleJ, b))
				toggle[b] = json_boolean_value(j);
			if (json_t* j = json_array_get(latchJ, b))
				latch[b] = json_boolean_value(j);
		}
		json_t* invertJ = json_object_get(rootJ, "invert");
		json_t* relativeJ = json_object_get(rootJ, "relative");
		for (int a = 0; a < AXIS_N; a++) {
			if (json_t* j = json_array_get(invertJ, a))
				invert[a] = json_boolean_value(j);
			if (json_t* j = json_array_get(relativeJ, a))
				relative[a] = json_boolean_value(j) && axisKind(a) != TRIGGER;
		}
		if (json_t* j = json_object_get(rootJ, "smooth"))
			smooth = json_boolean_value(j);
		if (json_t* j = json_object_get(rootJ, "smoothOut"))
			smoothOut = json_boolean_value(j);
		if (json_t* j = json_object_get(rootJ, "deadzone"))
			deadzone = clamp((int) json_integer_value(j), 0, DEADZONE_N - 1);
		if (json_t* j = json_object_get(rootJ, "outRange")) {
			outRange = clamp((int) json_integer_value(j), 0, RANGE_MIXED);
			json_t* axisRangeJ = json_object_get(rootJ, "axisRange");
			for (int a = 0; a < AXIS_N; a++) {
				if (json_t* k = json_array_get(axisRangeJ, a))
					axisRange[a] = clamp((int) json_integer_value(k), -1, RANGE_N - 1);
			}
		}
		else {
			// Patches from before the range choice: sticks and touch were -5..+5 V.
			outRange = RANGE_MIXED;
			for (int a = 0; a < AXIS_N; a++)
				axisRange[a] = (axisKind(a) == TOUCH) ? 1 : -1;
		}
		ranges::boolsFromJson(json_object_get(rootJ, "invertOut"), invertOut, AXIS_N);
		if (json_t* j = json_object_get(rootJ, "showIndicators"))
			showIndicators = json_boolean_value(j);
		if (json_t* j = json_object_get(rootJ, "touchpad")) {
			const char* v = json_string_value(j);
			std::string name = v ? v : "";
			touchpadMode = (name == "mouse") ? TOUCHPAD_MOUSE : (name == "hold") ? TOUCHPAD_HOLD : TOUCHPAD_CV;
		}
		if (json_t* j = json_object_get(rootJ, "cursorButton"))
			cursorButton = clamp((int) json_integer_value(j), 0, ds::BTN_PAD - 1);
		if (json_t* j = json_object_get(rootJ, "pointerSpeed"))
			pointerSpeed = clamp((int) json_integer_value(j), 0, 2);
		if (json_t* j = json_object_get(rootJ, "device"))
			wantSerial = json_string_value(j);
		for (int a = 0; a < AXIS_N; a++)
			filterReady[a] = false;
	}
};


int dsSlot(Module* m) {
	DualSense* d = dynamic_cast<DualSense*>(m);
	return d ? (int) d->slot : -1;
}

bool dsMapWaiting(Module* m, bool* blinkOn) {
	DualSense* d = dynamic_cast<DualSense*>(m);
	if (!d)
		return false;
	*blinkOn = d->blinkOn;
	return d->learnState != DualSense::LEARN_OFF;
}


// ==================================================================== UI

namespace {

// Panel layout in px, taken from the Figma design (RANDOM / Dualsense, "DualSense"); the
// controller silhouette is res/DualSense-silhouette.svg in the same coordinates. Pairs of
// controls are symmetric about the centre line, so only the left one is listed (x' = W - x).
const float W = 450.f;
const float MID = W / 2;
const float TOP_ROW_Y = 55.32f;                      // L1, touch outputs, PAD, R1
const float L1_X = 110.14f;
const float TOUCH_JACK_X[4] = {170.12f, 195.81f, 254.19f, 279.88f};
const float TRIG_X = 25.1f, TRIG_Y = 86.93f, TRIG_JACK_Y = 143.91f;
const float CREATE_X = 141.49f, CREATE_Y = 84.47f;
const float DPAD_X = 114.27f, DPAD_Y = 120.22f;      // centre of the d-pad cross
const float DPAD_DX = 22.15f, DPAD_DY = 22.15f;
const float TOUCH_X0 = 163.f, TOUCH_Y0 = 61.9f, TOUCH_W = 124.f, TOUCH_H = 62.f;
const float STICK_X = 168.8f, STICK_Y = 168.34f;     // centre of the left stick's crosshair
const float STICK_BOX = 45.6f;                       // dot travel = 0.8 * radius = crosshair radius
const float STICK_ROW_Y = 204.02f, STICK_ROW_DX = 24.51f;  // LX  L3  LY  /  RX  R3  RY
const float PS_Y = 166.19f, MUTE_Y = 186.85f;
// Bottom: MAP on the centre line between two thin rules; the device display's text is
// right-aligned against the left rule, the info display's left-aligned after the right one.
const float DISPLAY_Y = 302.5f, LINE_H = 12.f;       // 4 lines; the rules span the same 48 px
const float RULE_DX = 35.25f;                        // rules at MID -/+ RULE_DX
const float TEXT_DX = 45.5f;                         // text edges at MID -/+ TEXT_DX
const float DISPLAY_PAD = 4.f;                       // clickable area beyond the text edge
const float DEVICE_X = 17.72f;
const float INFO_R = W - 17.72f;
const float MAP_Y = 320.85f, MAP_LABEL_Y = 338.32f;
const float LABEL = 9.f;                             // lettering size
const float LABEL_SMALL = 8.f;                       // CREATE, OPTIONS
const float DISPLAY_TEXT = 10.f;                     // display lines

/** Name of the mapped parameter and of its module; false when unmapped. UI thread. */
bool targetParts(DualSense* module, int id, std::string* paramName, std::string* moduleName) {
	ParamHandle* h = &module->paramHandles[id];
	if (h->moduleId < 0)
		return false;
	ModuleWidget* mw = APP->scene->rack->getModule(h->moduleId);
	if (!mw || !mw->module)
		return false;
	Module* m = mw->module;
	if (h->paramId < 0 || h->paramId >= (int) m->paramQuantities.size())
		return false;
	ParamQuantity* pq = m->paramQuantities[h->paramId];
	if (!pq)
		return false;
	*paramName = pq->name;
	*moduleName = mw->model->name;
	return true;
}

std::string targetName(DualSense* module, int id) {
	std::string p, m;
	if (!targetParts(module, id, &p, &m))
		return "";
	return p + " (" + m + ")";
}

void appendControlMenu(ui::Menu* menu, DualSense* module, int id, bool header = true) {
	if (id < 0 || id >= CONTROL_N)
		return;
	if (header) {
		menu->addChild(new ui::MenuSeparator);
		menu->addChild(createMenuLabel("DualSense " + controlName(id)));
	}
	std::string target = targetName(module, id);
	if (target.empty()) {
		menu->addChild(createMenuLabel("Not mapped"));
		menu->addChild(createMenuItem("Map to a parameter...", "", [=]() { module->startLearn(id); }));
	}
	else {
		menu->addChild(createMenuLabel("Mapped to " + target));
		menu->addChild(createMenuItem("Remap to another parameter...", "", [=]() { module->startLearn(id); }));
		menu->addChild(createMenuItem("Unmap", "", [=]() { module->clearMap(id); }));
	}

	menu->addChild(new ui::MenuSeparator);
	if (isAxis(id)) {
		int a = id;
		menu->addChild(createBoolPtrMenuItem("Invert", "", &module->invert[a]));
		if (axisKind(a) != TRIGGER) {
			menu->addChild(createCheckMenuItem("Absolute (position = value)", "",
				[=]() { return !module->relative[a]; },
				[=]() { module->relative[a] = false; module->filterReady[a] = false; }));
			const char* rel = (axisKind(a) == STICK)
				? "Relative (deflection moves the value)"
				: "Relative (finger movement moves the value)";
			menu->addChild(createCheckMenuItem(rel, "",
				[=]() { return module->relative[a]; },
				[=]() { module->relative[a] = true; }));
		}
	}
	else {
		int b = id - BUTTON_ID;
		menu->addChild(createCheckMenuItem("Momentary", "",
			[=]() { return !module->toggle[b]; },
			[=]() { module->toggle[b] = false; }));
		menu->addChild(createCheckMenuItem("Toggle", "",
			[=]() { return module->toggle[b]; },
			[=]() { module->toggle[b] = true; }));
	}
}

/** Submenus for a widget that holds several controls (stick, touchpad). */
void appendMultiMenu(ui::Menu* menu, DualSense* module, std::vector<int> ids) {
	for (int id : ids) {
		std::string target = targetName(module, id);
		menu->addChild(createSubmenuItem(controlName(id), target.empty() ? "not mapped" : "mapped", [=](ui::Menu* menu) {
			appendControlMenu(menu, module, id, false);
		}));
	}
}

void drawSquare(NVGcontext* vg, DualSense* module, int id, math::Vec pos) {
	const float r = 6.f;
	NVGcolor color = module->paramHandles[id].color;
	nvgBeginPath(vg);
	nvgRect(vg, pos.x, pos.y, r, r);
	nvgFillColor(vg, color);
	nvgFill(vg);
	nvgStrokeColor(vg, color::mult(color, 0.5));
	nvgStrokeWidth(vg, 1.0);
	nvgStroke(vg);
}

bool mapped(DualSense* module, int id) {
	return module && module->showIndicators && module->paramHandles[id].moduleId >= 0;
}

bool learning(DualSense* module, int id) {
	return module && module->learnState == DualSense::LEARN_PARAM && module->learningId == id;
}

/** Panel buttons and sliders: right-click opens the control menu; mapping square. */
template <class TBase>
struct Control : TBase {
	void appendContextMenu(ui::Menu* menu) override {
		DualSense* module = dynamic_cast<DualSense*>(this->module);
		if (module)
			appendControlMenu(menu, module, this->paramId - DualSense::CTRL_PARAM);
	}

	void drawLayer(const typename TBase::DrawArgs& args, int layer) override {
		TBase::drawLayer(args, layer);
		if (layer != 1)
			return;
		DualSense* module = dynamic_cast<DualSense*>(this->module);
		int id = this->paramId - DualSense::CTRL_PARAM;
		if (!mapped(module, id))
			return;
		const float r = 6.f;
		math::Vec pos = isAxis(id)
			? math::Vec((this->box.size.x - r) / 2, this->box.size.y + 1.5f)
			: math::Vec(this->box.size.x - r, this->box.size.y - r);
		drawSquare(args.vg, module, id, pos);
	}
};

void appendRangeMenu(ui::Menu* menu, DualSense* module, int a) {
	ranges::appendJackMenu(menu, &module->axisRange[a], module->range(a, true).name);
}

/** CV output with its own voltage range in the right-click menu. */
struct AxisPort : ThemedPJ301MPort {
	void appendContextMenu(ui::Menu* menu) override {
		DualSense* module = dynamic_cast<DualSense*>(this->module);
		if (!module)
			return;
		int a = portId - DualSense::AXIS_OUTPUT;
		ranges::appendInvertItem(menu, &module->invertOut[a], true);
		menu->addChild(new ui::MenuSeparator);
		menu->addChild(createMenuLabel("Voltage range"));
		appendRangeMenu(menu, module, a);
	}
};

void appendTouchpadModeMenu(ui::Menu* menu, DualSense* module) {
	const char* modeNames[3] = {"CV", "Cursor mode", "Cursor mode on a button"};
	std::string now = modeNames[clamp(module->touchpadMode, 0, 2)];
	menu->addChild(createSubmenuItem("Use touchpad as", now, [=](ui::Menu* menu) {
		menu->addChild(createCheckMenuItem("CV (default)", "",
			[=]() { return module->touchpadMode == DualSense::TOUCHPAD_CV; },
			[=]() { module->touchpadMode = DualSense::TOUCHPAD_CV; }));
		menu->addChild(createCheckMenuItem("Cursor mode", "",
			[=]() { return module->touchpadMode == DualSense::TOUCHPAD_MOUSE; },
			[=]() { module->touchpadMode = DualSense::TOUCHPAD_MOUSE; }));
		menu->addChild(createCheckMenuItem("Cursor mode while a button is held", "",
			[=]() { return module->touchpadMode == DualSense::TOUCHPAD_HOLD; },
			[=]() { module->touchpadMode = DualSense::TOUCHPAD_HOLD; }));
		menu->addChild(createSubmenuItem("Cursor mode button", dsButtonName(module->cursorButton), [=](ui::Menu* menu) {
			menu->addChild(createMenuLabel("Held: the touchpad is the mouse"));
			menu->addChild(createMenuLabel("The button fires nothing else meanwhile"));
			menu->addChild(new MenuSeparator);
			for (int b = 0; b < ds::BTN_PAD; b++) {
				menu->addChild(createCheckMenuItem(dsButtonName(b), "",
					[=]() { return module->cursorButton == b; },
					[=]() {
						module->cursorButton = b;
						module->touchpadMode = DualSense::TOUCHPAD_HOLD;
					}));
			}
		}));
		menu->addChild(new MenuSeparator);
		menu->addChild(createMenuLabel("Cursor mode moves the mouse pointer in Rack:"));
		menu->addChild(createMenuLabel("click = left click, two-finger click = right click,"));
		menu->addChild(createMenuLabel("two fingers without a click scroll."));
		menu->addChild(createMenuLabel("The touch outputs and CLICK hold still meanwhile."));
		menu->addChild(createIndexSubmenuItem("Pointer speed", {"Slow", "Normal", "Fast"},
			[=]() { return module->pointerSpeed; },
			[=](int i) { module->pointerSpeed = i; }));
	}));
}

/** Drag area for two axes: a stick (springs back to the centre) or the touchpad. */
struct XYPad : widget::OpaqueWidget {
	DualSense* module = NULL;
	bool touchpad = false;
	math::Vec dragPos;

	int xAxis = 0;  // axis of finger 1 / the stick's X; Y is xAxis + 1

	void setFromPos(math::Vec p) {
		if (!module)
			return;
		float x, y;
		if (touchpad) {
			x = clamp(p.x / box.size.x, 0.f, 1.f) * 2.f - 1.f;
			y = 1.f - clamp(p.y / box.size.y, 0.f, 1.f) * 2.f;
		}
		else {
			float r = box.size.x / 2;
			x = (p.x - r) / (r * 0.8f);
			y = (r - p.y) / (r * 0.8f);
			float mag = std::hypot(x, y);
			if (mag > 1.f) {
				x /= mag;
				y /= mag;
			}
		}
		module->paramQuantities[DualSense::CTRL_PARAM + xAxis]->setValue(x);
		module->paramQuantities[DualSense::CTRL_PARAM + xAxis + 1]->setValue(y);
	}

	void setFinger(bool down) {
		if (module && touchpad)
			module->paramQuantities[DualSense::CTRL_PARAM + BUTTON_ID + ds::BTN_TOUCH1]->setValue(down ? 1.f : 0.f);
	}

	void onButton(const ButtonEvent& e) override {
		if (e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_LEFT) {
			e.consume(this);
			dragPos = e.pos;
			setFinger(true);
			setFromPos(dragPos);
		}
		if (e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_RIGHT && module) {
			e.consume(this);
			ui::Menu* menu = createMenu();
			if (touchpad) {
				menu->addChild(createMenuLabel("DualSense touchpad"));
				appendTouchpadModeMenu(menu, module);
				menu->addChild(new MenuSeparator);
				appendMultiMenu(menu, module, {AX_T1X, AX_T1Y, AX_T2X, AX_T2Y,
					BUTTON_ID + ds::BTN_TOUCH1, BUTTON_ID + ds::BTN_TOUCH2});
			}
			else {
				menu->addChild(createMenuLabel(xAxis == AX_LX ? "DualSense left stick" : "DualSense right stick"));
				appendMultiMenu(menu, module, {xAxis, xAxis + 1});
			}
		}
	}

	void onDragMove(const DragMoveEvent& e) override {
		if (e.button != GLFW_MOUSE_BUTTON_LEFT)
			return;
		dragPos = dragPos.plus(e.mouseDelta.div(getAbsoluteZoom()));
		setFromPos(dragPos);
	}

	void onDragEnd(const DragEndEvent& e) override {
		if (e.button != GLFW_MOUSE_BUTTON_LEFT || !module)
			return;
		if (touchpad) {
			setFinger(false);
		}
		else {
			module->paramQuantities[DualSense::CTRL_PARAM + xAxis]->setValue(0.f);
			module->paramQuantities[DualSense::CTRL_PARAM + xAxis + 1]->setValue(0.f);
		}
	}

	float value(int a) {
		return module ? module->params[DualSense::CTRL_PARAM + a].getValue() : 0.f;
	}

	// No frame of its own: the touchpad and the stick crosshairs are part of the panel's
	// silhouette. Only the dots (fingers, stick positions) are drawn, in the labels' ink.

	void dot(NVGcontext* vg, math::Vec c, float radius, bool on, bool blink) {
		NVGcolor ink = panelkit::ink(panelkit::bgColor(module));
		auto alpha = [&](float k) {
			NVGcolor col = ink;
			col.a *= k;
			return col;
		};
		if (blink) {
			nvgBeginPath(vg);
			nvgCircle(vg, c.x, c.y, radius * 2.2f);
			nvgStrokeColor(vg, ink);
			nvgStrokeWidth(vg, 1.5f);
			nvgStroke(vg);
		}
		nvgBeginPath(vg);
		nvgCircle(vg, c.x, c.y, radius * 1.8f);
		nvgFillColor(vg, alpha(on ? 0.35f : 0.12f));
		nvgFill(vg);
		nvgBeginPath(vg);
		nvgCircle(vg, c.x, c.y, radius);
		nvgFillColor(vg, alpha(on ? 1.f : 0.55f));
		nvgFill(vg);
	}

	void drawLayer(const DrawArgs& args, int layer) override {
		Widget::drawLayer(args, layer);
		if (layer != 1)
			return;
		NVGcontext* vg = args.vg;
		bool blink = module && module->blinkOn;
		if (touchpad) {
			for (int f = 0; f < 2; f++) {
				int a = AX_T1X + 2 * f;
				bool down = module && module->fingerShown[f];
				if (!module && f == 1)
					continue;
				float x = (value(a) + 1.f) / 2.f * box.size.x;
				float y = (1.f - value(a + 1)) / 2.f * box.size.y;
				bool learn = learning(module, a) || learning(module, a + 1) || learning(module, BUTTON_ID + ds::BTN_TOUCH1 + f);
				dot(vg, math::Vec(x, y), 3.2f, down, learn && blink);
			}
			// Mapping squares along the bottom edge: T1X T1Y T2X T2Y, touch 1, touch 2
			int ids[6] = {AX_T1X, AX_T1Y, AX_T2X, AX_T2Y, BUTTON_ID + ds::BTN_TOUCH1, BUTTON_ID + ds::BTN_TOUCH2};
			for (int i = 0; i < 6; i++) {
				if (mapped(module, ids[i]))
					drawSquare(vg, module, ids[i], math::Vec(3.f + i * 9.f, box.size.y - 9.f));
			}
		}
		else {
			float r = box.size.x / 2;
			math::Vec c(r + value(xAxis) * r * 0.8f, r - value(xAxis + 1) * r * 0.8f);
			bool learn = learning(module, xAxis) || learning(module, xAxis + 1);
			bool moved = value(xAxis) != 0.f || value(xAxis + 1) != 0.f;
			dot(vg, c, 3.6f, moved, learn && blink);
			// Mapping squares in the corners: X bottom-right, Y bottom-left.
			if (mapped(module, xAxis))
				drawSquare(vg, module, xAxis, math::Vec(box.size.x - 6.f, box.size.y - 6.f));
			if (mapped(module, xAxis + 1))
				drawSquare(vg, module, xAxis + 1, math::Vec(0.f, box.size.y - 6.f));
		}
	}
};

/** Static panel artwork, drawn into the panel's framebuffer: the controller silhouette and
the title in the foreground colour, the labels in the ink that suits the background. */
void paintMain(NVGcontext* vg, NVGcolor bg, NVGcolor fg) {
	using panelkit::text;
	std::shared_ptr<window::Svg> silhouette = window::Svg::load(asset::plugin(pluginInstance, "res/DualSense-silhouette.svg"));
	panelkit::drawTinted(vg, silhouette.get(), fg);

	// The rules on either side of MAP (the displays draw only their text)
	nvgStrokeColor(vg, fg);
	nvgStrokeWidth(vg, 1.2f);
	nvgBeginPath(vg);
	for (float x : {MID - RULE_DX, MID + RULE_DX}) {
		nvgMoveTo(vg, x, DISPLAY_Y);
		nvgLineTo(vg, x, DISPLAY_Y + 4 * LINE_H);
	}
	nvgStroke(vg);

	nvgFillColor(vg, fg);
	text(vg, true, 14.f, MID, 17.72f, "DualSense");

	nvgFillColor(vg, panelkit::ink(bg));
	text(vg, false, LABEL, TRIG_X, 39.38f, "L2");
	text(vg, false, LABEL, W - TRIG_X, 39.38f, "R2");
	text(vg, false, LABEL, L1_X, 38.12f, "L1");
	text(vg, false, LABEL, W - L1_X, 38.12f, "R1");
	const char* touch[4] = {"1FX", "1FY", "2FX", "2FY"};
	for (int i = 0; i < 4; i++)
		text(vg, true, LABEL, TOUCH_JACK_X[i], 39.38f, touch[i]);
	text(vg, false, LABEL, MID, 39.38f, "CLICK");
	text(vg, false, LABEL_SMALL, 134.4f, 72.34f, "CREATE");
	text(vg, false, LABEL_SMALL, W - 134.4f, 72.34f, "OPTIONS");
	text(vg, false, LABEL, 237.4f, PS_Y, "PS", NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
	text(vg, false, LABEL, 237.4f, MUTE_Y, "MUTE", NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
	const char* stick[2][3] = {{"LX", "L3", "LY"}, {"RX", "R3", "RY"}};
	for (int s = 0; s < 2; s++) {
		float x = s ? W - STICK_X : STICK_X;
		for (int i = 0; i < 3; i++)
			text(vg, i != 1, LABEL, x + (i - 1) * STICK_ROW_DX, 222.33f, stick[s][i]);
	}
	text(vg, false, LABEL, MID, MAP_LABEL_Y, "MAP");
}

/** One line of a display: iA Writer Duo S Bold in the panel's foreground colour. */
struct InfoLine : LedDisplayChoice {
	DualSense* module = NULL;
	std::function<void()> action;
	int align = NVG_ALIGN_LEFT;

	void draw(const DrawArgs& args) override {
		// Hover highlight only; the well is part of the panel artwork.
		if (APP->event->hoveredWidget == this) {
			nvgBeginPath(args.vg);
			nvgRect(args.vg, 0, 0, box.size.x, box.size.y);
			nvgFillColor(args.vg, nvgTransRGBAf(panelkit::fgColor(module), 0.1f));
			nvgFill(args.vg);
		}
	}

	void drawLayer(const DrawArgs& args, int layer) override {
		if (layer == 1) {
			nvgScissor(args.vg, RECT_ARGS(args.clipBox));
			nvgFillColor(args.vg, panelkit::fgColor(module));
			panelkit::text(args.vg, true, DISPLAY_TEXT, textOffset.x, textOffset.y, text.c_str(), align | NVG_ALIGN_MIDDLE);
			nvgResetScissor(args.vg);
		}
		Widget::drawLayer(args, layer);
	}

	void onAction(const ActionEvent& e) override {
		if (action)
			action();
	}
};

/** A display of LINES lines without a background or separators of its own. */
template <int LINES>
struct Lines : LedDisplay {
	InfoLine* lines[LINES];

	void draw(const DrawArgs& args) override {
		Widget::draw(args);
	}

	/** right: text right-aligned against the right edge (less the padding). */
	void setup(DualSense* module, std::function<void()> action, bool right) {
		float h = box.size.y / LINES;
		for (int i = 0; i < LINES; i++) {
			InfoLine* line = createWidget<InfoLine>(Vec(0, h * i));
			line->box.size = Vec(box.size.x, h);
			line->textOffset = Vec(right ? box.size.x - DISPLAY_PAD : DISPLAY_PAD, h * 0.5f);
			line->align = right ? NVG_ALIGN_RIGHT : NVG_ALIGN_LEFT;
			line->module = module;
			line->action = action;
			addChild(line);
			lines[i] = line;
		}
	}
};

struct InfoDisplay : Lines<4> {
	DualSense* module = NULL;

	void setModule(DualSense* m) {
		module = m;
		setup(m, [=]() {
			if (!module)
				return;
			int id = module->lastTouched;
			if (module->learnState == DualSense::LEARN_PARAM)
				id = module->learningId;
			if (id < 0)
				return;
			ui::Menu* menu = createMenu();
			appendControlMenu(menu, module, id);
		}, false);
	}

	void step() override {
		std::string t[4];
		if (!module) {
			t[0] = "DualSense";
			t[1] = "2 sticks, 2 triggers, touchpad";
			t[2] = "17 buttons, USB or Bluetooth";
			t[3] = "map anything, CV out";
		}
		else {
			int ls = module->learnState;
			int id = module->lastTouched;
			if (ls == DualSense::LEARN_CONTROL) {
				t[0] = "MAP";
				t[1] = "move or press a control";
				t[2] = "(controller or panel)";
				t[3] = "MAP again cancels";
			}
			else if (ls == DualSense::LEARN_PARAM && module->learningId >= 0) {
				t[0] = controlName(module->learningId);
				t[1] = "MAP";
				t[2] = "click the target parameter";
				t[3] = "MAP again cancels";
			}
			else if (id >= 0 && id < CONTROL_N) {
				t[0] = controlName(id);
				if (isAxis(id)) {
					float v = module->params[DualSense::CTRL_PARAM + id].getValue();
					t[1] = isBipolar(id) ? string::f("%+.2f", v) : string::f("%d %%", (int) std::round(v * 100.f));
					if (axisKind(id) != TRIGGER)
						t[1] += module->relative[id] ? "  relative" : "  absolute";
					if (module->invert[id])
						t[1] += ", inverted";
				}
				else {
					t[1] = module->toggle[id - BUTTON_ID] ? "Toggle" : "Momentary";
				}
				std::string param, model;
				if (targetParts(module, id, &param, &model)) {
					t[2] = "> " + param;
					t[3] = "  " + model;
				}
				else {
					t[2] = "not mapped";
				}
			}
			else {
				t[0] = "right-click any control";
				t[1] = "to map it, or use MAP";
			}
		}
		for (int i = 0; i < 4; i++)
			lines[i]->text = t[i];
		LedDisplay::step();
	}
};

struct DeviceDisplay : Lines<4> {
	DualSense* module = NULL;
	int counter = 0;

	void setModule(DualSense* m) {
		module = m;
		setup(m, [=]() {
			if (!module)
				return;
			ui::Menu* menu = createMenu();
			menu->addChild(createMenuLabel("Controller"));
			std::vector<ds::DeviceInfo> devs = ds::devices();
			if (devs.empty())
				menu->addChild(createMenuLabel("No DualSense found (USB or Bluetooth)"));
			for (const ds::DeviceInfo& d : devs) {
				std::string serial = d.serial.empty() ? string::f("slot%d", d.slot) : d.serial;
				std::string label = d.name + (d.bluetooth ? "  (Bluetooth)" : "  (USB)");
				menu->addChild(createCheckMenuItem(label, d.serial,
					[=]() { return normSerial(module->wantSerial) == normSerial(serial); },
					[=]() { module->wantSerial = serial; counter = 0; }));
			}
			menu->addChild(createMenuItem("Automatic (first found)", "", [=]() {
				module->wantSerial = "";
				counter = 0;
			}));
		}, true);
	}

	/** UI thread: pick the slot of the wanted controller (USB before Bluetooth). */
	void resolve() {
		std::vector<ds::DeviceInfo> devs = ds::devices();
		if (module->wantSerial.empty() && !devs.empty())
			module->wantSerial = devs[0].serial.empty() ? string::f("slot%d", devs[0].slot) : devs[0].serial;
		std::string want = normSerial(module->wantSerial);
		int slot = -1;
		for (const ds::DeviceInfo& d : devs) {
			std::string serial = d.serial.empty() ? string::f("slot%d", d.slot) : d.serial;
			if (normSerial(serial) != want)
				continue;
			if (slot < 0 || !d.bluetooth)
				slot = d.slot;
		}
		module->slot = slot;
	}

	void step() override {
		std::string t[4];
		if (!module) {
			t[0] = "DualSense";
			t[1] = "USB or Bluetooth";
			t[2] = "click to choose";
		}
		else {
			if (counter-- <= 0) {
				resolve();
				counter = 15;
			}
			ds::State st;
			if (ds::read(module->slot, &st)) {
				bool bt = false;
				for (const ds::DeviceInfo& d : ds::devices()) {
					if (d.slot == module->slot)
						bt = d.bluetooth;
				}
				std::string serial;
				for (const ds::DeviceInfo& d : ds::devices()) {
					if (d.slot == module->slot)
						serial = d.serial;
				}
				t[0] = std::string("DualSense ") + (bt ? "Bluetooth" : "USB");
				t[2] = serial;
				if (st.reports == 0)
					t[1] = "waiting for data";
				else if (!st.full)
					t[1] = "short report: no touchpad";
				else if (st.battery >= 0)
					t[1] = string::f("Battery %d%%%s", st.battery, st.charging ? ", charging" : "");
			}
			else {
				t[0] = "No controller";
				t[1] = "connect USB or Bluetooth";
			}
		}
		for (int i = 0; i < 4; i++)
			lines[i]->text = t[i];
		LedDisplay::step();
	}
};

} // namespace


// ---------------------------------------------------------------- touchpad as a mouse

/** "Use touchpad as: Cursor mode" (UI thread). The pointer follows the finger like on a
laptop trackpad. A touchpad click is a left click with one finger and a right click with two;
moving with the click held drags. Two fingers moving without a click scroll. The events go
through Rack's own GLFW callbacks, so they work in the Rack window only, while it has focus,
and need no system permission. */
struct TouchMouse {
	int lastN = 0;      // fingers down in the last frame
	int lastF = -1;     // with one finger down: which of the two touch points it is
	float lastX = 0.f, lastY = 0.f;
	double restX = 0.0, restY = 0.0;  // pointer movement under a whole point, carried over
	bool padWas = false;
	int pressed = -1;   // mouse button held by a touchpad click, or -1

	// Rack hears about the mouse only through these callbacks, and on macOS moving the
	// pointer doesn't call them, so each event calls Rack's callback directly.
	static void sendMove(GLFWwindow* win, double x, double y) {
		glfwSetCursorPos(win, x, y);
		GLFWcursorposfun f = glfwSetCursorPosCallback(win, NULL);
		glfwSetCursorPosCallback(win, f);
		if (f)
			f(win, x, y);
	}
	static void sendButton(GLFWwindow* win, int button, int action) {
		GLFWmousebuttonfun f = glfwSetMouseButtonCallback(win, NULL);
		glfwSetMouseButtonCallback(win, f);
		if (f)
			f(win, button, action, APP->window->getMods());
	}
	static void sendScroll(GLFWwindow* win, double dx, double dy) {
		GLFWscrollfun f = glfwSetScrollCallback(win, NULL);
		glfwSetScrollCallback(win, f);
		if (f)
			f(win, dx, dy);
	}

	void release(GLFWwindow* win) {
		if (pressed >= 0 && win)
			sendButton(win, pressed, GLFW_RELEASE);
		pressed = -1;
	}

	void stop(GLFWwindow* win) {
		release(win);
		lastN = 0;
		lastF = -1;
		restX = restY = 0.0;
		padWas = false;
	}

	void step(DualSense* module) {
		GLFWwindow* win = (APP->window) ? APP->window->win : NULL;
		ds::State st;
		bool active = win && module->touchpadMode != DualSense::TOUCHPAD_CV && module->slot >= 0
			&& ds::read(module->slot, &st) && st.full && module->cursorOn(st.buttons)
			&& glfwGetWindowAttrib(win, GLFW_FOCUSED);
		if (!active) {
			if (pressed >= 0 || lastN > 0 || padWas)
				stop(win);
			return;
		}

		// Where the fingers are: the one finger, or the point between two.
		int n = (int) st.touch[0].down + (int) st.touch[1].down;
		int f = (n == 1) ? (st.touch[0].down ? 0 : 1) : -1;
		float x = 0.f, y = 0.f;
		if (n == 1) {
			x = st.touch[f].x;
			y = st.touch[f].y;
		}
		else if (n == 2) {
			x = (st.touch[0].x + st.touch[1].x) * 0.5f;
			y = (st.touch[0].y + st.touch[1].y) * 0.5f;
		}
		// A finger put down or lifted moves nothing: the pointer doesn't jump.
		float dx = 0.f, dy = 0.f;
		if (n > 0 && n == lastN && f == lastF) {
			dx = x - lastX;
			dy = y - lastY;
		}
		lastN = n;
		lastF = f;
		lastX = x;
		lastY = y;

		bool pad = (st.buttons >> ds::BTN_PAD) & 1;
		if (pad && !padWas) {
			release(win);
			pressed = (n >= 2) ? GLFW_MOUSE_BUTTON_RIGHT : GLFW_MOUSE_BUTTON_LEFT;
			sendButton(win, pressed, GLFW_PRESS);
		}
		else if (!pad && padWas)
			release(win);
		padWas = pad;

		if (dx == 0.f && dy == 0.f)
			return;
		float speed = POINTER_SPEEDS[clamp(module->pointerSpeed, 0, 2)];
		if (n == 2 && pressed < 0) {
			// Scroll: the rack follows the fingers. Rack multiplies the callback's lines.
#if defined ARCH_MAC
			const double LINE = 10.0;
#else
			const double LINE = 50.0;
#endif
			double k = speed * 1.5 / LINE;
			sendScroll(win, dx * k, dy * k);
			return;
		}
		// Slow finger: precise; fast finger: up to 3.6x further.
		float k = speed * (0.6f + std::min(std::hypot(dx, dy) / 60.f, 3.f));
		restX += dx * k;
		restY += dy * k;
		double mx = std::trunc(restX), my = std::trunc(restY);
		restX -= mx;
		restY -= my;
		if (mx == 0.0 && my == 0.0)
			return;
		double cx, cy;
		glfwGetCursorPos(win, &cx, &cy);
		cx += mx;
		cy += my;
		// A locked pointer (dragging a knob) has no edges.
		if (glfwGetInputMode(win, GLFW_CURSOR) == GLFW_CURSOR_NORMAL) {
			int w, h;
			glfwGetWindowSize(win, &w, &h);
			cx = std::min(std::max(cx, 0.0), w - 1.0);
			cy = std::min(std::max(cy, 0.0), h - 1.0);
		}
		sendMove(win, cx, cy);
	}
};

struct DualSenseWidget : ModuleWidget {
	int seenSerial = -1;
	TouchMouse touchMouse;
	panelkit::Art* art = NULL;

	DualSenseWidget(DualSense* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/DualSense.svg")));
		art = panelkit::installArt(this, paintMain);

		addChild(createWidget<ThemedScrew>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ThemedScrew>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ThemedScrew>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ThemedScrew>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		auto P = [](int b) { return DualSense::CTRL_PARAM + BUTTON_ID + b; };
		auto L = [](int b) { return DualSense::BUTTON_LIGHT + b; };
		using Big = Control<VCVLightButton<MediumSimpleLight<WhiteLight>>>;
		using Small = Control<VCVLightButton<SmallSimpleLight<WhiteLight>>>;

		auto out = [&](float x, float y, int a) {
			addOutput(createOutputCentered<AxisPort>(Vec(x, y), module, DualSense::AXIS_OUTPUT + a));
		};
		auto big = [&](float x, float y, int b) {
			addParam(createLightParamCentered<Big>(Vec(x, y), module, P(b), L(b)));
		};
		auto small = [&](float x, float y, int b) {
			addParam(createLightParamCentered<Small>(Vec(x, y), module, P(b), L(b)));
		};

		// Triggers: sliders at the panel edges, their outputs below
		for (int t = 0; t < 2; t++) {
			float x = t ? W - TRIG_X : TRIG_X;
			addParam(createParamCentered<Control<VCVSlider>>(Vec(x, TRIG_Y), module, DualSense::CTRL_PARAM + AX_L2 + t));
			out(x, TRIG_JACK_Y, AX_L2 + t);
		}

		// Top row: L1, touch outputs and touchpad click, R1
		big(L1_X, TOP_ROW_Y, ds::BTN_L1);
		big(W - L1_X, TOP_ROW_Y, ds::BTN_R1);
		for (int i = 0; i < 4; i++)
			out(TOUCH_JACK_X[i], TOP_ROW_Y, AX_T1X + i);
		small(MID, TOP_ROW_Y, ds::BTN_PAD);

		// Create, Options
		small(CREATE_X, CREATE_Y, ds::BTN_CREATE);
		small(W - CREATE_X, CREATE_Y, ds::BTN_OPTIONS);

		// D-pad and face buttons
		big(DPAD_X, DPAD_Y - DPAD_DY, ds::BTN_UP);
		big(DPAD_X, DPAD_Y + DPAD_DY, ds::BTN_DOWN);
		big(DPAD_X - DPAD_DX, DPAD_Y, ds::BTN_LEFT);
		big(DPAD_X + DPAD_DX, DPAD_Y, ds::BTN_RIGHT);
		big(W - DPAD_X, DPAD_Y - DPAD_DY, ds::BTN_TRIANGLE);
		big(W - DPAD_X, DPAD_Y + DPAD_DY, ds::BTN_CROSS);
		big(W - DPAD_X - DPAD_DX, DPAD_Y, ds::BTN_SQUARE);
		big(W - DPAD_X + DPAD_DX, DPAD_Y, ds::BTN_CIRCLE);

		// Touchpad: the area inside the silhouette's touchpad
		XYPad* pad = createWidget<XYPad>(Vec(TOUCH_X0, TOUCH_Y0));
		pad->box.size = Vec(TOUCH_W, TOUCH_H);
		pad->module = module;
		pad->touchpad = true;
		pad->xAxis = AX_T1X;
		addChild(pad);

		// Sticks on the silhouette's crosshairs, their row below: X output, L3/R3, Y output
		for (int s = 0; s < 2; s++) {
			float x = s ? W - STICK_X : STICK_X;
			XYPad* stick = createWidget<XYPad>(Vec(x - STICK_BOX / 2, STICK_Y - STICK_BOX / 2));
			stick->box.size = Vec(STICK_BOX, STICK_BOX);
			stick->module = module;
			stick->xAxis = s ? AX_RX : AX_LX;
			addChild(stick);
			out(x - STICK_ROW_DX, STICK_ROW_Y, stick->xAxis);
			big(x, STICK_ROW_Y, s ? ds::BTN_R3 : ds::BTN_L3);
			out(x + STICK_ROW_DX, STICK_ROW_Y, stick->xAxis + 1);
		}

		// PS and Mute on the centre line, between the sticks
		small(MID, PS_Y, ds::BTN_PS);
		small(MID, MUTE_Y, ds::BTN_MUTE);

		// Device, MAP, info: both displays four lines, same height
		DeviceDisplay* device = createWidget<DeviceDisplay>(Vec(DEVICE_X, DISPLAY_Y));
		device->box.size = Vec(MID - TEXT_DX + DISPLAY_PAD - DEVICE_X, 4 * LINE_H);
		device->setModule(module);
		addChild(device);

		addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<WhiteLight>>>(
			Vec(MID, MAP_Y), module, DualSense::MAP_PARAM, DualSense::MAP_LIGHT));

		InfoDisplay* info = createWidget<InfoDisplay>(Vec(MID + TEXT_DX - DISPLAY_PAD, DISPLAY_Y));
		info->box.size = Vec(INFO_R - (MID + TEXT_DX - DISPLAY_PAD), 4 * LINE_H);
		info->setModule(module);
		addChild(info);
	}

	/** True when a module of `model` is in this module's row (Gates must sit right next to it). */
	bool hasExpander(Model* model) {
		std::vector<Module*> row = panelkit::chain(module, dsFamily());
		if (model == modelDualSenseGates)
			row = panelkit::chain(module, {modelDualSense, modelDualSenseGates});
		for (Module* m : row) {
			if (m->model == model)
				return true;
		}
		return false;
	}

	static bool isExpander(Model* model) {
		return model == modelDualSenseGates || model == modelDualSenseFeedback || model == modelDualSenseGyro;
	}

	/** Adds an expander at the right end of this module's row (others are pushed aside):
	Gates right next to this module, the others after the expanders already there. */
	void addExpander(Model* model) {
		ModuleWidget* last = this;
		if (model != modelDualSenseGates) {
			for (Module* r = module->rightExpander.module; r && r->model != modelDualSense && isExpander(r->model);
				r = r->rightExpander.module) {
				if (ModuleWidget* w = APP->scene->rack->getModule(r->id))
					last = w;
			}
		}
		Module* m = model->createModule();
		// Same colours as this panel, so the two read as one.
		panelkit::Painted* from = panelkit::painted(module);
		panelkit::Painted* to = panelkit::painted(m);
		if (from && to) {
			to->bgId = from->bgId;
			to->fgId = from->fgId;
		}
		APP->engine->addModule(m);
		ModuleWidget* mw = model->createModuleWidget(m);
		APP->scene->rack->addModule(mw);
		APP->scene->rack->setModulePosForce(mw, last->box.pos.plus(math::Vec(last->box.size.x, 0)));
		history::ModuleAdd* h = new history::ModuleAdd;
		h->name = "add " + model->name;
		h->setModule(mw);
		APP->history->push(h);
	}

	void step() override {
		ModuleWidget::step();
		panelkit::updateArt(this, art);
		DualSense* module = getModule<DualSense>();
		if (!module)
			return;
		touchMouse.step(module);
		if (module->learnState != DualSense::LEARN_PARAM)
			return;
		// A new learning session: forget whatever was touched before it.
		int serial = module->learnSerial;
		if (serial != seenSerial) {
			seenSerial = serial;
			APP->scene->rack->touchedParam = NULL;
			return;
		}
		ParamWidget* touched = APP->scene->rack->touchedParam;
		if (touched && touched->module && touched->module != module) {
			APP->scene->rack->touchedParam = NULL;
			module->learnParam(module->learningId, touched->module->id, touched->paramId);
		}
	}

	void appendContextMenu(Menu* menu) override {
		DualSense* module = getModule<DualSense>();
		if (!module)
			return;
		menu->addChild(new MenuSeparator);
		bool gates = hasExpander(modelDualSenseGates);
		menu->addChild(createMenuItem("Add Gates expander", gates ? "attached" : "", [=]() { addExpander(modelDualSenseGates); }, gates));
		bool feedback = hasExpander(modelDualSenseFeedback);
		menu->addChild(createMenuItem("Add Feedback expander", feedback ? "attached" : "", [=]() { addExpander(modelDualSenseFeedback); }, feedback));
		bool gyro = hasExpander(modelDualSenseGyro);
		menu->addChild(createMenuItem("Add Gyro expander", gyro ? "attached" : "", [=]() { addExpander(modelDualSenseGyro); }, gyro));

		menu->addChild(new MenuSeparator);
		panelkit::appendColourMenu(menu, module, dsFamily());

		menu->addChild(new MenuSeparator);
		menu->addChild(createIndexSubmenuItem("Stick dead zone", {"0 %", "4 %", "8 %", "12 %", "16 %"},
			[=]() { return module->deadzone; },
			[=](int i) { module->deadzone = i; }));
		menu->addChild(createBoolPtrMenuItem("Smooth mapped targets", "", &module->smooth));
		menu->addChild(createBoolPtrMenuItem("Smooth CV outputs", "", &module->smoothOut));
		menu->addChild(createSubmenuItem("CV output range", moduleRangeName(module->outRange), [=](Menu* menu) {
			menu->addChild(createMenuLabel("Module default"));
			for (int r = 0; r <= RANGE_MIXED; r++) {
				menu->addChild(createCheckMenuItem(moduleRangeName(r), "",
					[=]() { return module->outRange == r; },
					[=]() { module->outRange = r; }));
			}
			menu->addChild(new MenuSeparator);
			menu->addChild(createMenuItem("Set every output to the module default", "", [=]() {
				for (int a = 0; a < AXIS_N; a++) module->axisRange[a] = -1;
			}));
			menu->addChild(createMenuLabel("Single outputs: right-click a jack"));
		}));
		menu->addChild(createBoolPtrMenuItem("Show mapping squares on this panel", "", &module->showIndicators));

		menu->addChild(new MenuSeparator);
		menu->addChild(createMenuLabel("All buttons"));
		menu->addChild(createMenuItem("Set all to Momentary", "", [=]() {
			for (int b = 0; b < ds::BTN_N; b++) module->toggle[b] = false;
		}));
		menu->addChild(createMenuItem("Set all to Toggle", "", [=]() {
			for (int b = 0; b < ds::BTN_N; b++) module->toggle[b] = true;
		}));
		menu->addChild(createMenuItem("Clear all mappings", "", [=]() { module->clearAllMaps(); }));
	}
};


Model* modelDualSense = createModel<DualSense, DualSenseWidget>("DualSense");
