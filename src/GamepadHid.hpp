#pragma once
// Finds supported controllers and reads their input reports on a background thread.
// macOS: IOKit HID. Windows: SetupAPI and hid.dll. Linux: hidraw (needs a udev rule).

#include "GamepadReport.hpp"
#include <string>
#include <vector>

namespace gpad {

const int SLOT_N = 8;

struct DeviceInfo {
	int slot;
	std::string serial;  // stable id (the controller's MAC address), may be empty
	std::string name;    // the product name the system reports
	bool bluetooth;
};

/** Reference counted: the first acquire() starts the HID thread, the last release() stops it. */
void acquire();
void release();

/** Connected controllers. Any thread, but meant for the UI thread. */
std::vector<DeviceInfo> devices();

/** Latest state of the controller in a slot. Cheap, safe from the engine thread.
Returns false when the slot is empty. */
bool read(int slot, State* out);

/** Motion sensor calibration of the controller in a slot (typical values until it is read). */
Calibration calibration(int slot);

/** What the controller should show and do. */
struct Output {
	uint8_t rumbleHeavy;     // left motor, low frequency, 0..255
	uint8_t rumbleLight;     // right motor, high frequency, 0..255
	uint8_t trigger[2][11];  // adaptive trigger effect of L2, R2: mode byte, then its parameters
	uint8_t r, g, b;         // lightbar
	uint8_t playerLeds;      // the five LEDs under the touchpad, bit 0 = leftmost
	uint8_t muteLed;         // 0 off, 1 on, 2 pulsing
};

/** Any thread, cheap: the HID thread sends it when it changes (at most every 8 ms over USB,
16 ms over Bluetooth). */
void write(int slot, const Output& out);

/** Output reports the HID thread sent to the controller in a slot, and how many failed. */
void outputStats(int slot, int* sent, int* failed);

/** Diagnostics from the HID thread (controller found, open failed, report sizes, each output
report): one line per call. Set it before acquire(). Without a sink they go to stderr, and
only when the environment variable GPAD_DEBUG is set. */
void setDebugLog(void (*sink)(const char* line));

/** Any thread: nobody drives the slot any more. The controller gets one last report with
rumble, trigger effects and LEDs off; the lightbar keeps its colour. */
void releaseOutput(int slot);

} // namespace gpad
