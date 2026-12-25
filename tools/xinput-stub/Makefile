# 32-bit stand-in for xinput1_3.dll (browser Gamepad API via WWTGamepad);
# output is gitignored (out/).
CC := i686-w64-mingw32-gcc
CFLAGS = -O2 -m32 -shared -static-libgcc
all: out/xinput1_3.dll
out/xinput1_3.dll: xinput1_3.c xinput1_3.def
	mkdir -p out
	$(CC) $(CFLAGS) -o $@ xinput1_3.c xinput1_3.def
clean:
	rm -rf out
