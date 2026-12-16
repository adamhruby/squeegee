#pragma once
// The CV range choice used on every CV jack of these modules (the same as the APC mini's):
// a default for the whole module in its menu, and per jack in the jack's right-click menu.
// Every jack, CV or gate, can also be inverted from its right-click menu: a CV is mirrored
// within its range (0..10 V becomes 10..0 V, -5..+5 V becomes +5..-5 V), a gate swaps 0 and
// 10 V.
#include "plugin.hpp"

namespace ranges {

struct Range {
	const char* name;
	float lo, hi;
	bool bipolar() const {
		return lo < 0.f;
	}
};

const Range RANGES[] = {
	{"0 to 10 V", 0.f, 10.f},
	{"-5 to +5 V", -5.f, 5.f},
	{"0 to +5 V", 0.f, 5.f},
	{"0 to +1 V", 0.f, 1.f},
	{"-1 to +1 V", -1.f, 1.f},
};
const int RANGE_N = sizeof(RANGES) / sizeof(RANGES[0]);

inline const Range& get(int r) {
	return RANGES[clamp(r, 0, RANGE_N - 1)];
}

/** Check items "Module default (...)" and every range for the jack whose choice is *choice
(-1 = module default). */
inline void appendJackMenu(ui::Menu* menu, int* choice, const std::string& defaultName) {
	menu->addChild(createCheckMenuItem("Module default (" + defaultName + ")", "",
		[=]() { return *choice < 0; },
		[=]() { *choice = -1; }));
	for (int r = 0; r < RANGE_N; r++) {
		menu->addChild(createCheckMenuItem(RANGES[r].name, "",
			[=]() { return *choice == r; },
			[=]() { *choice = r; }));
	}
}

/** A voltage mirrored within its range: lo and hi swap places. */
inline float flip(float v, const Range& r) {
	return r.lo + r.hi - v;
}

/** A gate voltage seen inverted: 0 V reads as 10 V and 10 V as 0 V. */
inline float flipGate(float v) {
	return 10.f - v;
}

/** The jack's "Invert input" / "Invert output" item. */
inline void appendInvertItem(ui::Menu* menu, bool* invert, bool output) {
	menu->addChild(new ui::MenuSeparator);
	menu->addChild(createBoolPtrMenuItem(output ? "Invert output" : "Invert input", "", invert));
}

inline json_t* boolsToJson(const bool* b, int n) {
	json_t* j = json_array();
	for (int i = 0; i < n; i++)
		json_array_append_new(j, json_boolean(b[i]));
	return j;
}

/** Missing entries (older patches) stay as they are. */
inline void boolsFromJson(json_t* j, bool* b, int n) {
	for (int i = 0; i < n; i++) {
		if (json_t* e = json_array_get(j, i))
			b[i] = json_boolean_value(e);
	}
}

} // namespace ranges
