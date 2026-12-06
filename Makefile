# Squeegee Label — VCV Rack 2 plugin
#
# Build:
#   make            # compile plugin.dylib
#   make dist       # package dist/Squeegee-2.1.0-mac-arm64.vcvplugin
#   make install    # copy the package into ~/Library/Application Support/Rack2/plugins-mac-arm64

RACK_DIR ?= /Users/adamhruby/Code/VCV/Rack-SDK

FLAGS +=
CFLAGS +=
CXXFLAGS +=
LDFLAGS +=

# Every .cpp in src/ is compiled into the plugin.
SOURCES += $(wildcard src/*.cpp)

# Ship the module manifest and the assets (fonts, panels).
DISTRIBUTABLES += res

include $(RACK_DIR)/plugin.mk
