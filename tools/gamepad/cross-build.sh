#!/bin/sh
# Builds Squeegee (with the Gamepad modules) for Linux and Windows (x64) in a Debian container with the official Rack SDKs.
# Needs Docker (OrbStack). From the Squeegee folder:
#
#   sh tools/gamepad/cross-build.sh          # packages land in dist-cross/
#
# Only checks that the plugin builds and gives packages to try on other machines: the VCV
# Library builds its own releases.
set -e
if [ "$1" != "--inside" ]; then
	mkdir -p dist-cross
	if [ "$(uname)" = Darwin ]; then
		echo "== macOS test program"
		clang++ -std=c++17 -O2 -arch arm64 -arch x86_64 -I src tools/gamepad/padtest.cpp src/GamepadHid.cpp \
			-framework IOKit -framework CoreFoundation -o dist-cross/padtest-mac
	fi
	exec docker run --rm --platform linux/amd64 -v "$PWD":/src:ro -v "$PWD/dist-cross":/out \
		debian:bookworm sh /src/tools/gamepad/cross-build.sh --inside
fi

export DEBIAN_FRONTEND=noninteractive
apt-get update -qq >/dev/null
apt-get install -y -qq --no-install-recommends make g++ binutils g++-mingw-w64-x86-64-posix curl unzip zstd jq ca-certificates >/dev/null 2>&1
for p in lin-x64 win-x64; do
	curl -fsSL -o /tmp/sdk-$p.zip "https://vcvrack.com/downloads/Rack-SDK-latest-$p.zip"
	mkdir -p /tmp/sdk-$p && unzip -q /tmp/sdk-$p.zip -d /tmp/sdk-$p
done
fresh() {
	rm -rf /tmp/w && cp -R /src /tmp/w && cd /tmp/w
	rm -rf build dist dist-cross plugin.dylib plugin.so plugin.dll
}

echo "== Linux"
fresh
make -j4 dist RACK_DIR=/tmp/sdk-lin-x64/Rack-SDK
cp dist/*.vcvplugin /out/

echo "== Windows"
fresh
# arch.mk asks $(CC) -dumpmachine which system it builds for.
make -j4 dist RACK_DIR=/tmp/sdk-win-x64/Rack-SDK CC=x86_64-w64-mingw32-gcc-posix \
	CXX=x86_64-w64-mingw32-g++-posix STRIP=x86_64-w64-mingw32-strip
echo "plugin.dll needs:"
x86_64-w64-mingw32-objdump -p plugin.dll | grep "DLL Name"
cp dist/*.vcvplugin /out/

echo "== Test programs (tools/gamepad/padtest.cpp)"
cd /tmp/w
x86_64-w64-mingw32-g++-posix -std=c++17 -O2 -static -I src tools/gamepad/padtest.cpp src/GamepadHid.cpp -lsetupapi -o /out/padtest-windows.exe
x86_64-w64-mingw32-strip /out/padtest-windows.exe
echo "padtest-windows.exe needs:"
x86_64-w64-mingw32-objdump -p /out/padtest-windows.exe | grep "DLL Name"
g++ -std=c++17 -O2 -static-libstdc++ -static-libgcc -pthread -I src tools/gamepad/padtest.cpp src/GamepadHid.cpp -o /out/padtest-linux
strip /out/padtest-linux
ls -l /out
