// Gamepad test without Rack, for beta testers: does the plugin's controller code find the
// controller, read it and drive its feedback on this computer? Same code as the plugin
// (src/GamepadHid.cpp). Prints to the console and to padtest-log.txt in the current folder.
//
// Builds (from the plugin folder; tools/gamepad/cross-build.sh makes all of them):
//   macOS:   clang++ -std=c++17 -O2 -arch arm64 -arch x86_64 -I src tools/gamepad/padtest.cpp src/GamepadHid.cpp
//                -framework IOKit -framework CoreFoundation -o padtest-mac
//   Windows: x86_64-w64-mingw32-g++-posix -std=c++17 -O2 -static -I src tools/gamepad/padtest.cpp
//                src/GamepadHid.cpp -lsetupapi -o padtest-windows.exe
//   Linux:   g++ -std=c++17 -O2 -static-libstdc++ -static-libgcc -pthread -I src
//                tools/gamepad/padtest.cpp src/GamepadHid.cpp -o padtest-linux
//
//   padtest --no-wait    does not wait for Enter at the end

#include "GamepadHid.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

#if defined(_WIN32)
static const char* SYSTEM = "Windows";
#elif defined(__APPLE__)
static const char* SYSTEM = "macOS";
#elif defined(__linux__)
static const char* SYSTEM = "Linux";
#else
static const char* SYSTEM = "unknown system";
#endif

static FILE* logFile = NULL;
static std::mutex sayMutex;

/** A line to the console and the log file. */
static void say(const char* fmt, ...) {
	char line[1000];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	std::lock_guard<std::mutex> lock(sayMutex);
	printf("%s\n", line);
	fflush(stdout);
	if (logFile) {
		fprintf(logFile, "%s\n", line);
		fflush(logFile);
	}
}

static void hidLine(const char* line) {
	say("    [hid] %s", line);
}

static const char* BUTTON_NAMES[gpad::BTN_N] = {
	"CROSS", "CIRCLE", "SQUARE", "TRIANGLE", "L1", "R1", "L3", "R3",
	"UP", "DOWN", "LEFT", "RIGHT", "CREATE", "OPTIONS", "PS", "MUTE", "PAD", "TOUCH1", "TOUCH2",
};

static std::string buttonList(uint32_t mask) {
	std::string s;
	for (int i = 0; i < gpad::BTN_N; i++) {
		if (mask & (1u << i)) {
			if (!s.empty())
				s += " ";
			s += BUTTON_NAMES[i];
		}
	}
	return s.empty() ? "-" : s;
}

/** R2 trigger resistance from zone 3 on, strength 6 of 8 (effect 0x21). */
static void resistance(uint8_t* t) {
	uint16_t zones = 0;
	uint32_t force = 0;
	for (int i = 3; i < 10; i++) {
		zones |= 1 << i;
		force |= (uint32_t) (6 - 1) << (3 * i);
	}
	t[0] = 0x21;
	t[1] = zones & 0xff;
	t[2] = zones >> 8;
	t[3] = force & 0xff;
	t[4] = (force >> 8) & 0xff;
	t[5] = (force >> 16) & 0xff;
	t[6] = (force >> 24) & 0xff;
}

static void step(int slot, gpad::Output& o, const char* what, std::chrono::milliseconds time) {
	say("  %s", what);
	gpad::write(slot, o);
	std::this_thread::sleep_for(time);
}

static int finish(bool wait, int code) {
	if (logFile)
		fclose(logFile);
	if (wait) {
		printf("\nThe same text is in padtest-log.txt. Press Enter to close.\n");
		fflush(stdout);
		getchar();
	}
	return code;
}

int main(int argc, char** argv) {
	bool wait = !(argc > 1 && std::strcmp(argv[1], "--no-wait") == 0);
	logFile = fopen("padtest-log.txt", "w");
	say("Gamepad test (Squeegee plugin), %s, built %s", SYSTEM, __DATE__);
	say("Connect the controller by USB or Bluetooth. Close other controller tools");
	say("(DS4Windows, HidHide, Steam Input) if the controller is not found.");
	say("");

	gpad::setDebugLog(hidLine);
	gpad::acquire();

	// 1. Find
	say("1. Looking for a controller (up to 20 s)...");
	std::vector<gpad::DeviceInfo> devs;
	for (auto t0 = Clock::now(); Clock::now() - t0 < 20s; ) {
		devs = gpad::devices();
		if (!devs.empty())
			break;
		std::this_thread::sleep_for(200ms);
	}
	if (devs.empty()) {
		say("   NOT FOUND. Is it connected and switched on? The [hid] lines above say what");
		say("   the computer offered. \"generic gamepad\" there means something (CrossOver/Wine,");
		say("   Steam Input, DS4Windows) hides the real controller behind a stand-in.");
		gpad::release();
		return finish(wait, 1);
	}
	for (const gpad::DeviceInfo& d : devs)
		say("   found: slot %d, \"%s\", id %s, %s", d.slot, d.name.c_str(), d.serial.empty() ? "(none)" : d.serial.c_str(), d.bluetooth ? "Bluetooth" : "USB");
	int slot = devs[0].slot;
	bool bluetooth = devs[0].bluetooth;
	gpad::Calibration cal = gpad::calibration(slot);
	say("   motion calibration: gyro %.4f %.4f %.4f deg/s per step, accel %.6f g per step",
		cal.gyroScale[0], cal.gyroScale[1], cal.gyroScale[2], cal.accelScale[0]);
	say("");

	// 2. Input
	say("2. Input for 10 s: press every button, move both sticks, pull L2 and R2, touch");
	say("   the touchpad, tilt and shake the controller.");
	gpad::State st;
	gpad::read(slot, &st);
	uint32_t firstReports = st.reports;
	uint32_t seen = 0;
	int lo[4] = {255, 255, 255, 255}, hi[4] = {0, 0, 0, 0};
	int l2max = 0, r2max = 0;
	float gyroMax = 0.f, accelMin = 99.f, accelMax = 0.f;
	bool full = false;
	auto t0 = Clock::now(), lastPrint = t0;
	while (Clock::now() - t0 < 10s) {
		std::this_thread::sleep_for(10ms);
		if (!gpad::read(slot, &st)) {
			say("   controller disappeared");
			break;
		}
		seen |= st.buttons;
		const uint8_t axes[4] = {st.lx, st.ly, st.rx, st.ry};
		for (int i = 0; i < 4; i++) {
			lo[i] = std::min<int>(lo[i], axes[i]);
			hi[i] = std::max<int>(hi[i], axes[i]);
		}
		l2max = std::max<int>(l2max, st.l2);
		r2max = std::max<int>(r2max, st.r2);
		full = full || st.full;
		float g[3], a[3];
		gpad::motion(st, cal, g, a);
		float gn = std::sqrt(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]);
		float an = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
		if (st.full) {
			gyroMax = std::max(gyroMax, gn);
			accelMin = std::min(accelMin, an);
			accelMax = std::max(accelMax, an);
		}
		if (Clock::now() - lastPrint > 1s) {
			lastPrint = Clock::now();
			float secs = std::chrono::duration<float>(lastPrint - t0).count();
			say("   %4.1f s  %5.0f reports/s  sticks %3d %3d %3d %3d  L2 %3d R2 %3d  gyro %6.1f deg/s  accel %.2f g  battery %d%%  buttons: %s",
				secs, (st.reports - firstReports) / std::max(secs, 0.001f), st.lx, st.ly, st.rx, st.ry, st.l2, st.r2, gn, an, st.battery, buttonList(st.buttons).c_str());
		}
	}
	uint32_t reports = st.reports - firstReports;
	say("   reports: %u in 10 s (%.0f per second)%s", reports, reports / 10.f, reports < 100 ? "  <- TOO FEW" : "");
	say("   buttons seen: %s", buttonList(seen).c_str());
	uint32_t missing = ((1u << gpad::BTN_N) - 1) & ~seen;
	say("   buttons not seen: %s", buttonList(missing).c_str());
	say("   sticks: LX %d..%d  LY %d..%d  RX %d..%d  RY %d..%d (full travel is 0..255)", lo[0], hi[0], lo[1], hi[1], lo[2], hi[2], lo[3], hi[3]);
	say("   triggers: L2 up to %d, R2 up to %d (full pull is 255)", l2max, r2max);
	if (full)
		say("   motion: gravity %.2f..%.2f g (about 1.00 at rest), fastest turn %.0f deg/s", accelMin, accelMax, gyroMax);
	else {
		say("   motion: NO full reports (no touchpad, no motion). Over Bluetooth this means the");
		say("   controller stayed in its short report mode.");
	}
	say("");

	// 3. Feedback
	say("3. Feedback: watch and feel the controller.");
	gpad::Output o = {};
	o.trigger[0][0] = 0x05;
	o.trigger[1][0] = 0x05;
	o.r = 255;
	step(slot, o, "lightbar red", 700ms);
	o.r = 0;
	o.g = 255;
	step(slot, o, "lightbar green", 700ms);
	o.g = 0;
	o.b = 255;
	step(slot, o, "lightbar blue", 700ms);
	for (int n = 1; n <= 5; n++) {
		o.playerLeds = (uint8_t) ((1 << n) - 1);
		gpad::write(slot, o);
		std::this_thread::sleep_for(250ms);
	}
	say("  player LEDs 1 to 5 under the touchpad");
	o.muteLed = 1;
	step(slot, o, "mute LED on", 800ms);
	o.rumbleHeavy = 180;
	step(slot, o, "heavy rumble (left, deep)", 1000ms);
	o.rumbleHeavy = 0;
	o.rumbleLight = 180;
	step(slot, o, "light rumble (right, fine)", 1000ms);
	o.rumbleLight = 0;
	resistance(o.trigger[1]);
	step(slot, o, "R2 resistance: press R2 now (5 s), it should push back from a third of the way", 5000ms);
	gpad::releaseOutput(slot);
	std::this_thread::sleep_for(300ms);
	int sent = 0, failed = 0;
	gpad::outputStats(slot, &sent, &failed);
	say("   output reports: %d sent, %d failed", sent, failed);
	say("");

	gpad::release();
	say("Summary: %s, %s, input %s, motion %s, feedback %s.", SYSTEM, bluetooth ? "Bluetooth" : "USB",
		reports >= 100 ? "ok" : "PROBLEM", full ? "ok" : "PROBLEM", (sent > 0 && failed == 0) ? "sent ok" : "PROBLEM");
	say("Please also say which lights, rumbles and the R2 resistance you actually saw and felt.");
	return finish(wait, 0);
}
