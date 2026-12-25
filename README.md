# Rayman Legends WebWindows

Browser/Wine play-shell setup for Rayman Legends on WebWindows, with
user-supplied game files.

## What is in this repo

- `WebWindows/` — WebWindows as a pinned git submodule.
- `tools/webwindows/game-support.patch` — patch for WebWindows that adds
  game-folder loading, browser save handling (global save by default), and the
  `/api/*`, `OnlineConfigService.svc`, `UbiAccountService.svc` proxy used by
  the companion `rayman-legends-online` server.
- `tools/uplay-stub/`, `tools/dinput-stub/`, `tools/bink-stub/`,
  `tools/xinput-stub/` — small 32-bit stand-in DLLs used by the browser/Wine
  play path (Uplay stub, DirectInput gamepad bridge, Bink stub, XInput stub).
- `game/README.md` — how to point at your own game files.
- `setup.sh` — validates paths, initializes the WebWindows submodule and
  applies the patch.
- `PERF-SLOWDOWN.md`, `ratio.md` — performance/widescreen notes.

The online server and Windows online client live in the separate
`rayman-legends-online` repo.

## Legal note

This repository contains **no game assets, executables, DLLs, ISO files,
saves or captures**. You must own a legal copy of Rayman Legends and supply
your own game folder/overlay. WebWindows itself is an upstream submodule,
initialized separately with git.

## Prerequisites

- Node.js 22+
- Optional: `i686-w64-mingw32-gcc` (MinGW-w64) to build the 32-bit stubs
- Optional: Chromium/Playwright for headless browser tests

## Setup

```bash
# 1. Fetch the pinned WebWindows submodule
git submodule update --init --recursive

# 2. Point at your own legal game files (see game/README.md)
export WEBWINDOWS_DIR="$PWD/WebWindows"
export GAME_DIR="$HOME/my-rayman-legends"
export SAVE_DIR="$HOME/rl-save"

# 3. Apply the WebWindows patch
PATCH="$PWD/tools/webwindows/game-support.patch"
git -C "$WEBWINDOWS_DIR" apply "$PATCH"

# 4. Run the play shell
cd "$WEBWINDOWS_DIR"
node runtime/web/serve.mjs 8133 . --game "$GAME_DIR" --save "$SAVE_DIR"
```

Or run `./setup.sh` after exporting `GAME_DIR`; it initializes the WebWindows
submodule if needed (unless `WEBWINDOWS_DIR` is set), checks your paths and
applies the patch without downloading game data.

### Saves

The browser play shell defaults to the server global save (`serve.mjs`
redirects with `global=1`). Pass `--no-global-save` to `serve.mjs` (or set
`NO_GLOBAL_SAVE=1`) to use per-device saves instead.

### Online

To use the self-hosted online server, start `rayman-online-server` from the
`rayman-legends-online` repo and pass `--online-url http://127.0.0.1:8090`
to `serve.mjs`.

### Building the stubs

```bash
make -C tools/dinput-stub
make -C tools/uplay-stub
make -C tools/xinput-stub
```

Outputs go to each tool's gitignored `out/` directory.

## Security

Keep any online server bound to loopback (`127.0.0.1`) or a tailnet-only
Tailscale Serve/SSH tunnel. Never expose it publicly.
