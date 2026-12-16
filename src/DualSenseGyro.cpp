// DualSense Gyro — expander with the controller's motion sensors as CV. It can sit anywhere in
// the row of DualSense panels and reads the controller the DualSense module follows.
//
//   TILT    the controller's tilt sideways (X) and forwards (Y), from gravity steadied by the
//           gyro, and TWIST, the turn about the vertical axis (gyro only, so it drifts
//           slowly: ZERO sets it back). RANGE is the tilt in degrees that gives the full
//           output range, SMOOTH smooths these three.
//   CLUTCH  ON: tilt is always followed. HOLD: only while the clutch button (menu) or the
//           GATE IN gate is held. LATCH: the button or gate turns it on and off. Off, the
//           outputs keep their value; on again, they go on from there (like lifting a mouse),
//           so nothing jumps. GATE OUT is high while the clutch is on.
//   SHAKE   TRIG fires when the controller is jolted harder than SENS asks for; ENERGY is
//           how much it moves. The scope shows the last two seconds of movement and SENS's
//           threshold.
//   SPIN    angular velocity about the three axes, MOVE acceleration along them (gravity
//           taken away).
//
// Sensor axes (DsReport.hpp): X right, Y up out of the face, Z towards the player. Every CV
// jack has the usual range choice (Ranges.hpp); the SENS CV also has an attenuverter.

#include "PanelKit.hpp"
#include "Ranges.hpp"
#include "DsHid.hpp"

namespace {

using ranges::Range;
using ranges::RANGES;
using ranges::RANGE_N;

const int RANGE_MIXED = RANGE_N;  // module default: ENERGY 0..10 V, the rest -5..+5 V
const char* const RANGE_MIXED_NAME = "0 to 10 V, motion -5 to +5 V";

const char* moduleRangeName(int r) {
	return r == RANGE_MIXED ? RANGE_MIXED_NAME : RANGES[r].name;
}

const float SPIN_FULL = 360.f;     // deg/s for the full output range
const float MOVE_FULL = 2.f;       // g for the full output range
const float GRAVITY_TIME = 0.4f;   // s: how fast the tilt follows gravity over the gyro
const float STILL_TIME = 0.5f;     // s at rest before the gyro's drift is learnt
const float DRIFT_TIME = 2.f;      // s: how fast the drift estimate follows at rest
const float TRIG_TIME = 0.01f;     // s
const float TRIG_HOLDOFF = 0.12f;  // s between two triggers
const float SCOPE_TIME = 2.f;      // s shown by the scope
const float SCOPE_FULL = 4.f;      // g at the top of the scope
const int SCOPE_N = 60;

float deg(float rad) {
	return rad * 180.f / M_PI;
}

} // namespace


struct DualSenseGyro : Module, panelkit::Painted {
	enum ParamId {
		CLUTCH_PARAM,
		ZERO_PARAM,
		RANGE_PARAM,
		SMOOTH_PARAM,
		SENS_PARAM,
		SENS_ATT_PARAM,  // attenuverter of the SENS CV
		PARAMS_LEN
	};
	enum InputId {
		ZERO_INPUT,
		RANGE_INPUT,
		SMOOTH_INPUT,
		CLUTCH_INPUT,
		SENS_INPUT,
		INPUTS_LEN
	};
	enum OutputId {
		TILT_X_OUTPUT,
		TWIST_OUTPUT,
		TILT_Y_OUTPUT,
		CLUTCH_OUTPUT,
		TRIG_OUTPUT,
		ENERGY_OUTPUT,
		ENUMS(SPIN_OUTPUT, 3),  // pitch, yaw, roll
		ENUMS(MOVE_OUTPUT, 3),  // x, y, z
		OUTPUTS_LEN
	};
	enum LightId {
		LIGHTS_LEN
	};
	enum ClutchMode { CLUTCH_ON, CLUTCH_HOLD, CLUTCH_LATCH };

	// Saved
	int clutchButton = ds::BTN_L1;
	bool clutchAll = false;   // clutch off also silences SHAKE, SPIN and MOVE
	int outRange = RANGE_MIXED;
	int outputRange[OUTPUTS_LEN];  // -1 = module default
	int inRange = 0;
	int inputRange[INPUTS_LEN];    // -1 = module default
	bool invertOut[OUTPUTS_LEN] = {};  // CV mirrored within its range, gate 0 and 10 V swapped
	bool invertIn[INPUTS_LEN] = {};
	float held[3] = {};            // tilt X, twist, tilt Y in degrees while the clutch is off
	bool latched = false;

	// Motion state (engine thread)
	int slot = -1;
	uint32_t lastReports = 0;
	float sinceReport = 0.f;
	bool haveGravity = false;
	float up[3] = {0.f, 1.f, 0.f};   // world up in the controller's frame (unit)
	float twistDeg = 0.f;            // turn about up, integrated from the gyro
	float drift[3] = {};             // gyro offset left after calibration, learnt at rest (deg/s)
	float still = 0.f;               // s the controller has been at rest
	float ref[3] = {};               // tilt X, twist, tilt Y that read as 0
	float gyro[3] = {}, lin[3] = {};
	bool engaged = false;
	float energyEnv = 0.f;
	bool armed = true;
	float holdoff = 0.f;
	dsp::PulseGenerator trigPulse;
	dsp::SchmittTrigger zeroTrigger, clutchTrigger;
	dsp::BooleanTrigger zeroButton, clutchPress;
	float smoothed[OUTPUTS_LEN] = {};
	float scopeMax = 0.f, scopeTime = 0.f;
	dsp::ClockDivider divider;

	// Shown on the panel (engine thread writes, UI reads)
	std::atomic<bool> linked{false};
	float view[3] = {};           // tilt X, twist, tilt Y: -1..1 of their range
	float viewRangeDeg = 45.f;
	float spinPhase[3] = {};      // radians
	float viewMove[3] = {};       // -1..1
	float viewEnergy = 0.f;       // 0..1
	float flash = 0.f;            // s left of the TRIG flash
	float scope[SCOPE_N] = {};    // 0..1 (square root of g / SCOPE_FULL)
	std::atomic<int> scopePos{0};
	float viewThreshold = 0.5f;   // 0..1 on the scope

	DualSenseGyro() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		configSwitch(CLUTCH_PARAM, 0.f, 2.f, CLUTCH_HOLD, "Clutch", {"On (always follow)", "Hold the clutch button", "Latch (button turns it on and off)"});
		configButton(ZERO_PARAM, "Zero: the present pose is the centre");
		configParam(RANGE_PARAM, 10.f, 90.f, 45.f, "Tilt for the full range", "°")->description =
			"Tilt (and twist) in degrees that gives the full output range.";
		configParam(SMOOTH_PARAM, 0.f, 1.f, 0.1f, "Smoothing of TILT outputs", " ms", 0.f, 500.f);
		configParam(SENS_PARAM, 0.f, 1.f, 0.5f, "Shake sensitivity", "%", 0.f, 100.f)->description =
			"How hard a jolt fires TRIG: the dashed line on the scope.";
		configParam(SENS_ATT_PARAM, -1.f, 1.f, 0.f, "Shake sensitivity CV amount", "%", 0.f, 100.f);
		configInput(ZERO_INPUT, "Zero (trigger)");
		configInput(RANGE_INPUT, "Range CV");
		configInput(SMOOTH_INPUT, "Smoothing CV");
		configInput(CLUTCH_INPUT, "Clutch gate")->description =
			"Patched, it takes the place of the clutch button (HOLD and LATCH).";
		configInput(SENS_INPUT, "Shake sensitivity CV");
		configOutput(TILT_X_OUTPUT, "Tilt X (sideways, right is +)");
		configOutput(TWIST_OUTPUT, "Twist (turn about vertical, right is +)");
		configOutput(TILT_Y_OUTPUT, "Tilt Y (forwards is +)");
		configOutput(CLUTCH_OUTPUT, "Clutch on (gate)");
		configOutput(TRIG_OUTPUT, "Shake (trigger)");
		configOutput(ENERGY_OUTPUT, "Motion energy");
		const char* spin[3] = {"pitch", "yaw", "roll"};
		const char* axis[3] = {"X (right)", "Y (up)", "Z (towards you)"};
		for (int i = 0; i < 3; i++) {
			configOutput(SPIN_OUTPUT + i, std::string("Spin ") + spin[i] + " (angular velocity)");
			configOutput(MOVE_OUTPUT + i, std::string("Move ") + axis[i] + " (acceleration)");
		}
		for (int i = 0; i < OUTPUTS_LEN; i++)
			outputRange[i] = -1;
		for (int i = 0; i < INPUTS_LEN; i++)
			inputRange[i] = -1;
		divider.setDivision(16);
	}

	void onReset() override {
		clutchButton = ds::BTN_L1;
		clutchAll = false;
		outRange = RANGE_MIXED;
		inRange = 0;
		for (int i = 0; i < OUTPUTS_LEN; i++) {
			outputRange[i] = -1;
			invertOut[i] = false;
		}
		for (int i = 0; i < INPUTS_LEN; i++) {
			inputRange[i] = -1;
			invertIn[i] = false;
		}
		zero();
	}

	static bool isGate(int output) {
		return output == CLUTCH_OUTPUT || output == TRIG_OUTPUT;
	}
	static bool hasInputRange(int input) {
		return input == RANGE_INPUT || input == SMOOTH_INPUT || input == SENS_INPUT;
	}

	const Range& outputRangeOf(int output, bool moduleDefault = false) {
		int r = moduleDefault ? -1 : outputRange[output];
		if (r < 0)
			r = (outRange == RANGE_MIXED) ? (output == ENERGY_OUTPUT ? 0 : 1) : outRange;
		return ranges::get(r);
	}
	const Range& inputRangeOf(int input, bool moduleDefault = false) {
		int r = moduleDefault ? -1 : inputRange[input];
		return ranges::get(r < 0 ? inRange : r);
	}

	/** The input's voltage, inverted if the input is: CV within its range, gates 0 <-> 10 V. */
	float voltage(int input) {
		float v = inputs[input].getVoltage();
		if (!invertIn[input])
			return v;
		return hasInputRange(input) ? ranges::flip(v, inputRangeOf(input)) : ranges::flipGate(v);
	}

	/** Knob plus its CV (times its attenuverter, if any): the range's span covers the knob's
	travel; bipolar ranges centre on 0 V. */
	float knob(int param, int input, int att = -1) {
		ParamQuantity* pq = paramQuantities[param];
		float v = params[param].getValue();
		if (inputs[input].isConnected()) {
			const Range& r = inputRangeOf(input);
			float n = (voltage(input) - r.lo) / (r.hi - r.lo);
			if (r.bipolar())
				n -= 0.5f;
			if (att >= 0)
				n *= params[att].getValue();
			v += n * (pq->getMaxValue() - pq->getMinValue());
		}
		return clamp(v, pq->getMinValue(), pq->getMaxValue());
	}

	/** Tilt X, twist, tilt Y of the present pose in degrees. */
	void pose(float out[3]) {
		out[0] = deg(std::asin(clamp(-up[0], -1.f, 1.f)));
		out[1] = twistDeg;
		out[2] = deg(std::asin(clamp(-up[2], -1.f, 1.f)));
	}

	/** The present pose reads as 0. */
	void zero() {
		float p[3];
		pose(p);
		for (int i = 0; i < 3; i++) {
			ref[i] = p[i];
			held[i] = 0.f;
		}
	}

	/** One new sensor reading, h seconds after the one before. */
	void sense(const ds::State& st, float h) {
		ds::Calibration cal = ds::calibration(slot);
		float a[3];
		ds::motion(st, cal, gyro, a);
		float an = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
		// Drift: what the gyro reads while the controller lies still is offset, not turning.
		float g2 = 0.f;
		for (int i = 0; i < 3; i++)
			g2 += (gyro[i] - drift[i]) * (gyro[i] - drift[i]);
		bool rest = g2 < 2.f * 2.f && std::fabs(an - 1.f) < 0.05f;
		still = rest ? still + h : 0.f;
		if (still > STILL_TIME) {
			for (int i = 0; i < 3; i++)
				drift[i] += (gyro[i] - drift[i]) * clamp(h / DRIFT_TIME, 0.f, 1.f);
		}
		for (int i = 0; i < 3; i++)
			gyro[i] -= drift[i];
		if (!haveGravity) {
			if (an > 0.5f) {
				for (int i = 0; i < 3; i++)
					up[i] = a[i] / an;
				haveGravity = true;
			}
			return;
		}
		// The gyro turns the up vector (a world-fixed vector seen from the controller turns
		// the other way: du/dt = -w x u) ...
		float w[3] = {gyro[0] * (float) M_PI / 180.f, gyro[1] * (float) M_PI / 180.f, gyro[2] * (float) M_PI / 180.f};
		float c[3] = {w[1] * up[2] - w[2] * up[1], w[2] * up[0] - w[0] * up[2], w[0] * up[1] - w[1] * up[0]};
		for (int i = 0; i < 3; i++)
			up[i] -= c[i] * h;
		// ... and gravity pulls it back, trusted only when the controller is not being jolted.
		float trust = clamp(1.f - std::fabs(an - 1.f) * 4.f, 0.f, 1.f);
		float k = clamp(h / GRAVITY_TIME, 0.f, 1.f) * trust;
		if (an > 0.f) {
			for (int i = 0; i < 3; i++)
				up[i] += (a[i] / an - up[i]) * k;
		}
		float un = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
		for (int i = 0; i < 3; i++)
			up[i] /= un;
		// Turning right (clockwise from above) is a negative rotation about up.
		twistDeg -= (gyro[0] * up[0] + gyro[1] * up[1] + gyro[2] * up[2]) * h;
		for (int i = 0; i < 3; i++)
			lin[i] = a[i] - up[i];
	}

	void process(const ProcessArgs& args) override {
		if (!divider.process())
			return;
		float dt = args.sampleTime * divider.getDivision();

		Module* ds = dsFind(this);
		linked = (ds != NULL);
		int want = ds ? dsSlot(ds) : -1;
		if (want != slot) {
			slot = want;
			haveGravity = false;
			lastReports = 0;
		}
		ds::State st;
		bool ok = slot >= 0 && ds::read(slot, &st) && st.full;
		sinceReport += dt;
		bool fresh = ok && st.reports != lastReports;
		if (fresh) {
			sense(st, clamp(sinceReport, 0.001f, 0.05f));
			lastReports = st.reports;
			sinceReport = 0.f;
		}
		else if (sinceReport > 0.1f) {
			// No controller or no reports: nothing moves.
			for (int i = 0; i < 3; i++)
				gyro[i] = lin[i] = 0.f;
		}

		// Zero
		bool zeroNow = zeroButton.process(params[ZERO_PARAM].getValue() > 0.f);
		if (inputs[ZERO_INPUT].isConnected())
			zeroNow |= zeroTrigger.process(voltage(ZERO_INPUT), 0.1f, 1.f);
		if (zeroNow && haveGravity)
			zero();

		// Clutch
		int mode = clamp((int) std::round(params[CLUTCH_PARAM].getValue()), 0, 2);
		bool button;
		if (inputs[CLUTCH_INPUT].isConnected()) {
			clutchTrigger.process(voltage(CLUTCH_INPUT), 0.1f, 1.f);
			button = clutchTrigger.isHigh();
		}
		else
			button = ok && (st.buttons >> clutchButton) & 1;
		if (clutchPress.process(button))
			latched = !latched;
		bool was = engaged;
		engaged = haveGravity && (mode == CLUTCH_ON || (mode == CLUTCH_HOLD && button) || (mode == CLUTCH_LATCH && latched));
		float p[3];
		pose(p);
		if (engaged && !was) {
			for (int i = 0; i < 3; i++)
				ref[i] = p[i] - held[i];
		}
		if (engaged) {
			for (int i = 0; i < 3; i++)
				held[i] = p[i] - ref[i];
		}

		// Tilt group
		float rangeDeg = knob(RANGE_PARAM, RANGE_INPUT);
		viewRangeDeg = rangeDeg;
		float n[OUTPUTS_LEN] = {};
		for (int i = 0; i < 3; i++)
			n[TILT_X_OUTPUT + i] = clamp(held[i] / rangeDeg, -1.f, 1.f);

		// Shake, spin, move
		bool live = engaged || !clutchAll;
		float jolt = live ? std::sqrt(lin[0] * lin[0] + lin[1] * lin[1] + lin[2] * lin[2]) : 0.f;
		float spinMag = live ? std::sqrt(gyro[0] * gyro[0] + gyro[1] * gyro[1] + gyro[2] * gyro[2]) : 0.f;
		float threshold = 3.f * std::pow(0.05f, knob(SENS_PARAM, SENS_INPUT, SENS_ATT_PARAM));
		holdoff -= dt;
		if (jolt > threshold && armed && holdoff <= 0.f) {
			trigPulse.trigger(TRIG_TIME);
			flash = 0.08f;
			armed = false;
			holdoff = TRIG_HOLDOFF;
		}
		if (jolt < threshold * 0.6f)
			armed = true;
		float e = clamp(jolt / 1.5f + spinMag / 720.f, 0.f, 1.f);
		energyEnv += (e - energyEnv) * clamp(dt / (e > energyEnv ? 0.01f : 0.3f), 0.f, 1.f);
		n[ENERGY_OUTPUT] = energyEnv;
		for (int i = 0; i < 3; i++) {
			n[SPIN_OUTPUT + i] = live ? clamp(gyro[i] / SPIN_FULL, -1.f, 1.f) : 0.f;
			n[MOVE_OUTPUT + i] = live ? clamp(lin[i] / MOVE_FULL, -1.f, 1.f) : 0.f;
		}

		// Smoothing: SMOOTH for the tilt group, a few ms against the 250 Hz steps for the rest
		float tiltTau = knob(SMOOTH_PARAM, SMOOTH_INPUT) * 0.5f;
		for (int o = 0; o < OUTPUTS_LEN; o++) {
			if (isGate(o))
				continue;
			float tau = (o <= TILT_Y_OUTPUT) ? std::max(tiltTau, 0.004f) : 0.004f;
			smoothed[o] += (n[o] - smoothed[o]) * clamp(dt / tau, 0.f, 1.f);
			const Range& r = outputRangeOf(o);
			float u = (o == ENERGY_OUTPUT) ? smoothed[o] : (smoothed[o] + 1.f) / 2.f;
			float v = r.lo + u * (r.hi - r.lo);
			outputs[o].setVoltage(invertOut[o] ? ranges::flip(v, r) : v);
		}
		bool trig = trigPulse.process(dt);
		outputs[CLUTCH_OUTPUT].setVoltage(engaged != invertOut[CLUTCH_OUTPUT] ? 10.f : 0.f);
		outputs[TRIG_OUTPUT].setVoltage(trig != invertOut[TRIG_OUTPUT] ? 10.f : 0.f);

		// Panel
		for (int i = 0; i < 3; i++) {
			view[i] = smoothed[TILT_X_OUTPUT + i];
			viewMove[i] = smoothed[MOVE_OUTPUT + i];
			if (live)
				spinPhase[i] = std::fmod(spinPhase[i] + gyro[i] * dt * (float) M_PI / 180.f, 2.f * (float) M_PI);
		}
		viewEnergy = energyEnv;
		flash = std::max(flash - dt, 0.f);
		viewThreshold = std::sqrt(clamp(threshold / SCOPE_FULL, 0.f, 1.f));
		scopeMax = std::max(scopeMax, jolt);
		scopeTime += dt;
		if (scopeTime >= SCOPE_TIME / SCOPE_N) {
			int pos = (scopePos + 1) % SCOPE_N;
			scope[pos] = std::sqrt(clamp(scopeMax / SCOPE_FULL, 0.f, 1.f));
			scopePos = pos;
			scopeMax = 0.f;
			scopeTime = 0.f;
		}
	}

	json_t* dataToJson() override {
		json_t* rootJ = json_object();
		json_object_set_new(rootJ, "clutchButton", json_integer(clutchButton));
		json_object_set_new(rootJ, "clutchAll", json_boolean(clutchAll));
		json_object_set_new(rootJ, "latched", json_boolean(latched));
		json_t* heldJ = json_array();
		for (int i = 0; i < 3; i++)
			json_array_append_new(heldJ, json_real(held[i]));
		json_object_set_new(rootJ, "held", heldJ);
		json_object_set_new(rootJ, "outRange", json_integer(outRange));
		json_t* outJ = json_array();
		for (int i = 0; i < OUTPUTS_LEN; i++)
			json_array_append_new(outJ, json_integer(outputRange[i]));
		json_object_set_new(rootJ, "outputRange", outJ);
		json_object_set_new(rootJ, "inRange", json_integer(inRange));
		json_t* inJ = json_array();
		for (int i = 0; i < INPUTS_LEN; i++)
			json_array_append_new(inJ, json_integer(inputRange[i]));
		json_object_set_new(rootJ, "inputRange", inJ);
		json_object_set_new(rootJ, "invertOut", ranges::boolsToJson(invertOut, OUTPUTS_LEN));
		json_object_set_new(rootJ, "invertIn", ranges::boolsToJson(invertIn, INPUTS_LEN));
		coloursToJson(rootJ);
		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		coloursFromJson(rootJ);
		if (json_t* j = json_object_get(rootJ, "clutchButton"))
			clutchButton = clamp((int) json_integer_value(j), 0, ds::BTN_PAD);
		if (json_t* j = json_object_get(rootJ, "clutchAll"))
			clutchAll = json_boolean_value(j);
		if (json_t* j = json_object_get(rootJ, "latched"))
			latched = json_boolean_value(j);
		json_t* heldJ = json_object_get(rootJ, "held");
		for (int i = 0; i < 3; i++) {
			if (json_t* j = json_array_get(heldJ, i))
				held[i] = json_number_value(j);
		}
		if (json_t* j = json_object_get(rootJ, "outRange"))
			outRange = clamp((int) json_integer_value(j), 0, RANGE_MIXED);
		json_t* outJ = json_object_get(rootJ, "outputRange");
		for (int i = 0; i < OUTPUTS_LEN; i++) {
			if (json_t* j = json_array_get(outJ, i))
				outputRange[i] = clamp((int) json_integer_value(j), -1, RANGE_N - 1);
		}
		if (json_t* j = json_object_get(rootJ, "inRange"))
			inRange = clamp((int) json_integer_value(j), 0, RANGE_N - 1);
		json_t* inJ = json_object_get(rootJ, "inputRange");
		for (int i = 0; i < INPUTS_LEN; i++) {
			if (json_t* j = json_array_get(inJ, i))
				inputRange[i] = clamp((int) json_integer_value(j), -1, RANGE_N - 1);
		}
		ranges::boolsFromJson(json_object_get(rootJ, "invertOut"), invertOut, OUTPUTS_LEN);
		ranges::boolsFromJson(json_object_get(rootJ, "invertIn"), invertIn, INPUTS_LEN);
	}
};


namespace {

// Layout in px from the Figma design (RANDOM / Dualsense, "DualSense Gyro"), 18 HP = 270 px.
const float CX = 135.f;
const float L[3] = {36.f, 70.f, 104.f};
const float R[3] = {166.f, 200.f, 234.f};
const float LABEL = 9.f;                       // lettering size
const float HEAD_Y = 40.f;                     // TILT, CLUTCH
const float TILT_Y = 100.f;                    // centre of the tilt drawing (x = L[1])
const float RING_R = 43.18f, RING_W = 2.3f;    // outer ring
const float DISC_R = 34.46f;                   // inner circle: the tilt dot stays inside it, the twist marker rides on it
const float LINE_W = 1.2f;                     // circle, cross and rules
const float SWITCH_Y = 56.f, HOLD_Y = 71.f;
const float SWITCH_HALF_W = 14.2f, SWITCH_GAP = 4.f;
const float BUTTON_BOX_X = 152.19f, BUTTON_BOX_W = 34.23f, BUTTON_BOX_H = 18.f;  // clutch button window
/** Clutch button names for the little window; the face buttons are drawn as symbols. */
const char* const BUTTON_LABELS[ds::BTN_PAD + 1] = {
	"", "", "", "", "L1", "R1", "L3", "R3", "UP", "DOWN", "LEFT", "RIGHT",
	"CREATE", "OPTIONS", "PS", "MUTE", "CLICK"};
const float KNOB_LABEL_Y = 90.f, KNOB_Y = 108.f, KNOB_JACK_Y = 140.f;
const float OUT_LABEL_Y = 164.f, OUT_Y = 182.f;  // TILT outputs and the clutch gate row
const float RULE1_Y = 208.5f, RULE2_Y = 273.5f, RULE_X0 = 25.f, RULE_X1 = 245.f;
const float SHAKE_LABEL_Y = 222.f, SHAKE_Y = 240.f, SHAKE_PREVIEW_Y = 260.f;
const float SENS_ATT_Y = 258.5f;                // SENS attenuverter, between its knob and jack
const float SCOPE_W = 64.f, SCOPE_H = 18.f;     // frame; the trace uses 60 x 14 inside it
const float BOTTOM_HEAD_Y = 287.f, BOTTOM_LABEL_Y = 302.f, BOTTOM_Y = 320.f, BOTTOM_PREVIEW_Y = 340.f;
const float ORBIT_R = 5.5f;                     // SPIN orbits, MOVE Z ring
const float DIM = 0.25f;                        // alpha of unlit indicators

NVGcolor alpha(NVGcolor c, float a) {
	c.a *= a;
	return c;
}

void circle(NVGcontext* vg, float x, float y, float r, NVGcolor col, float width) {
	nvgBeginPath(vg);
	nvgCircle(vg, x, y, r);
	nvgStrokeColor(vg, col);
	nvgStrokeWidth(vg, width);
	nvgStroke(vg);
}

void line(NVGcontext* vg, float x0, float y0, float x1, float y1, NVGcolor col, float width) {
	nvgBeginPath(vg);
	nvgMoveTo(vg, x0, y0);
	nvgLineTo(vg, x1, y1);
	nvgStrokeColor(vg, col);
	nvgStrokeWidth(vg, width);
	nvgLineCap(vg, NVG_ROUND);
	nvgStroke(vg);
}

void paintGyro(NVGcontext* vg, NVGcolor bg, NVGcolor fg) {
	using panelkit::text;
	NVGcolor ink = panelkit::ink(bg);
	nvgFillColor(vg, fg);
	text(vg, true, 14.f, CX, 17.72f, "DualSense Gyro");

	// Tilt drawing in the foreground colour; rules in the rule colour
	circle(vg, L[1], TILT_Y, RING_R, fg, RING_W);
	circle(vg, L[1], TILT_Y, DISC_R, fg, LINE_W);
	line(vg, L[1] - DISC_R, TILT_Y, L[1] + DISC_R, TILT_Y, fg, LINE_W);
	line(vg, L[1], TILT_Y - DISC_R, L[1], TILT_Y + DISC_R, fg, LINE_W);
	line(vg, RULE_X0, RULE1_Y, RULE_X1, RULE1_Y, panelkit::ruleColor(bg), LINE_W);
	line(vg, RULE_X0, RULE2_Y, RULE_X1, RULE2_Y, panelkit::ruleColor(bg), LINE_W);

	// Unlit parts of the indicators
	NVGcolor dim = alpha(ink, DIM);
	nvgBeginPath(vg);
	nvgRoundedRect(vg, CX - SCOPE_W / 2 + 0.4f, SHAKE_Y - SCOPE_H / 2 + 0.4f, SCOPE_W - 0.8f, SCOPE_H - 0.8f, 2.f);
	nvgRoundedRect(vg, BUTTON_BOX_X - BUTTON_BOX_W / 2 + 0.4f, SWITCH_Y - BUTTON_BOX_H / 2 + 0.4f, BUTTON_BOX_W - 0.8f, BUTTON_BOX_H - 0.8f, 2.f);
	nvgStrokeColor(vg, dim);
	nvgStrokeWidth(vg, 0.8f);
	nvgStroke(vg);
	for (int i = 0; i < 3; i++)
		circle(vg, L[i], BOTTOM_PREVIEW_Y, ORBIT_R, dim, 0.8f);
	circle(vg, R[2], BOTTOM_PREVIEW_Y, ORBIT_R, dim, 0.8f);
	nvgFillColor(vg, dim);
	nvgBeginPath(vg);
	nvgRoundedRect(vg, R[0] - 8.f, BOTTOM_PREVIEW_Y - 0.6f, 16.f, 1.2f, 0.6f);
	nvgRoundedRect(vg, R[1] - 0.6f, BOTTOM_PREVIEW_Y - 8.f, 1.2f, 16.f, 0.6f);
	nvgFill(vg);

	// Lettering
	nvgFillColor(vg, ink);
	text(vg, true, LABEL, L[1], HEAD_Y, "TILT");
	text(vg, true, LABEL, R[1], HEAD_Y, "CLUTCH");
	text(vg, false, LABEL, R[1] - SWITCH_HALF_W - SWITCH_GAP, SWITCH_Y, "ON", NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
	text(vg, false, LABEL, R[1] + SWITCH_HALF_W + SWITCH_GAP, SWITCH_Y, "LATCH", NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
	text(vg, false, LABEL, R[1], HOLD_Y, "HOLD");
	const char* knobs[3] = {"ZERO", "RANGE", "SMOOTH"};
	const char* tilt[3] = {"X", "TWIST", "Y"};
	for (int i = 0; i < 3; i++) {
		text(vg, false, LABEL, R[i], KNOB_LABEL_Y, knobs[i]);
		text(vg, false, LABEL, L[i], OUT_LABEL_Y, tilt[i]);
	}
	text(vg, false, LABEL, R[0], OUT_LABEL_Y, "IN");
	text(vg, true, LABEL, R[1], OUT_LABEL_Y, "GATE");
	text(vg, false, LABEL, R[2], OUT_LABEL_Y, "OUT");
	text(vg, false, LABEL, (L[0] + L[1]) / 2, SHAKE_LABEL_Y, "SENS");
	text(vg, true, LABEL, CX, SHAKE_LABEL_Y, "SHAKE");
	text(vg, false, LABEL, R[1], SHAKE_LABEL_Y, "TRIG");
	text(vg, false, LABEL, R[2], SHAKE_LABEL_Y, "ENERGY");
	text(vg, true, LABEL, L[1], BOTTOM_HEAD_Y, "SPIN");
	text(vg, true, LABEL, R[1], BOTTOM_HEAD_Y, "MOVE");
	const char* spin[3] = {"PITCH", "YAW", "ROLL"};
	const char* move[3] = {"X", "Y", "Z"};
	for (int i = 0; i < 3; i++) {
		text(vg, false, LABEL, L[i], BOTTOM_LABEL_Y, spin[i]);
		text(vg, false, LABEL, R[i], BOTTOM_LABEL_Y, move[i]);
	}
}

void dot(NVGcontext* vg, float x, float y, float d, NVGcolor col) {
	nvgBeginPath(vg);
	nvgCircle(vg, x, y, d / 2);
	nvgFillColor(vg, col);
	nvgFill(vg);
}

/** Face button symbol (△ ○ ✕ □) as a shape, about the size of bold 9 px lettering. */
void faceSymbol(NVGcontext* vg, int b, float cx, float cy, NVGcolor col) {
	nvgSave(vg);
	nvgTranslate(vg, cx, cy);
	nvgScale(vg, 1.5f, 1.5f);
	nvgBeginPath(vg);
	switch (b) {
		case ds::BTN_TRIANGLE:
			nvgMoveTo(vg, 0.f, -2.5f);
			nvgLineTo(vg, 2.7f, 2.1f);
			nvgLineTo(vg, -2.7f, 2.1f);
			nvgClosePath(vg);
			break;
		case ds::BTN_CIRCLE:
			nvgCircle(vg, 0.f, 0.f, 2.5f);
			break;
		case ds::BTN_CROSS:
			nvgMoveTo(vg, -2.2f, -2.2f);
			nvgLineTo(vg, 2.2f, 2.2f);
			nvgMoveTo(vg, 2.2f, -2.2f);
			nvgLineTo(vg, -2.2f, 2.2f);
			break;
		case ds::BTN_SQUARE:
			nvgRect(vg, -2.3f, -2.3f, 4.6f, 4.6f);
			break;
	}
	nvgLineJoin(vg, NVG_MITER);
	nvgLineCap(vg, NVG_BUTT);
	nvgStrokeColor(vg, col);
	nvgStrokeWidth(vg, 1.f);
	nvgStroke(vg);
	nvgRestore(vg);
}

/** The clutch button window: the chosen button, GATE when GATE IN takes its place, dimmed when
the clutch is ON and needs no button. */
void drawClutchButton(NVGcontext* vg, DualSenseGyro* module, NVGcolor fg, NVGcolor dim) {
	int button = ds::BTN_L1;
	bool gate = false, unused = false;
	if (module) {
		button = clamp(module->clutchButton, 0, ds::BTN_PAD);
		gate = module->inputs[DualSenseGyro::CLUTCH_INPUT].isConnected();
		unused = (int) std::round(module->params[DualSenseGyro::CLUTCH_PARAM].getValue()) == DualSenseGyro::CLUTCH_ON;
	}
	NVGcolor col = unused ? dim : fg;
	const char* s = gate ? "GATE" : BUTTON_LABELS[button];
	if (!s[0]) {
		faceSymbol(vg, button, BUTTON_BOX_X, SWITCH_Y, col);
		return;
	}
	std::shared_ptr<window::Font> f = panelkit::font(true);
	if (!f || f->handle < 0)
		return;
	// Shrink long names (OPTIONS, CREATE) until they fit the window.
	float size = LABEL, room = BUTTON_BOX_W - 5.f;
	nvgFontFaceId(vg, f->handle);
	nvgFontSize(vg, size);
	nvgTextLetterSpacing(vg, 0.f);
	float w = nvgTextBounds(vg, 0.f, 0.f, s, NULL, NULL);
	if (w > room)
		size *= room / w;
	nvgFillColor(vg, col);
	panelkit::text(vg, true, size, BUTTON_BOX_X, SWITCH_Y, s);
}

/** Everything that moves: tilt dot and twist marker, clutch light, scope, TRIG flash, ENERGY
meter, SPIN orbits, MOVE bars. */
struct Indicators : widget::TransparentWidget {
	DualSenseGyro* module = NULL;

	void drawLayer(const DrawArgs& args, int layer) override {
		if (layer != 1)
			return;
		NVGcontext* vg = args.vg;
		NVGcolor fg = panelkit::fgColor(module);
		NVGcolor ink = alpha(panelkit::ink(panelkit::bgColor(module)), 0.9f);
		NVGcolor dim = alpha(panelkit::ink(panelkit::bgColor(module)), DIM);

		// Browser preview: a still pose like the one in the design.
		float view[3] = {0.3f, 0.35f, 0.25f}, move[3] = {0.6f, 0.75f, 0.2f}, phase[3] = {-2.4f, 0.35f, 1.65f};
		float energy = 0.6f, rangeDeg = 45.f, threshold = 0.5f;
		bool engaged = true, flash = true;
		if (module) {
			for (int i = 0; i < 3; i++) {
				view[i] = module->view[i];
				move[i] = module->viewMove[i];
				phase[i] = module->spinPhase[i];
			}
			energy = module->viewEnergy;
			rangeDeg = module->viewRangeDeg;
			threshold = module->viewThreshold;
			engaged = module->engaged;
			flash = module->flash > 0.f;
		}

		// Tilt dot inside the inner circle, twist marker on it (0 at the top)
		float tx = view[0], ty = view[2];
		float len = std::sqrt(tx * tx + ty * ty);
		if (len > 1.f) {
			tx /= len;
			ty /= len;
		}
		dot(vg, L[1] + tx * DISC_R, TILT_Y - ty * DISC_R, 6.f, ink);
		float a = (-90.f + view[1] * rangeDeg) * M_PI / 180.f;
		dot(vg, L[1] + DISC_R * std::cos(a), TILT_Y + DISC_R * std::sin(a), 5.f, ink);

		// Clutch light and button window
		dot(vg, R[1], OUT_Y, 6.f, engaged ? fg : dim);
		drawClutchButton(vg, module, fg, dim);

		// Scope: last two seconds of jolts, SENS threshold dashed
		float x0 = CX - 30.f, w = 60.f, base = SHAKE_Y + 6.f, h = 14.f;
		nvgBeginPath(vg);
		for (int i = 0; i < SCOPE_N; i++) {
			float v;
			if (module)
				v = module->scope[(module->scopePos + 1 + i) % SCOPE_N];
			else {
				const float demo[8] = {0.05f, 0.08f, 0.04f, 0.55f, 0.2f, 0.06f, 0.7f, 0.9f};
				v = (i % 9 == 0) ? demo[(i / 9) % 8] : 0.05f + 0.03f * (i % 3);
			}
			float x = x0 + w * i / (SCOPE_N - 1);
			float y = base - v * h;
			if (i == 0)
				nvgMoveTo(vg, x, y);
			else
				nvgLineTo(vg, x, y);
		}
		nvgStrokeColor(vg, ink);
		nvgStrokeWidth(vg, 1.f);
		nvgLineJoin(vg, NVG_ROUND);
		nvgLineCap(vg, NVG_ROUND);
		nvgStroke(vg);
		float ty0 = base - threshold * h;
		nvgBeginPath(vg);
		for (float x = 0.f; x < w; x += 4.f) {
			nvgMoveTo(vg, x0 + x, ty0);
			nvgLineTo(vg, x0 + std::min(x + 2.f, w), ty0);
		}
		nvgStrokeColor(vg, alpha(fg, 0.9f));
		nvgStrokeWidth(vg, 0.8f);
		nvgLineCap(vg, NVG_BUTT);
		nvgStroke(vg);

		// TRIG flash, ENERGY meter
		dot(vg, R[1], SHAKE_PREVIEW_Y, 3.4f, flash ? fg : dim);
		int lit = (int) std::round(energy * 5.f);
		for (int i = 0; i < 5; i++)
			dot(vg, R[2] + (i - 2) * 5.f, SHAKE_PREVIEW_Y, 2.8f, i < lit ? ink : dim);

		// SPIN: a dot orbiting as fast as the controller turns
		for (int i = 0; i < 3; i++)
			dot(vg, L[i] + ORBIT_R * std::cos(phase[i]), BOTTOM_PREVIEW_Y + ORBIT_R * std::sin(phase[i]), 3.f, ink);

		// MOVE: X sideways bar, Y vertical bar (up is +), Z dot that grows towards you
		float mx = move[0] * 8.f, my = move[1] * 8.f;
		nvgBeginPath(vg);
		nvgRoundedRect(vg, R[0] + std::min(mx, 0.f) - 1.2f, BOTTOM_PREVIEW_Y - 1.2f, std::fabs(mx) + 2.4f, 2.4f, 1.2f);
		nvgRoundedRect(vg, R[1] - 1.2f, BOTTOM_PREVIEW_Y - std::max(my, 0.f) - 1.2f, 2.4f, std::fabs(my) + 2.4f, 1.2f);
		nvgFillColor(vg, ink);
		nvgFill(vg);
		dot(vg, R[2], BOTTOM_PREVIEW_Y, 5.5f + move[2] * 5.f, ink);
	}
};

/** Output with its own range in the right-click menu (not the gates). */
struct OutPort : ThemedPJ301MPort {
	void appendContextMenu(ui::Menu* menu) override {
		DualSenseGyro* module = dynamic_cast<DualSenseGyro*>(this->module);
		if (!module)
			return;
		ranges::appendInvertItem(menu, &module->invertOut[portId], true);
		if (DualSenseGyro::isGate(portId))
			return;
		menu->addChild(new ui::MenuSeparator);
		menu->addChild(createMenuLabel("Voltage range"));
		ranges::appendJackMenu(menu, &module->outputRange[portId], module->outputRangeOf(portId, true).name);
	}
};

/** CV input with its own range in the right-click menu (not the gates). */
struct InPort : ThemedPJ301MPort {
	void appendContextMenu(ui::Menu* menu) override {
		DualSenseGyro* module = dynamic_cast<DualSenseGyro*>(this->module);
		if (!module)
			return;
		ranges::appendInvertItem(menu, &module->invertIn[portId], false);
		if (!DualSenseGyro::hasInputRange(portId))
			return;
		menu->addChild(new ui::MenuSeparator);
		menu->addChild(createMenuLabel("Voltage range"));
		ranges::appendJackMenu(menu, &module->inputRange[portId], module->inputRangeOf(portId, true).name);
	}
};

} // namespace


struct DualSenseGyroWidget : ModuleWidget {
	panelkit::Art* art = NULL;

	DualSenseGyroWidget(DualSenseGyro* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/DualSenseGyro.svg")));
		art = panelkit::installArt(this, paintGyro);

		addChild(createWidget<ThemedScrew>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ThemedScrew>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		using G = DualSenseGyro;
		auto in = [&](float x, float y, int id) {
			addInput(createInputCentered<InPort>(Vec(x, y), module, id));
		};
		auto out = [&](float x, float y, int id) {
			addOutput(createOutputCentered<OutPort>(Vec(x, y), module, id));
		};
		auto knob = [&](float x, float y, int id) {
			addParam(createParamCentered<RoundSmallBlackKnob>(Vec(x, y), module, id));
		};

		addParam(createParamCentered<CKSSThreeHorizontal>(Vec(R[1], SWITCH_Y), module, G::CLUTCH_PARAM));
		addParam(createParamCentered<VCVButton>(Vec(R[0], KNOB_Y), module, G::ZERO_PARAM));
		knob(R[1], KNOB_Y, G::RANGE_PARAM);
		knob(R[2], KNOB_Y, G::SMOOTH_PARAM);
		in(R[0], KNOB_JACK_Y, G::ZERO_INPUT);
		in(R[1], KNOB_JACK_Y, G::RANGE_INPUT);
		in(R[2], KNOB_JACK_Y, G::SMOOTH_INPUT);

		out(L[0], OUT_Y, G::TILT_X_OUTPUT);
		out(L[1], OUT_Y, G::TWIST_OUTPUT);
		out(L[2], OUT_Y, G::TILT_Y_OUTPUT);
		in(R[0], OUT_Y, G::CLUTCH_INPUT);
		out(R[2], OUT_Y, G::CLUTCH_OUTPUT);

		knob(L[0], SHAKE_Y, G::SENS_PARAM);
		addParam(createParamCentered<Trimpot>(Vec((L[0] + L[1]) / 2, SENS_ATT_Y), module, G::SENS_ATT_PARAM));
		in(L[1], SHAKE_Y, G::SENS_INPUT);
		out(R[1], SHAKE_Y, G::TRIG_OUTPUT);
		out(R[2], SHAKE_Y, G::ENERGY_OUTPUT);

		for (int i = 0; i < 3; i++) {
			out(L[i], BOTTOM_Y, G::SPIN_OUTPUT + i);
			out(R[i], BOTTOM_Y, G::MOVE_OUTPUT + i);
		}

		Indicators* ind = createWidget<Indicators>(Vec(0, 0));
		ind->box.size = box.size;
		ind->module = module;
		addChild(ind);
	}

	void step() override {
		ModuleWidget::step();
		panelkit::updateArt(this, art);
	}

	void appendContextMenu(Menu* menu) override {
		DualSenseGyro* module = getModule<DualSenseGyro>();
		if (!module)
			return;
		menu->addChild(new MenuSeparator);
		if (!module->linked)
			menu->addChild(createMenuLabel("Not linked: place it in the row of DualSense panels"));
		panelkit::appendColourMenu(menu, module, dsFamily());

		menu->addChild(new MenuSeparator);
		menu->addChild(createSubmenuItem("Clutch button", dsButtonName(module->clutchButton), [=](Menu* menu) {
			for (int b = 0; b <= ds::BTN_PAD; b++) {
				menu->addChild(createCheckMenuItem(dsButtonName(b), "",
					[=]() { return module->clutchButton == b; },
					[=]() { module->clutchButton = b; }));
			}
		}));
		menu->addChild(createMenuLabel("A patched GATE IN replaces the button"));
		menu->addChild(createBoolPtrMenuItem("Clutch off also silences SHAKE, SPIN, MOVE", "", &module->clutchAll));

		menu->addChild(new MenuSeparator);
		menu->addChild(createSubmenuItem("CV output range", moduleRangeName(module->outRange), [=](Menu* menu) {
			menu->addChild(createMenuLabel("Module default"));
			for (int r = 0; r <= RANGE_MIXED; r++) {
				menu->addChild(createCheckMenuItem(moduleRangeName(r), "",
					[=]() { return module->outRange == r; },
					[=]() { module->outRange = r; }));
			}
			menu->addChild(new MenuSeparator);
			menu->addChild(createMenuItem("Set every output to the module default", "", [=]() {
				for (int i = 0; i < DualSenseGyro::OUTPUTS_LEN; i++) module->outputRange[i] = -1;
			}));
			menu->addChild(createMenuLabel("Single outputs: right-click a jack"));
		}));
		menu->addChild(createSubmenuItem("CV input range", ranges::get(module->inRange).name, [=](Menu* menu) {
			menu->addChild(createMenuLabel("Module default"));
			for (int r = 0; r < RANGE_N; r++) {
				menu->addChild(createCheckMenuItem(RANGES[r].name, "",
					[=]() { return module->inRange == r; },
					[=]() { module->inRange = r; }));
			}
			menu->addChild(new MenuSeparator);
			menu->addChild(createMenuItem("Set every input to the module default", "", [=]() {
				for (int i = 0; i < DualSenseGyro::INPUTS_LEN; i++) module->inputRange[i] = -1;
			}));
			menu->addChild(createMenuLabel("Single inputs: right-click a jack"));
		}));
	}
};


Model* modelDualSenseGyro = createModel<DualSenseGyro, DualSenseGyroWidget>("DualSenseGyro");
