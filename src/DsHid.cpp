#include "DsHid.hpp"
#include <atomic>
#include <mutex>
#include <thread>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include <cstring>
#include <algorithm>
#include <string>
#include <vector>

namespace ds {

namespace {

struct Slot {
	std::atomic<bool> present{false};
	std::mutex mutex;  // guards state
	State state;
	Calibration calib;  // guarded by mutex
	// Written only on the HID thread while !present, read under infoMutex.
	std::string serial;
	std::string name;
	bool bluetooth = false;
	void* device = NULL;  // IOHIDDeviceRef
	uint8_t buffer[128];

	// Output (HID thread, except want/wantActive under outMutex)
	std::mutex outMutex;
	Output want;
	bool wantActive = false;
	Output sent;
	bool sentActive = false;
	bool sentValid = false;     // something was sent since the controller appeared
	bool vibrationV2 = false;   // firmware 2.21+: rumble through valid_flag2
	std::atomic<int> outSent{0}, outFailed{0};  // since the controller appeared
	int lastResult = -1;        // last output report: 1 sent, 0 failed, -1 none yet
	int outSize = 48;           // USB output report size (MaxOutputReportSize)
	uint8_t btSeq = 0;
	std::chrono::steady_clock::time_point lastSend;
};

Slot slots[SLOT_N];
std::mutex infoMutex;  // guards serial/name/bluetooth/device of all slots

std::mutex lifeMutex;
int refs = 0;
std::thread thread;
std::atomic<bool> stopFlag{false};

std::atomic<void (*)(const char*)> debugSink{NULL};

/** One line of diagnostics: to the sink, or to stderr when DS_DEBUG is set. */
void debugf(const char* fmt, ...) {
	void (*sink)(const char*) = debugSink;
	if (!sink && !std::getenv("DS_DEBUG"))
		return;
	char line[600];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	if (sink)
		sink(line);
	else
		fprintf(stderr, "ds: %s\n", line);
}

uint32_t crc32(const uint8_t* p, int n, uint32_t crc = 0xffffffffu) {
	for (int i = 0; i < n; i++) {
		crc ^= p[i];
		for (int k = 0; k < 8; k++)
			crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
	}
	return crc;
}

/** The 47 bytes shared by the USB and Bluetooth output reports (Linux hid-playstation.c,
struct dualsense_output_report_common; trigger effects as documented by the community). */
void buildCommon(uint8_t* c, const Output& o, bool active, bool firstReport, bool v2) {
	std::memset(c, 0, 47);
	c[0] = 0x02 | 0x04 | 0x08;      // haptics select, right and left trigger effect
	if (!v2)
		c[0] |= 0x01;               // compatible vibration
	c[1] = 0x01 | 0x10;             // mute LED, player LEDs
	if (active)
		c[1] |= 0x04;               // lightbar (left alone when released)
	if (v2)
		c[38] |= 0x04;              // compatible vibration 2
	if (firstReport) {
		c[38] |= 0x02;              // lightbar setup: fade out the blue start-up light
		c[41] = 0x02;
	}
	if (!active) {
		c[10] = 0x05;               // trigger effects off
		c[21] = 0x05;
		return;
	}
	c[2] = o.rumbleLight;
	c[3] = o.rumbleHeavy;
	c[8] = o.muteLed;
	std::memcpy(c + 10, o.trigger[1], 11);  // R2
	std::memcpy(c + 21, o.trigger[0], 11);  // L2
	c[42] = 0x00;                   // LED brightness: high
	c[43] = o.playerLeds & 0x1f;
	c[44] = o.r;
	c[45] = o.g;
	c[46] = o.b;
}

void clearState(State* s) {
	std::memset(s, 0, sizeof(State));
	s->lx = s->ly = s->rx = s->ry = 128;
	s->battery = -1;
}

// Each platform part below defines these two.
/** Reads feature report `id` into buf (buf[0] = id). Its length, or -1. */
int getFeature(Slot* slot, uint8_t id, uint8_t* buf, int cap);
/** Sends an output report, buf[0] = its id. */
bool sendReport(Slot* slot, const uint8_t* buf, int len);

/** HID thread, for a controller that just appeared in `slot` (device, name, bluetooth and
outSize set; serial if the platform knows it): reads its MAC address, firmware and motion
calibration. */
void setupSlot(Slot* slot) {
	{
		std::lock_guard<std::mutex> lock(slot->mutex);
		clearState(&slot->state);
	}
	if (slot->serial.empty()) {
		// Feature report 0x09 (pairing info) holds the controller's MAC address in bytes 1..6,
		// lowest byte first: the same address the controller has over Bluetooth, so a patch
		// finds it either way.
		uint8_t info[64] = {};
		if (getFeature(slot, 0x09, info, sizeof(info)) >= 7) {
			char mac[18];
			snprintf(mac, sizeof(mac), "%02x:%02x:%02x:%02x:%02x:%02x", info[6], info[5], info[4], info[3], info[2], info[1]);
			std::lock_guard<std::mutex> lock(infoMutex);
			slot->serial = mac;
		}
		else
			debugf("pairing info (feature 0x09) unreadable: no MAC address");
	}
	{
		// Firmware info (feature report 0x20): the update version decides how rumble is sent.
		uint8_t fw[64] = {};
		int len = getFeature(slot, 0x20, fw, sizeof(fw));
		bool v2 = len >= 46 && (fw[44] | (fw[45] << 8)) >= 0x0215;
		if (len >= 46)
			debugf("firmware: update version %04x, %s rumble", fw[44] | (fw[45] << 8), v2 ? "new" : "compatible");
		else
			debugf("firmware info (feature 0x20) unreadable (%d bytes)", len);
		std::lock_guard<std::mutex> lock(slot->outMutex);
		slot->outSent = 0;
		slot->outFailed = 0;
		slot->lastResult = -1;
		slot->vibrationV2 = v2;
		slot->sentValid = false;
		slot->sentActive = false;
		slot->btSeq = 0;
	}
	{
		// Motion sensor calibration. Over Bluetooth reading it also switches the controller
		// from the short report 0x01 to the full report 0x31 (touchpad, motion).
		uint8_t feature[64] = {};
		Calibration calib;
		int len = getFeature(slot, 0x05, feature, sizeof(feature));
		if (len > 0)
			parseCalibration(feature, len, &calib);
		else {
			defaultCalibration(&calib);
			debugf("motion calibration (feature 0x05) unreadable: typical values");
		}
		std::lock_guard<std::mutex> lock(slot->mutex);
		slot->calib = calib;
	}
}

/** HID thread: sends each slot's wanted output when it changed and the rate allows. */
void flushOutputs() {
	auto now = std::chrono::steady_clock::now();
	for (int i = 0; i < SLOT_N; i++) {
		Slot* slot = &slots[i];
		if (!slot->present || !slot->device)
			continue;
		Output o;
		bool active;
		{
			std::lock_guard<std::mutex> lock(slot->outMutex);
			o = slot->want;
			active = slot->wantActive;
		}
		if (!active && !slot->sentActive)
			continue;  // never driven, or already released
		bool same = slot->sentValid && active == slot->sentActive && (!active || std::memcmp(&o, &slot->sent, sizeof(Output)) == 0);
		if (same)
			continue;
		// Failed reports are retried at the same pace (at most every 8 or 16 ms).
		auto gap = std::chrono::milliseconds(slot->bluetooth ? 16 : 8);
		if ((slot->sentValid || slot->lastResult == 0) && now - slot->lastSend < gap)
			continue;

		uint8_t buf[78] = {};
		bool ok;
		if (slot->bluetooth) {
			buf[0] = 0x31;
			buf[1] = (uint8_t) (slot->btSeq << 4);
			slot->btSeq = (slot->btSeq + 1) & 0x0f;
			buf[2] = 0x10;
			buildCommon(buf + 3, o, active, !slot->sentValid, slot->vibrationV2);
			uint8_t seed = 0xa2;
			uint32_t crc = ~crc32(buf, 74, crc32(&seed, 1));
			buf[74] = crc & 0xff;
			buf[75] = (crc >> 8) & 0xff;
			buf[76] = (crc >> 16) & 0xff;
			buf[77] = (crc >> 24) & 0xff;
			ok = sendReport(slot, buf, 78);
		}
		else {
			buf[0] = 0x02;
			buildCommon(buf + 1, o, active, !slot->sentValid, slot->vibrationV2);
			ok = sendReport(slot, buf, std::min(slot->outSize, (int) sizeof(buf)));
		}
		slot->lastSend = now;
		// Logged when the result changes, not for every report.
		if ((int) ok != slot->lastResult)
			debugf("output reports slot %d: %s", i, ok ? "sent" : "FAILED (retrying, logged again when they work)");
		slot->lastResult = ok;
		(ok ? slot->outSent : slot->outFailed)++;
		if (ok) {
			slot->sent = o;
			slot->sentActive = active;
			slot->sentValid = true;
		}
	}
}

/** HID thread, when stopping: leaves no rumble or trigger effect behind. */
void releaseAll() {
	for (int i = 0; i < SLOT_N; i++) {
		std::lock_guard<std::mutex> lock(slots[i].outMutex);
		slots[i].wantActive = false;
	}
	for (int k = 0; k < 3; k++) {
		flushOutputs();
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	}
}

} // namespace

} // namespace ds


#if defined(__APPLE__)

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/hid/IOHIDManager.h>

namespace ds {
namespace {

const int VENDOR_SONY = 0x054c;
const int PRODUCT_DUALSENSE = 0x0ce6;
const int PRODUCT_DUALSENSE_EDGE = 0x0df2;

std::string cfString(IOHIDDeviceRef dev, CFStringRef key) {
	CFTypeRef v = IOHIDDeviceGetProperty(dev, key);
	if (!v || CFGetTypeID(v) != CFStringGetTypeID())
		return "";
	char buf[256];
	if (!CFStringGetCString((CFStringRef) v, buf, sizeof(buf), kCFStringEncodingUTF8))
		return "";
	return buf;
}

void onReport(void* context, IOReturn result, void* sender, IOHIDReportType type, uint32_t reportId, uint8_t* report, CFIndex length) {
	Slot* slot = (Slot*) context;
	if (result != kIOReturnSuccess || length < 1)
		return;
	std::lock_guard<std::mutex> lock(slot->mutex);
	parseReport(report, (int) length, &slot->state);
}

void onMatch(void* context, IOReturn result, void* sender, IOHIDDeviceRef dev) {
	Slot* slot = NULL;
	{
		std::lock_guard<std::mutex> lock(infoMutex);
		for (int i = 0; i < SLOT_N; i++) {
			if (slots[i].device == dev)
				return;  // already known
		}
		for (int i = 0; i < SLOT_N; i++) {
			if (!slots[i].device) {
				slot = &slots[i];
				break;
			}
		}
		if (!slot)
			return;
		CFRetain(dev);
		slot->device = dev;
		slot->serial = cfString(dev, CFSTR(kIOHIDSerialNumberKey));
		slot->name = cfString(dev, CFSTR(kIOHIDProductKey));
		if (slot->name.empty())
			slot->name = "DualSense";
		std::string transport = cfString(dev, CFSTR(kIOHIDTransportKey));
		slot->bluetooth = (transport.find("Bluetooth") != std::string::npos);
	}
	{
		int size = 48;
		CFTypeRef v = IOHIDDeviceGetProperty(dev, CFSTR(kIOHIDMaxOutputReportSizeKey));
		if (v && CFGetTypeID(v) == CFNumberGetTypeID())
			CFNumberGetValue((CFNumberRef) v, kCFNumberIntType, &size);
		std::lock_guard<std::mutex> lock(slot->outMutex);
		slot->outSize = std::max(48, std::min(size, 64));
	}
	debugf("opened %s, %s", slot->name.c_str(), slot->bluetooth ? "Bluetooth" : "USB");
	IOHIDDeviceRegisterInputReportCallback(dev, slot->buffer, sizeof(slot->buffer), onReport, slot);
	// Over USB macOS reports no serial number: setupSlot reads the MAC address.
	setupSlot(slot);
	slot->present = true;
}

void onRemove(void* context, IOReturn result, void* sender, IOHIDDeviceRef dev) {
	std::lock_guard<std::mutex> lock(infoMutex);
	for (int i = 0; i < SLOT_N; i++) {
		Slot* slot = &slots[i];
		if (slot->device != dev)
			continue;
		slot->present = false;
		slot->device = NULL;
		slot->serial.clear();
		slot->name.clear();
		CFRelease(dev);
	}
}

int getFeature(Slot* slot, uint8_t id, uint8_t* buf, int cap) {
	buf[0] = id;
	CFIndex len = cap;
	if (IOHIDDeviceGetReport((IOHIDDeviceRef) slot->device, kIOHIDReportTypeFeature, id, buf, &len) != kIOReturnSuccess)
		return -1;
	return (int) len;
}

bool sendReport(Slot* slot, const uint8_t* buf, int len) {
	return IOHIDDeviceSetReport((IOHIDDeviceRef) slot->device, kIOHIDReportTypeOutput, buf[0], buf, len) == kIOReturnSuccess;
}

CFDictionaryRef matching(int product) {
	int vendor = VENDOR_SONY;
	CFNumberRef v = CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &vendor);
	CFNumberRef p = CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &product);
	const void* keys[] = {CFSTR(kIOHIDVendorIDKey), CFSTR(kIOHIDProductIDKey)};
	const void* values[] = {v, p};
	CFDictionaryRef d = CFDictionaryCreate(kCFAllocatorDefault, keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	CFRelease(v);
	CFRelease(p);
	return d;
}

void run() {
	IOHIDManagerRef mgr = IOHIDManagerCreate(kCFAllocatorDefault, kIOHIDOptionsTypeNone);
	CFDictionaryRef m1 = matching(PRODUCT_DUALSENSE);
	CFDictionaryRef m2 = matching(PRODUCT_DUALSENSE_EDGE);
	const void* list[] = {m1, m2};
	CFArrayRef multiple = CFArrayCreate(kCFAllocatorDefault, list, 2, &kCFTypeArrayCallBacks);
	IOHIDManagerSetDeviceMatchingMultiple(mgr, multiple);
	CFRelease(multiple);
	CFRelease(m1);
	CFRelease(m2);
	IOHIDManagerRegisterDeviceMatchingCallback(mgr, onMatch, NULL);
	IOHIDManagerRegisterDeviceRemovalCallback(mgr, onRemove, NULL);
	IOHIDManagerScheduleWithRunLoop(mgr, CFRunLoopGetCurrent(), kCFRunLoopDefaultMode);
	// Non-exclusive: macOS (Game Controller framework) and Rack's own gamepad driver keep
	// reading the controller too.
	IOHIDManagerOpen(mgr, kIOHIDOptionsTypeNone);

	while (!stopFlag) {
		CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.004, false);
		flushOutputs();
	}
	releaseAll();

	IOHIDManagerUnscheduleFromRunLoop(mgr, CFRunLoopGetCurrent(), kCFRunLoopDefaultMode);
	IOHIDManagerClose(mgr, kIOHIDOptionsTypeNone);
	{
		std::lock_guard<std::mutex> lock(infoMutex);
		for (int i = 0; i < SLOT_N; i++) {
			Slot* slot = &slots[i];
			slot->present = false;
			if (slot->device)
				CFRelease((IOHIDDeviceRef) slot->device);
			slot->device = NULL;
			slot->serial.clear();
			slot->name.clear();
		}
	}
	CFRelease(mgr);
}

} // namespace
} // namespace ds

#elif defined(_WIN32)

// Windows: SetupAPI finds the HID devices; hid.dll (loaded at run time, as hidapi does, so
// the build needs no Driver Kit headers) reads their attributes and feature reports; reads
// and writes are overlapped file I/O.

#ifndef NOMINMAX
#define NOMINMAX  // keep std::min and std::max
#endif
#include <windows.h>
#include <setupapi.h>
#include <cctype>
#include <set>

namespace ds {
namespace {

const int VENDOR_SONY = 0x054c;
const int PRODUCT_DUALSENSE = 0x0ce6;
const int PRODUCT_DUALSENSE_EDGE = 0x0df2;
const LONG HIDP_STATUS_SUCCESS = 0x00110000;

struct HiddAttributes {
	ULONG Size;
	USHORT VendorID;
	USHORT ProductID;
	USHORT VersionNumber;
};

struct HidpCaps {
	USHORT Usage;
	USHORT UsagePage;
	USHORT InputReportByteLength;
	USHORT OutputReportByteLength;
	USHORT FeatureReportByteLength;
	USHORT Reserved[17];
	USHORT counts[10];
};

struct HidDll {
	HMODULE dll = NULL;
	void (__stdcall* GetHidGuid)(GUID*) = NULL;
	BOOLEAN (__stdcall* GetAttributes)(HANDLE, HiddAttributes*) = NULL;
	BOOLEAN (__stdcall* GetProductString)(HANDLE, PVOID, ULONG) = NULL;
	BOOLEAN (__stdcall* GetSerialNumberString)(HANDLE, PVOID, ULONG) = NULL;
	BOOLEAN (__stdcall* GetFeature)(HANDLE, PVOID, ULONG) = NULL;
	BOOLEAN (__stdcall* GetPreparsedData)(HANDLE, void**) = NULL;
	BOOLEAN (__stdcall* FreePreparsedData)(void*) = NULL;
	LONG (__stdcall* GetCaps)(void*, HidpCaps*) = NULL;

	template <typename T>
	bool get(T* fn, const char* name) {
		*fn = (T) (void*) GetProcAddress(dll, name);
		return *fn != NULL;
	}
	bool load() {
		if (dll)
			return true;
		dll = LoadLibraryA("hid.dll");
		if (!dll)
			return false;
		bool ok = get(&GetHidGuid, "HidD_GetHidGuid") && get(&GetAttributes, "HidD_GetAttributes")
			&& get(&GetProductString, "HidD_GetProductString") && get(&GetSerialNumberString, "HidD_GetSerialNumberString")
			&& get(&GetFeature, "HidD_GetFeature") && get(&GetPreparsedData, "HidD_GetPreparsedData")
			&& get(&FreePreparsedData, "HidD_FreePreparsedData") && get(&GetCaps, "HidP_GetCaps");
		if (!ok) {
			FreeLibrary(dll);
			dll = NULL;
		}
		return ok;
	}
};
HidDll hid;

/** Slot::device on Windows. */
struct WinDev {
	std::string path;
	HANDLE handle = INVALID_HANDLE_VALUE;
	OVERLAPPED readOl = {};
	OVERLAPPED writeOl = {};
	bool reading = false;           // a read is pending into `in`
	std::vector<uint8_t> in;        // InputReportByteLength
	int outLength = 0;              // OutputReportByteLength: every write is exactly this long
	int featureLength = 0;          // FeatureReportByteLength
};

std::set<std::string> rejected;     // Sony HID devices that are not a DualSense gamepad

std::string narrow(const wchar_t* w) {
	char buf[256];
	int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, buf, sizeof(buf), NULL, NULL);
	return n > 0 ? std::string(buf) : std::string();
}

int getFeature(Slot* slot, uint8_t id, uint8_t* buf, int cap) {
	WinDev* d = (WinDev*) slot->device;
	if (d->featureLength <= 0)
		return -1;
	std::vector<uint8_t> b(d->featureLength, 0);
	b[0] = id;
	if (!hid.GetFeature(d->handle, b.data(), (ULONG) b.size()))
		return -1;
	int n = std::min(cap, d->featureLength);
	std::memcpy(buf, b.data(), n);
	return n;
}

/** Waits for the pending read to finish or be cancelled, so its buffer is free. */
void settleRead(WinDev* d) {
	if (!d->reading)
		return;
	DWORD got = 0;
	GetOverlappedResult(d->handle, &d->readOl, &got, TRUE);
	d->reading = false;
}

bool sendReport(Slot* slot, const uint8_t* buf, int len) {
	WinDev* d = (WinDev*) slot->device;
	// Windows wants every output report padded to the longest one.
	std::vector<uint8_t> b(std::max(len, d->outLength), 0);
	std::memcpy(b.data(), buf, len);
	ResetEvent(d->writeOl.hEvent);
	DWORD done = 0;
	if (WriteFile(d->handle, b.data(), (DWORD) b.size(), NULL, &d->writeOl))
		return true;
	if (GetLastError() != ERROR_IO_PENDING)
		return false;
	if (WaitForSingleObject(d->writeOl.hEvent, 200) != WAIT_OBJECT_0) {
		// Stuck: CancelIo cancels this thread's read too, so let both finish.
		CancelIo(d->handle);
		GetOverlappedResult(d->handle, &d->writeOl, &done, TRUE);
		settleRead(d);
		return false;
	}
	return GetOverlappedResult(d->handle, &d->writeOl, &done, FALSE) && done > 0;
}

void closeDev(WinDev* d) {
	if (d->handle != INVALID_HANDLE_VALUE) {
		if (d->reading) {
			CancelIo(d->handle);
			settleRead(d);
		}
		CloseHandle(d->handle);
	}
	if (d->readOl.hEvent)
		CloseHandle(d->readOl.hEvent);
	if (d->writeOl.hEvent)
		CloseHandle(d->writeOl.hEvent);
	delete d;
}

void drop(Slot* slot) {
	WinDev* d;
	{
		std::lock_guard<std::mutex> lock(infoMutex);
		slot->present = false;
		d = (WinDev*) slot->device;
		slot->device = NULL;
		slot->serial.clear();
		slot->name.clear();
	}
	if (d)
		closeDev(d);
}

bool known(const std::string& path) {
	if (rejected.count(path))
		return true;
	for (int i = 0; i < SLOT_N; i++) {
		WinDev* d = (WinDev*) slots[i].device;
		if (d && d->path == path)
			return true;
	}
	return false;
}

void attach(const std::string& path) {
	HANDLE h = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
	if (h == INVALID_HANDLE_VALUE) {
		debugf("cannot open %s (Windows error %lu)", path.c_str(), GetLastError());
		return;  // busy or not ours to open: try again at the next scan
	}
	HiddAttributes attr = {};
	attr.Size = sizeof(attr);
	HidpCaps caps = {};
	void* pp = NULL;
	bool ok = hid.GetAttributes(h, &attr) && attr.VendorID == VENDOR_SONY
		&& (attr.ProductID == PRODUCT_DUALSENSE || attr.ProductID == PRODUCT_DUALSENSE_EDGE)
		&& hid.GetPreparsedData(h, &pp);
	if (ok) {
		ok = hid.GetCaps(pp, &caps) == HIDP_STATUS_SUCCESS && caps.UsagePage == 0x01 && caps.Usage == 0x05;
		hid.FreePreparsedData(pp);
	}
	if (ok && (caps.InputReportByteLength < 64 || caps.OutputReportByteLength < 48)) {
		// The real controller's reports are 64 bytes in and 48 out over USB, 78 and more over
		// Bluetooth. Shorter ones come from a stand-in: Wine and CrossOver, Steam Input or
		// another tool that offers the controller as a generic gamepad.
		debugf("%s is a generic gamepad standing in for the DualSense (reports in %d, out %d bytes), "
			"not the controller itself: typical of CrossOver/Wine, Steam Input or similar tools. Skipped.",
			path.c_str(), caps.InputReportByteLength, caps.OutputReportByteLength);
		CloseHandle(h);
		rejected.insert(path);
		return;
	}
	if (!ok) {
		debugf("not a DualSense gamepad: %s (vid %04x pid %04x, usage %x:%x)", path.c_str(), attr.VendorID, attr.ProductID, caps.UsagePage, caps.Usage);
		CloseHandle(h);
		rejected.insert(path);
		return;
	}

	Slot* slot = NULL;
	for (int i = 0; i < SLOT_N; i++) {
		if (!slots[i].device) {
			slot = &slots[i];
			break;
		}
	}
	if (!slot) {
		CloseHandle(h);
		return;
	}
	WinDev* d = new WinDev;
	d->path = path;
	d->handle = h;
	d->readOl.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
	d->writeOl.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
	d->in.assign(std::max<int>(caps.InputReportByteLength, 64), 0);
	d->outLength = caps.OutputReportByteLength;
	d->featureLength = caps.FeatureReportByteLength;

	debugf("opened %s: reports in %d, out %d, feature %d bytes", path.c_str(), caps.InputReportByteLength, caps.OutputReportByteLength, caps.FeatureReportByteLength);
	wchar_t product[128] = {};
	std::string name = hid.GetProductString(h, product, sizeof(product)) ? narrow(product) : "";
	{
		std::lock_guard<std::mutex> lock(infoMutex);
		slot->device = d;
		slot->serial.clear();
		slot->name = name.empty() ? "DualSense" : name;
		// Over Bluetooth the descriptor declares the long reports (0x31 and up, 78 bytes and more).
		slot->bluetooth = caps.OutputReportByteLength > 64;
	}
	{
		std::lock_guard<std::mutex> lock(slot->outMutex);
		slot->outSize = std::max(48, std::min<int>(caps.OutputReportByteLength, 64));
	}
	setupSlot(slot);
	if (slot->serial.empty()) {
		wchar_t serial[64] = {};
		if (hid.GetSerialNumberString(h, serial, sizeof(serial))) {
			std::lock_guard<std::mutex> lock(infoMutex);
			slot->serial = narrow(serial);
		}
	}
	slot->present = true;
}

/** Looks for controllers that are not open yet. */
void scan() {
	GUID guid;
	hid.GetHidGuid(&guid);
	HDEVINFO set = SetupDiGetClassDevsA(&guid, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
	if (set == INVALID_HANDLE_VALUE)
		return;
	SP_DEVICE_INTERFACE_DATA ifd = {};
	ifd.cbSize = sizeof(ifd);
	for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, NULL, &guid, i, &ifd); i++) {
		DWORD need = 0;
		SetupDiGetDeviceInterfaceDetailA(set, &ifd, NULL, 0, &need, NULL);
		if (need < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_A))
			continue;
		std::vector<char> mem(need);
		SP_DEVICE_INTERFACE_DETAIL_DATA_A* detail = (SP_DEVICE_INTERFACE_DETAIL_DATA_A*) mem.data();
		detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_A);
		if (!SetupDiGetDeviceInterfaceDetailA(set, &ifd, detail, need, NULL, NULL))
			continue;
		std::string path = detail->DevicePath;
		std::string lower = path;
		for (char& c : lower)
			c = (char) std::tolower((unsigned char) c);
		// USB paths say vid_054c, Bluetooth ones vid&0002054c: skip other vendors unopened.
		if (lower.find("054c") == std::string::npos || known(path))
			continue;
		attach(path);
	}
	SetupDiDestroyDeviceInfoList(set);
}

/** Takes every report that has arrived and leaves one read pending. False: the controller is gone. */
bool pump(Slot* slot) {
	WinDev* d = (WinDev*) slot->device;
	for (int k = 0; k < 64; k++) {
		if (!d->reading) {
			ResetEvent(d->readOl.hEvent);
			if (!ReadFile(d->handle, d->in.data(), (DWORD) d->in.size(), NULL, &d->readOl) && GetLastError() != ERROR_IO_PENDING)
				return false;
			d->reading = true;
		}
		DWORD got = 0;
		if (!GetOverlappedResult(d->handle, &d->readOl, &got, FALSE)) {
			if (GetLastError() == ERROR_IO_INCOMPLETE)
				return true;
			d->reading = false;
			return false;
		}
		d->reading = false;
		if (got > 0) {
			std::lock_guard<std::mutex> lock(slot->mutex);
			parseReport(d->in.data(), (int) got, &slot->state);
		}
	}
	return true;
}

void run() {
	if (!hid.load()) {
		debugf("hid.dll could not be loaded: no controllers");
		while (!stopFlag)
			std::this_thread::sleep_for(std::chrono::milliseconds(250));
		return;
	}
	auto lastScan = std::chrono::steady_clock::now() - std::chrono::seconds(10);
	while (!stopFlag) {
		auto now = std::chrono::steady_clock::now();
		if (now - lastScan > std::chrono::seconds(1)) {
			scan();
			lastScan = now;
		}
		for (int i = 0; i < SLOT_N; i++) {
			if (slots[i].device && !pump(&slots[i])) {
				debugf("slot %d: read failed (Windows error %lu), controller gone", i, GetLastError());
				drop(&slots[i]);
			}
		}
		HANDLE events[SLOT_N];
		DWORD n = 0;
		for (int i = 0; i < SLOT_N; i++) {
			WinDev* d = (WinDev*) slots[i].device;
			if (d && d->reading)
				events[n++] = d->readOl.hEvent;
		}
		if (n > 0)
			WaitForMultipleObjects(n, events, FALSE, 4);
		else
			std::this_thread::sleep_for(std::chrono::milliseconds(4));
		for (int i = 0; i < SLOT_N; i++) {
			if (slots[i].device && !pump(&slots[i]))
				drop(&slots[i]);
		}
		flushOutputs();
	}
	releaseAll();
	for (int i = 0; i < SLOT_N; i++)
		drop(&slots[i]);
	rejected.clear();
}

} // namespace
} // namespace ds

#elif defined(__linux__)

// Linux: hidraw. /sys/class/hidraw tells which node is a DualSense (no libudev needed);
// reading /dev/hidrawN needs a udev rule (see docs/DualSense.md), otherwise only root may open it.

#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <set>
#include <sys/ioctl.h>
#include <linux/hidraw.h>
#if __has_include(<logger.hpp>)
#include <logger.hpp>
#else
#define WARN(...) fprintf(stderr, __VA_ARGS__), fprintf(stderr, "\n")
#endif

namespace ds {
namespace {

const unsigned VENDOR_SONY = 0x054c;
const unsigned PRODUCT_DUALSENSE = 0x0ce6;
const unsigned PRODUCT_DUALSENSE_EDGE = 0x0df2;
const unsigned BUS_BT = 0x05;

/** Slot::device on Linux. */
struct LinuxDev {
	std::string node;  // "hidraw3"
	int fd = -1;
};

std::set<std::string> warned;  // nodes we could not open, told once in the log

/** HID_ID, HID_NAME and HID_UNIQ (the Bluetooth address) of a hidraw node. */
bool readUevent(const std::string& node, unsigned* bus, unsigned* vendor, unsigned* product, std::string* name, std::string* uniq) {
	FILE* f = fopen(("/sys/class/hidraw/" + node + "/device/uevent").c_str(), "r");
	if (!f)
		return false;
	bool id = false;
	char line[512];
	while (fgets(line, sizeof(line), f)) {
		std::string s = line;
		while (!s.empty() && (s.back() == '\n' || s.back() == '\r'))
			s.pop_back();
		if (s.compare(0, 7, "HID_ID=") == 0)
			id = sscanf(s.c_str() + 7, "%x:%x:%x", bus, vendor, product) == 3;
		else if (s.compare(0, 9, "HID_NAME=") == 0)
			*name = s.substr(9);
		else if (s.compare(0, 9, "HID_UNIQ=") == 0)
			*uniq = s.substr(9);
	}
	fclose(f);
	return id;
}

int getFeature(Slot* slot, uint8_t id, uint8_t* buf, int cap) {
	LinuxDev* d = (LinuxDev*) slot->device;
	buf[0] = id;
	int r = ioctl(d->fd, HIDIOCGFEATURE(cap), buf);
	return r < 0 ? -1 : r;
}

bool sendReport(Slot* slot, const uint8_t* buf, int len) {
	LinuxDev* d = (LinuxDev*) slot->device;
	return ::write(d->fd, buf, len) == len;
}

void drop(Slot* slot) {
	LinuxDev* d;
	{
		std::lock_guard<std::mutex> lock(infoMutex);
		slot->present = false;
		d = (LinuxDev*) slot->device;
		slot->device = NULL;
		slot->serial.clear();
		slot->name.clear();
	}
	if (d) {
		close(d->fd);
		delete d;
	}
}

bool known(const std::string& node) {
	for (int i = 0; i < SLOT_N; i++) {
		LinuxDev* d = (LinuxDev*) slots[i].device;
		if (d && d->node == node)
			return true;
	}
	return false;
}

/** Looks for controllers that are not open yet. */
void scan() {
	DIR* dir = opendir("/sys/class/hidraw");
	if (!dir)
		return;
	while (dirent* e = readdir(dir)) {
		std::string node = e->d_name;
		if (node.compare(0, 6, "hidraw") != 0 || known(node))
			continue;
		unsigned bus = 0, vendor = 0, product = 0;
		std::string name, uniq;
		if (!readUevent(node, &bus, &vendor, &product, &name, &uniq))
			continue;
		if (vendor != VENDOR_SONY || (product != PRODUCT_DUALSENSE && product != PRODUCT_DUALSENSE_EDGE))
			continue;
		int fd = open(("/dev/" + node).c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
		if (fd < 0) {
			debugf("cannot open /dev/%s: %s", node.c_str(), std::strerror(errno));
			if (warned.insert(node).second)
				WARN("DualSense: cannot open /dev/%s (%s). Linux needs a udev rule for it, see the DualSense manual (docs/DualSense.md in the Squeegee repository).", node.c_str(), std::strerror(errno));
			continue;
		}
		warned.erase(node);
		debugf("opened /dev/%s: %s, %s", node.c_str(), name.c_str(), bus == BUS_BT ? "Bluetooth" : "USB");

		Slot* slot = NULL;
		for (int i = 0; i < SLOT_N; i++) {
			if (!slots[i].device) {
				slot = &slots[i];
				break;
			}
		}
		if (!slot) {
			close(fd);
			break;
		}
		LinuxDev* d = new LinuxDev;
		d->node = node;
		d->fd = fd;
		{
			std::lock_guard<std::mutex> lock(infoMutex);
			slot->device = d;
			slot->serial = uniq;  // the MAC address over Bluetooth (and over USB with hid-playstation)
			slot->name = name.empty() ? "DualSense" : name;
			slot->bluetooth = (bus == BUS_BT);
		}
		{
			std::lock_guard<std::mutex> lock(slot->outMutex);
			slot->outSize = 48;
		}
		setupSlot(slot);
		slot->present = true;
	}
	closedir(dir);
}

void run() {
	auto lastScan = std::chrono::steady_clock::now() - std::chrono::seconds(10);
	while (!stopFlag) {
		auto now = std::chrono::steady_clock::now();
		if (now - lastScan > std::chrono::seconds(1)) {
			scan();
			lastScan = now;
		}
		pollfd fds[SLOT_N];
		Slot* who[SLOT_N];
		int n = 0;
		for (int i = 0; i < SLOT_N; i++) {
			LinuxDev* d = (LinuxDev*) slots[i].device;
			if (!d)
				continue;
			fds[n].fd = d->fd;
			fds[n].events = POLLIN;
			fds[n].revents = 0;
			who[n++] = &slots[i];
		}
		if (n > 0)
			poll(fds, n, 4);
		else
			std::this_thread::sleep_for(std::chrono::milliseconds(4));
		for (int k = 0; k < n; k++) {
			Slot* slot = who[k];
			if (fds[k].revents & (POLLERR | POLLHUP | POLLNVAL)) {
				drop(slot);
				continue;
			}
			if (!(fds[k].revents & POLLIN))
				continue;
			for (int m = 0; m < 64; m++) {
				uint8_t buf[128];
				ssize_t r = ::read(fds[k].fd, buf, sizeof(buf));
				if (r > 0) {
					std::lock_guard<std::mutex> lock(slot->mutex);
					parseReport(buf, (int) r, &slot->state);
					continue;
				}
				if (r < 0 && (errno == EAGAIN || errno == EINTR))
					break;
				drop(slot);  // unplugged
				break;
			}
		}
		flushOutputs();
	}
	releaseAll();
	for (int i = 0; i < SLOT_N; i++)
		drop(&slots[i]);
}

} // namespace
} // namespace ds

#else

namespace ds {
namespace {
// No HID backend on this platform: no controllers, the plugin still builds.
int getFeature(Slot* slot, uint8_t id, uint8_t* buf, int cap) {
	return -1;
}
bool sendReport(Slot* slot, const uint8_t* buf, int len) {
	return false;
}
void run() {
	while (!stopFlag)
		std::this_thread::sleep_for(std::chrono::milliseconds(250));
}
} // namespace
} // namespace ds

#endif


namespace ds {

void acquire() {
	std::lock_guard<std::mutex> lock(lifeMutex);
	if (refs++ > 0)
		return;
	stopFlag = false;
	thread = std::thread(run);
}

void release() {
	std::lock_guard<std::mutex> lock(lifeMutex);
	if (refs <= 0 || --refs > 0)
		return;
	stopFlag = true;
	if (thread.joinable())
		thread.join();
}

std::vector<DeviceInfo> devices() {
	std::vector<DeviceInfo> v;
	std::lock_guard<std::mutex> lock(infoMutex);
	for (int i = 0; i < SLOT_N; i++) {
		if (!slots[i].present)
			continue;
		DeviceInfo d;
		d.slot = i;
		d.serial = slots[i].serial;
		d.name = slots[i].name;
		d.bluetooth = slots[i].bluetooth;
		v.push_back(d);
	}
	return v;
}

void write(int slot, const Output& out) {
	if (slot < 0 || slot >= SLOT_N)
		return;
	std::lock_guard<std::mutex> lock(slots[slot].outMutex);
	slots[slot].want = out;
	slots[slot].wantActive = true;
}

void releaseOutput(int slot) {
	if (slot < 0 || slot >= SLOT_N)
		return;
	std::lock_guard<std::mutex> lock(slots[slot].outMutex);
	slots[slot].wantActive = false;
}

bool read(int slot, State* out) {
	if (slot < 0 || slot >= SLOT_N || !slots[slot].present)
		return false;
	std::lock_guard<std::mutex> lock(slots[slot].mutex);
	*out = slots[slot].state;
	return true;
}

void outputStats(int slot, int* sent, int* failed) {
	*sent = *failed = 0;
	if (slot < 0 || slot >= SLOT_N)
		return;
	*sent = slots[slot].outSent;
	*failed = slots[slot].outFailed;
}

void setDebugLog(void (*sink)(const char* line)) {
	debugSink = sink;
}

Calibration calibration(int slot) {
	Calibration c;
	defaultCalibration(&c);
	if (slot < 0 || slot >= SLOT_N || !slots[slot].present)
		return c;
	std::lock_guard<std::mutex> lock(slots[slot].mutex);
	return slots[slot].calib;
}

} // namespace ds
