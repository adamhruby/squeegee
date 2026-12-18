// Build: clang++ -std=c++17 -O1 -Isrc tools/gamepad/watch.cpp src/GamepadHid.cpp -framework IOKit -framework CoreFoundation -o build/watch
// Logs changes only: buttons by name, sticks/triggers in steps, touch fingers.
#include "GamepadHid.hpp"
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <chrono>
#include <cmath>
static const char* N[] = {"Cross","Circle","Square","Triangle","L1","R1","L3","R3","Up","Down","Left","Right","Create","Options","PS","Mute","Pad","Touch1","Touch2"};
int main(int argc, char** argv) {
	int seconds = argc > 1 ? atoi(argv[1]) : 40;
	gpad::acquire();
	std::this_thread::sleep_for(std::chrono::milliseconds(500));
	auto devs = gpad::devices();
	if (devs.empty()) { printf("no controller\n"); return 1; }
	gpad::State last = {}; gpad::read(devs[0].slot, &last);
	int maxv[6] = {0}; const char* AN[6] = {"LX","LY","RX","RY","L2","R2"};
	int tmin[2][2] = {{9999,9999},{9999,9999}}, tmax[2][2] = {{-1,-1},{-1,-1}};
	auto t0 = std::chrono::steady_clock::now();
	while (std::chrono::steady_clock::now() - t0 < std::chrono::seconds(seconds)) {
		gpad::State s; if (!gpad::read(devs[0].slot, &s)) { printf("disconnected\n"); break; }
		uint32_t ch = s.buttons ^ last.buttons;
		double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
		for (int b = 0; b < gpad::BTN_N; b++) if (ch >> b & 1) printf("%5.1fs %s %s\n", t, N[b], (s.buttons >> b & 1) ? "down" : "up");
		int v[6] = {s.lx-128, s.ly-128, s.rx-128, s.ry-128, s.l2, s.r2};
		for (int i = 0; i < 6; i++) { int a = std::abs(v[i]); if (a > maxv[i]) maxv[i] = a; }
		for (int f = 0; f < 2; f++) if (s.touch[f].down) {
			tmin[f][0] = std::min(tmin[f][0], (int)s.touch[f].x); tmax[f][0] = std::max(tmax[f][0], (int)s.touch[f].x);
			tmin[f][1] = std::min(tmin[f][1], (int)s.touch[f].y); tmax[f][1] = std::max(tmax[f][1], (int)s.touch[f].y); }
		last = s; fflush(stdout);
		std::this_thread::sleep_for(std::chrono::milliseconds(4));
	}
	printf("max deflection:"); for (int i = 0; i < 6; i++) printf(" %s %d", AN[i], maxv[i]); printf("\n");
	for (int f = 0; f < 2; f++) printf("finger %d x %d..%d y %d..%d\n", f+1, tmin[f][0], tmax[f][0], tmin[f][1], tmax[f][1]);
	gpad::release();
}
