/* binkw32.dll stand-in: every entry point reports failure, so the engine skips
 * its Bink videos instead of running 2013 Bink code under translation.
 * Same decorated stdcall names as the real DLL. */
#include <windows.h>

#define S1(n) void *__stdcall n(void *a) { (void)a; return 0; }
#define S2(n) void *__stdcall n(void *a, void *b) { (void)a; (void)b; return 0; }
#define S3(n) void *__stdcall n(void *a, void *b, void *c) { (void)a; (void)b; (void)c; return 0; }

S2(BinkOpen)
S1(BinkClose)
S2(BinkGetRects)
S1(BinkWait)
S1(BinkNextFrame)
S1(BinkShouldSkip)
S1(BinkDoFrame)
S2(BinkRegisterFrameBuffers)
S2(BinkGetSummary)
S2(BinkGetFrameBuffersInfo)
S2(BinkSetWillLoop)
S2(BinkSetSoundTrack)
S3(BinkGoto)
S2(BinkSetSoundSystem)
S1(BinkOpenDirectSound)
S3(BinkGetRealtime)
