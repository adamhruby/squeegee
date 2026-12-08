# Squeegee — VCV Rack 2 plugin
#
# Build:
#   make            # compile the plugin library
#   make dist       # package dist/squeegee-design-<version>-<os>-<cpu>.vcvplugin
#   make install    # copy the package into the Rack2 user folder

# The Rack SDK next to this folder by default; override with make RACK_DIR=...
RACK_DIR ?= ../Rack-SDK

FLAGS +=
CFLAGS +=
CXXFLAGS +=
LDFLAGS +=

# Every .cpp in src/ is compiled into the plugin.
SOURCES += $(wildcard src/*.cpp)

# Ship the assets (fonts, patterns, logo) and the licence; plugin.mk adds plugin.json.
DISTRIBUTABLES += res
DISTRIBUTABLES += $(wildcard LICENSE*)

include $(RACK_DIR)/plugin.mk

# Backdrop calls a few OpenGL 1.1 functions directly (glGetIntegerv, glViewport).
# On Windows they live in opengl32.dll, which plugin.mk does not link by itself.
ifdef ARCH_WIN
	LDFLAGS += -lopengl32
endif
