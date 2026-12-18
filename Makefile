# Squeegee — VCV Rack 2 plugin
#
# Build:
#   make            # compile the plugin library
#   make dist       # package dist/Squeegee-<version>-<os>-<cpu>.vcvplugin
#   make install    # copy the package into the Rack2 user folder

# The Rack SDK next to this folder by default; override with make RACK_DIR=...
RACK_DIR ?= ../Rack-SDK

FLAGS +=
CFLAGS +=
CXXFLAGS +=
LDFLAGS +=

# Every .cpp in src/ is compiled into the plugin.
SOURCES += $(wildcard src/*.cpp)

# Ship the assets (fonts, patterns, logo, Gamepad panels) and the licence; plugin.mk adds plugin.json.
DISTRIBUTABLES += res
DISTRIBUTABLES += $(wildcard LICENSE*)

include $(RACK_DIR)/plugin.mk

# Backdrop calls a few OpenGL 1.1 functions directly (glGetIntegerv, glViewport).
# On Windows they live in opengl32.dll, which plugin.mk does not link by itself.
ifdef ARCH_WIN
	LDFLAGS += -lopengl32
endif

# Gamepad reads the controller over HID: IOKit on macOS, SetupAPI (plus hid.dll, loaded at
# run time) on Windows, hidraw on Linux (no library needed).
ifdef ARCH_MAC
	LDFLAGS += -framework IOKit -framework CoreFoundation
endif
ifdef ARCH_WIN
	LDFLAGS += -lsetupapi
	# GamepadHid runs a std::thread: link libgcc and winpthread in, so the DLL needs nothing from
	# MinGW next to Rack.
	LDFLAGS += -static-libgcc -Wl,-Bstatic,--whole-archive -lwinpthread -Wl,--no-whole-archive,-Bdynamic
endif
