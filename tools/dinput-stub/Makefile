# 32-bit DirectInput8 stand-in exposing a browser-gamepad joystick via
# WWTGamepad; output is gitignored (out/).
CC := i686-w64-mingw32-gcc
CFLAGS = -O2 -m32 -shared -static-libgcc -Wl,--enable-stdcall-fixup
all: out/dinput8.dll
out/dinput8.dll: dinput8.c dinput8.def
	mkdir -p out
	$(CC) $(CFLAGS) -o $@ dinput8.c dinput8.def -luser32
clean:
	rm -rf out
