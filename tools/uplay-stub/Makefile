# 32-bit stand-in for uplay_r1_loader.dll; output is gitignored (out/).
CC := i686-w64-mingw32-gcc
CFLAGS = -O2 -m32 -shared -static-libgcc -Wl,--enable-stdcall-fixup
all: out/uplay_r1_loader.dll
out/uplay_r1_loader.dll: uplay_r1_loader.c
	mkdir -p out
	$(CC) $(CFLAGS) -o $@ $< -ladvapi32 -lwinhttp
clean:
	rm -rf out
