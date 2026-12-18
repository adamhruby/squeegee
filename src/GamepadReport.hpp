#pragma once
// Input report parser for the supported controller. No Rack dependency (also used by tools/gamepad/probe.cpp).
//
// Report layout (Linux drivers/hid/hid-playstation.c, checked against a real controller):
//   USB        report 0x01, 64 bytes, payload from byte 1
//   Bluetooth  report 0x31, 78 bytes, payload from byte 2, CRC32 in the last 4 bytes.
//              Until the host reads feature report 0x05 the controller sends a short
//              DualShock-like report 0x01 (10 bytes): sticks, buttons, triggers only.
// Payload (p[0] = first payload byte):
//   0..3 sticks LX LY RX RY (0..255, Y grows downwards), 4..5 L2 R2 (0..255), 6 counter,
//   7 d-pad (low nibble: 0 N .. 7 NW, 8 none) + square cross circle triangle (bits 4..7),
//   8 L1 R1 L2 R2 Create Options L3 R3, 9 PS, touchpad click, Mute,
//   15..20 gyro xyz int16 (1024 = 1 deg/s), 21..26 accel xyz int16 (8192 = 1 g),
//   32..35 / 36..39 touch points (bit 7 of byte 0 set = not touching, 12-bit x 0..1919,
//   12-bit y 0..1079), 52 battery (low nibble level 0..10, high nibble 0 discharging,
//   1 charging, 2 full).

#include <cstdint>
#include <cstring>
#include <algorithm>

namespace gpad {

/** Button bits in State::buttons. The order is also the module's button order. */
enum Button {
	BTN_CROSS,
	BTN_CIRCLE,
	BTN_SQUARE,
	BTN_TRIANGLE,
	BTN_L1,
	BTN_R1,
	BTN_L3,
	BTN_R3,
	BTN_UP,
	BTN_DOWN,
	BTN_LEFT,
	BTN_RIGHT,
	BTN_CREATE,
	BTN_OPTIONS,
	BTN_PS,
	BTN_MUTE,
	BTN_PAD,     // touchpad click
	BTN_TOUCH1,  // finger 1 on the touchpad
	BTN_TOUCH2,  // finger 2 on the touchpad
	BTN_N
};

const int TOUCH_W = 1920;
const int TOUCH_H = 1080;

struct Touch {
	bool down;
	uint16_t x, y;
};

struct State {
	bool full;  // full report (touchpad and motion valid)
	uint8_t lx, ly, rx, ry, l2, r2;
	uint32_t buttons;
	Touch touch[2];
	int16_t gyro[3];
	int16_t accel[3];
	int battery;  // percent, -1 unknown
	bool charging;
	uint32_t reports;  // reports received so far
};

inline int16_t le16(const uint8_t* b) {
	return (int16_t) (uint16_t) (b[0] | (b[1] << 8));
}

inline void parseButtons(uint8_t b0, uint8_t b1, uint8_t b2, uint32_t* out) {
	uint32_t m = 0;
	auto set = [&](int bit, bool on) {
		if (on)
			m |= 1u << bit;
	};
	int d = b0 & 0x0f;
	set(BTN_UP, d == 7 || d == 0 || d == 1);
	set(BTN_RIGHT, d == 1 || d == 2 || d == 3);
	set(BTN_DOWN, d == 3 || d == 4 || d == 5);
	set(BTN_LEFT, d == 5 || d == 6 || d == 7);
	set(BTN_SQUARE, b0 & 0x10);
	set(BTN_CROSS, b0 & 0x20);
	set(BTN_CIRCLE, b0 & 0x40);
	set(BTN_TRIANGLE, b0 & 0x80);
	set(BTN_L1, b1 & 0x01);
	set(BTN_R1, b1 & 0x02);
	set(BTN_CREATE, b1 & 0x10);
	set(BTN_OPTIONS, b1 & 0x20);
	set(BTN_L3, b1 & 0x40);
	set(BTN_R3, b1 & 0x80);
	set(BTN_PS, b2 & 0x01);
	set(BTN_PAD, b2 & 0x02);
	set(BTN_MUTE, b2 & 0x04);
	*out = m;
}

/** Parses one input report (report id in r[0]) into s. Returns false if it is
not an input report of the controller. Fields a short report lacks keep their previous values. */
inline bool parseReport(const uint8_t* r, int len, State* s) {
	const uint8_t* p;
	bool full;
	if (r[0] == 0x01 && len >= 64) {
		p = r + 1;
		full = true;
	}
	else if (r[0] == 0x31 && len >= 78) {
		p = r + 2;
		full = true;
	}
	else if (r[0] == 0x01 && len >= 10) {
		// Bluetooth before the switch to full reports
		p = r + 1;
		s->full = false;
		s->lx = p[0];
		s->ly = p[1];
		s->rx = p[2];
		s->ry = p[3];
		parseButtons(p[4], p[5], p[6], &s->buttons);
		s->l2 = p[7];
		s->r2 = p[8];
		s->touch[0].down = false;
		s->touch[1].down = false;
		s->reports++;
		return true;
	}
	else {
		return false;
	}
	s->full = full;
	s->lx = p[0];
	s->ly = p[1];
	s->rx = p[2];
	s->ry = p[3];
	s->l2 = p[4];
	s->r2 = p[5];
	parseButtons(p[7], p[8], p[9], &s->buttons);
	for (int i = 0; i < 3; i++) {
		s->gyro[i] = le16(p + 15 + 2 * i);
		s->accel[i] = le16(p + 21 + 2 * i);
	}
	for (int i = 0; i < 2; i++) {
		const uint8_t* t = p + 32 + 4 * i;
		s->touch[i].down = !(t[0] & 0x80);
		s->touch[i].x = (uint16_t) (t[1] | ((t[2] & 0x0f) << 8));
		s->touch[i].y = (uint16_t) ((t[2] >> 4) | (t[3] << 4));
		if (s->touch[i].down)
			s->buttons |= 1u << (BTN_TOUCH1 + i);
	}
	uint8_t st = p[52];
	int level = st & 0x0f;
	int charge = st >> 4;
	s->battery = (charge == 2) ? 100 : std::min(level * 10 + 5, 100);
	s->charging = (charge == 1);
	s->reports++;
	return true;
}

/** Motion sensor calibration (feature report 0x05). Turns raw readings into deg/s and g. */
struct Calibration {
	float gyroBias[3];   // raw
	float gyroScale[3];  // deg/s per raw step
	float accelBias[3];  // raw
	float accelScale[3]; // g per raw step
};

/** Typical values (16.4 steps per deg/s, 8192 steps per g), used until the report is read. */
inline void defaultCalibration(Calibration* c) {
	for (int i = 0; i < 3; i++) {
		c->gyroBias[i] = 0.f;
		c->gyroScale[i] = 1.f / 16.384f;
		c->accelBias[i] = 0.f;
		c->accelScale[i] = 1.f / 8192.f;
	}
}

/** Parses feature report 0x05 (report id in b[0]), as Linux hid-playstation does:
gyro bias pitch yaw roll, gyro +/- references per axis, gyro speed +/- (deg/s for the
references), accel +/- references per axis. Keeps the defaults for implausible values. */
inline void parseCalibration(const uint8_t* b, int len, Calibration* c) {
	defaultCalibration(c);
	if (len < 35 || b[0] != 0x05)
		return;
	auto v = [&](int i) { return (float) le16(b + 1 + 2 * i); };
	float speed = v(9) + v(10);
	for (int i = 0; i < 3; i++) {
		float plus = v(3 + 2 * i), minus = v(4 + 2 * i);
		if (speed > 0.f && plus - minus > 1000.f) {
			c->gyroBias[i] = v(i);
			c->gyroScale[i] = speed / (plus - minus);
		}
		float aPlus = v(11 + 2 * i), aMinus = v(12 + 2 * i);
		if (aPlus - aMinus > 1000.f) {
			c->accelBias[i] = (aPlus + aMinus) / 2.f;
			c->accelScale[i] = 2.f / (aPlus - aMinus);
		}
	}
}

/** Angular velocity in deg/s and acceleration in g. Axes: X right, Y up out of the face,
Z towards the player; rotations right-handed (pitch about X, yaw about Y, roll about Z). */
inline void motion(const State& s, const Calibration& c, float gyro[3], float accel[3]) {
	for (int i = 0; i < 3; i++) {
		gyro[i] = (s.gyro[i] - c.gyroBias[i]) * c.gyroScale[i];
		accel[i] = (s.accel[i] - c.accelBias[i]) * c.accelScale[i];
	}
}

} // namespace gpad
