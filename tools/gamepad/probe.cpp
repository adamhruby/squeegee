// Reads the first controller for a few seconds and prints what the parser sees.
//   clang++ -std=c++17 -O1 -Isrc tools/gamepad/probe.cpp src/GamepadHid.cpp -framework IOKit -framework CoreFoundation -o build/probe
#include "GamepadHid.hpp"
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <chrono>

int main(int argc, char** argv) {
	int seconds = argc > 1 ? atoi(argv[1]) : 3;
	gpad::acquire();
	std::this_thread::sleep_for(std::chrono::milliseconds(500));
	auto devs = gpad::devices();
	for (auto& d : devs)
		printf("slot %d: %s, %s, serial %s\n", d.slot, d.name.c_str(), d.bluetooth ? "Bluetooth" : "USB", d.serial.c_str());
	if (devs.empty()) {
		printf("no controller\n");
		gpad::release();
		return 1;
	}
	uint32_t first = 0;
	for (int t = 0; t <= seconds * 4; t++) {
		gpad::State s;
		gpad::read(devs[0].slot, &s);
		if (t == 0)
			first = s.reports;
		printf("%s LX %3d LY %3d RX %3d RY %3d L2 %3d R2 %3d buttons %05x touch %d(%4d,%4d) %d(%4d,%4d) accel %6d %6d %6d bat %d%%%s reports %u\n",
			s.full ? "full " : "short", s.lx, s.ly, s.rx, s.ry, s.l2, s.r2, s.buttons,
			s.touch[0].down, s.touch[0].x, s.touch[0].y, s.touch[1].down, s.touch[1].x, s.touch[1].y,
			s.accel[0], s.accel[1], s.accel[2], s.battery, s.charging ? " charging" : "", s.reports);
		if (t == seconds * 4)
			printf("rate: %.0f reports/s\n", (s.reports - first) / (double) seconds);
		std::this_thread::sleep_for(std::chrono::milliseconds(250));
	}
	gpad::release();
	return 0;
}
