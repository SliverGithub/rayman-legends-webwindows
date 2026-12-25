# Game files (user-supplied)

No game files are bundled in this repository: no exes, DLLs, ISO, assets,
saves, or captures.

You must own a legal copy of Rayman Legends (PC) and provide your own game
folder/overlay yourself. Point `GAME_DIR` at it, for example:

```bash
export GAME_DIR="$HOME/my-rayman-legends"
```

If you play through WebWindows, point `GAME_DIR` at a writable overlay folder
containing your own copy of the game files (the WebWindows play shell reads
`--game "$GAME_DIR"`). Put any optional Windows client DLLs built from
`tools/` next to your own `Rayman Legends.exe`, after backing up the originals.
