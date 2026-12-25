#!/usr/bin/env bash
set -euo pipefail

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if [ -z "${WEBWINDOWS_DIR:-}" ]; then
  WEBWINDOWS_DIR="$REPO_DIR/WebWindows"
  if [ ! -f "$WEBWINDOWS_DIR/runtime/web/serve.mjs" ]; then
    git -C "$REPO_DIR" submodule update --init --recursive WebWindows
  fi
  export WEBWINDOWS_DIR
fi
if [ ! -d "$WEBWINDOWS_DIR" ]; then
  echo "error: set WEBWINDOWS_DIR to your WebWindows checkout directory" >&2
  exit 1
fi
if [ ! -f "$WEBWINDOWS_DIR/runtime/web/serve.mjs" ]; then
  echo "error: $WEBWINDOWS_DIR/runtime/web/serve.mjs not found" >&2
  exit 1
fi

if [ -z "${GAME_DIR:-}" ] || [ ! -d "$GAME_DIR" ]; then
  echo "error: set GAME_DIR to your own legal Rayman Legends game folder" >&2
  exit 1
fi
if ! find "$GAME_DIR" -maxdepth 2 -iname 'rayman*legends*.exe' -print -quit | grep -q .; then
  echo "error: no Rayman Legends exe found under $GAME_DIR" >&2
  exit 1
fi

PATCH="$REPO_DIR/tools/webwindows/game-support.patch"
if [ ! -f "$PATCH" ]; then
  echo "error: missing $PATCH (game-support.patch is not bundled)" >&2
  exit 1
fi
if git -C "$WEBWINDOWS_DIR" apply --reverse --check "$PATCH" >/dev/null 2>&1; then
  echo "game-support.patch already applied in $WEBWINDOWS_DIR"
else
  git -C "$WEBWINDOWS_DIR" apply "$PATCH"
  echo "applied game-support.patch to $WEBWINDOWS_DIR"
fi

cat <<EOF

Next steps:
  1. Start rayman-online-server from the companion rayman-legends-online repo
     (or omit --online-url to play offline).
  2. cd "\$WEBWINDOWS_DIR" && node runtime/web/serve.mjs 8133 . \\
       --game "\$GAME_DIR" --save "\${SAVE_DIR:-\$HOME/rl-save}" \\
       --online-url http://127.0.0.1:8090
  3. Open http://127.0.0.1:8133/ (keep the server loopback/Tailscale-only).
EOF
