# Rayman Legends WebWindows — slowdown trace (do not lose)

Recorded 2026-12-25. Symptom: game stutters/feels slow; Firefox game content
process sits around 74–93% CPU (one core).

## Evidence from the saved run (`webwindows.lastRun`, 09:01:59–09:06:09Z)

- Render/GPU side is **not** the bottleneck: 60 fps, 16.68 ms/frame, render
  worker 8% busy (range 6–20%), 37–130 draws/frame, 0 fence waits/readbacks,
  D3D submit waits mostly 0.
- Guest syscalls: median **~610k/s** (max 988k):
  - `NtQueryPerformanceCounter` ~548k/s
  - `NtResetEvent` ~28.7k/s
  - `NtDeviceIoControlFile` ~28.7k/s
  - `NtUserGetKeyState` ~14.7k/s
  - `NtWaitForSingleObject` ~1.7k/s
- CPU samples are almost all one thread (thread `0x50`):
  - 45.78% `kernel32.dll+0x0002a30d` (`timeGetTime` after QPC)
  - 41.41% `rayman legends.exe+0x00128ff0` (QPC timer helper `0x528fe0`)
  - 4.65% `rayman legends.exe+0x001256b3` (after `WSAResetEvent` in recv helper)
  - 4.64% `ws2_32.dll+0x000085f5` (`WSARecvFrom`)
- Dead-ending loop: Rayman's online/network thread busy-polls a nonblocking UDP
  socket using overlapped `WSARecvFrom`; it checks for `WSA_IO_PENDING`
  (`0x3e5`), sees `WSAEWOULDBLOCK`, calls `WSAResetEvent`, and retries ~478
  times/frame.

## Root cause (code)

- `runtime/wine/afd.mjs:258-291` (`afdIoctl`, `IOCTL.RECVMSG`/`IOCTL.RECV`):
  when the socket queue is empty and `s.nonblocking` is set, it always returns
  `STATUS_DEVICE_NOT_READY` (`WSAEWOULDBLOCK`). It ignores the overlapped/event
  arguments to `NtDeviceIoControlFile` (`runtime/wine/syscalls.mjs:949-954`).
- Real Wine turns that result into `STATUS_PENDING` for overlapped/async I/O
  (`target/wine-unix/src/dlls/ntdll/unix/socket.c:952`: `if (status ==
  STATUS_DEVICE_NOT_READY && (force_async || !nonblocking)) status =
  STATUS_PENDING;`).
- Because our AFD returns `WSAEWOULDBLOCK`, the game's overlapped receive never
  stays pending, so its network thread spins calling QPC/timeGetTime and
  WSARecvFrom instead of waiting on the event.

## Fix direction (not implemented yet)

Implement pending overlapped AFD receive:

1. Detect overlapped/async requests in `NtDeviceIoControlFile` (event/APC
   arguments passed by `ws2_32`; see `a(1)`/`a(2)` in `syscalls.mjs:949`).
2. On empty queue for an overlapped request, return `STATUS_PENDING`, store the
   request (socket, IOSB pointer, event handle, buffers/address pointers).
3. When a datagram arrives (`deliver()` / queue push) or on cancel, complete the
   pending request: write status/info to the IOSB, signal the event handle, and
   release the request. Otherwise the online thread will hang.
4. Keep non-overlapped/nonblocking behavior returning `WSAEWOULDBLOCK`.

Secondary after the spin is gone:
- Cache/optimize `NtUserGetKeyState` (~255 calls/frame).
- `NtQueryPerformanceCounter` uses BigInt per call (`syscalls.mjs:628`).
- `wined3d_device_apply_stateblock Failed to insert sampler.` stderr spam
  (2,728 lines in the last 196 KB output tail).
- Rendering defaults to fullscreen 2560x1440; `?screen=1280x720` cuts fragment
  work ~4x if GPU ever becomes the limit.

## Status

- Only diagnosed; no AFD/runtime fix has been applied as of this note.
- The temporary ghost-logging server probe does not cause this; server CPU is
  ~0%.
