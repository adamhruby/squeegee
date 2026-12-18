#pragma once
// What the Gamepad modules share: finding each other in a row of panels, and the
// message from Gamepad to the Gates expander.
#include "plugin.hpp"
#include "GamepadReport.hpp"

/** The Gamepad family, for colour sync and for finding the Gamepad module in a row. */
inline std::vector<Model*> dsFamily() {
	return {modelGamepad, modelGamepadGates, modelGamepadFeedback, modelGamepadGyro};
}

/** The Gamepad module in self's row of Gamepad panels, or NULL (also when bypassed). */
inline Module* dsFind(Module* self) {
	std::vector<Model*> family = dsFamily();
	for (int dir = 0; dir < 2; dir++) {
		Module* m = self;
		for (int i = 0; i < 8; i++) {
			m = dir ? m->rightExpander.module : m->leftExpander.module;
			if (!m)
				break;
			if (m->model == modelGamepad)
				return m->isBypassed() ? NULL : m;
			if (std::find(family.begin(), family.end(), m->model) == family.end())
				break;
		}
	}
	return NULL;
}

/** For the Feedback and Gyro expanders (Gamepad.cpp). m must be a Gamepad module.
Controller slot the module follows, -1 when none. */
int dsSlot(Module* m);
/** True while MAP waits for a control or a parameter; *blinkOn is the MAP light's blink. */
bool dsMapWaiting(Module* m, bool* blinkOn);

/** Buttons that reach the Gates expander, in gpad::Button order (incl. the two touch fingers). */
const int DS_GATE_N = gpad::BTN_N;

/** "Cross", "D-pad up", "Touch 1", ... (Gamepad.cpp) */
std::string dsButtonName(int button);

/** Gamepad -> Gates expander, through Rack's expander double buffer. */
struct GamepadGatesMessage {
	bool valid;                    // false until the Gamepad module has written once
	bool gate[DS_GATE_N];          // button state (held / toggled on)
	uint32_t changes[DS_GATE_N];   // +1 on every state change, so a press and release
	                               // inside one engine tick still gives a trigger
};
