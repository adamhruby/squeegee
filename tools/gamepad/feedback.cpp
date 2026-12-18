// Feedback test without Rack: rumble, lightbar, player LEDs, mute LED, R2 resistance.
//   clang++ -std=c++17 -I src tools/gamepad/feedback.cpp src/GamepadHid.cpp -framework IOKit -framework CoreFoundation -o /tmp/ds-feedback
#include "GamepadHid.hpp"
#include <cstdio>
#include <thread>
#include <chrono>
using namespace std::chrono_literals;

int main() {
	gpad::acquire();
	std::this_thread::sleep_for(1500ms);
	auto devs = gpad::devices();
	if (devs.empty()) {
		printf("no controller\n");
		gpad::release();
		return 1;
	}
	int slot = devs[0].slot;
	printf("slot %d %s %s\n", slot, devs[0].serial.c_str(), devs[0].bluetooth ? "BT" : "USB");
	gpad::Output o = {};
	o.trigger[0][0] = 0x05;
	// R2: resistance (feedback 0x21) from zone 3 on, strength 6 of 8
	uint16_t zones = 0;
	uint32_t force = 0;
	for (int i = 3; i < 10; i++) {
		zones |= 1 << i;
		force |= (uint32_t) (6 - 1) << (3 * i);
	}
	uint8_t* t = o.trigger[1];
	t[0] = 0x21;
	t[1] = zones & 0xff;
	t[2] = zones >> 8;
	t[3] = force & 0xff;
	t[4] = (force >> 8) & 0xff;
	t[5] = (force >> 16) & 0xff;
	t[6] = (force >> 24) & 0xff;
	o.r = 255; o.g = 47; o.b = 146;
	o.playerLeds = 0x15;
	o.muteLed = 1;
	o.rumbleHeavy = 160;
	gpad::write(slot, o);
	printf("rumble heavy + lightbar strawberry + LEDs + R2 resistance\n");
	std::this_thread::sleep_for(500ms);
	o.rumbleHeavy = 0;
	o.rumbleLight = 160;
	gpad::write(slot, o);
	std::this_thread::sleep_for(500ms);
	o.rumbleLight = 0;
	gpad::write(slot, o);
	printf("press R2 now (5 s)\n");
	std::this_thread::sleep_for(5000ms);
	gpad::releaseOutput(slot);
	std::this_thread::sleep_for(200ms);
	gpad::release();
	printf("released\n");
}
