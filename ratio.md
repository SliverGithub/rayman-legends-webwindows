# Widescreen aspect-ratio fix — reverse-engineering markup

Source analysed: `Plugin.Rayman Legends.dll` (32-bit .NET 4.0 assembly, version `2.6.4.0`,
`[FixerPlugin("Rayman Legends")]`, author Helifax, built 2014-08-02). It is a **Widescreen Fixer
plugin**. It does not render anything and does not touch D3D; it is a small x86 binary patcher
that writes three code caves and five/six-byte `jmp`s into `Rayman Legends.exe` after the game
starts.

Target project: WebWindows browser port (`Runtime` translates and runs the real 32-bit
`Rayman Legends.exe`; this repo has a modified WebWindows checkout at `~/projects/WebWindows`).
Goal for the next agent: reproduce this behaviour in the port **without running Widescreen
Fixer**, by patching the game PE (copy in memory/at load) before WebWindows translates it, or
via an equivalent guest-memory patch hook. Do not modify `RaymanLegends/` or the ISO.

---

## 1. What the plugin actually patches (TL;DR)

Three independent injections, all active while the plugin is enabled:

| Patch | Where it hooks in the game | What it forces |
|---|---|---|
| **Aspect1** | an instruction `fstp dword ptr [esi+0xC0]` that writes the camera/projection aspect ratio | after the original `fstp`, overwrites `[esi+0xC0] = CorrectedX / CorrectedY` (float) |
| **Aspect2** | `xor edi,edi; cmp dword ptr [esi+0x10], edi` at the start of a view/menu layout update | after the `cmp`, writes `[esi+4] = 0x3FE38E39` = **16/9 float (1.7777778)**; preserves `cmp` flags |
| **HUD** | `fld dword ptr [esi+0x54]; fld dword ptr [ebp-4]` in the 2D/UI transform path | one-time adds `1080.0f + trunc(CorrectedX / CorrectedY) * 10` to float `[esi+0x54]` if its raw bits are `<= 0x44884000` (`1089.0f`), then executes the original two `fld`s |

The combination: **3D projection gets the wide aspect ratio**, while a menu/layout object is
kept at 16/9 and HUD/UI root position is shifted once by a width-dependent amount (this is the
plugin's "center the game interface / fix menus / fix FOV" set of fixes).

---

## 2. Settings → numbers used by the patches

The Configuration form exposes:

- `NormalX`, `NormalY` (default 5760×1080), `CorrectedX`, `CorrectedY` (default 6056×1080),
  `DisplayCount` (default 3), `AutoDetection`, game version.
- `ScreenOneResolutionWidth = NormalX / DisplayCount` and `ScreenPushRigh` are only displayed in
  the plugin panel; **the pokes use only `CorrectedX` and `CorrectedY`**.
- Auto-detection fills Normal/Corrected from the desktop / bezel config. For the port just set:
  - `aspect = float(CorrectedX) / float(CorrectedY)` (i.e. for a browser viewport:
    `desktopWidth / desktopHeight`)
  - `hudShift = 1080.0f + float( (CorrectedX / CorrectedY) * 10 )` using **32-bit integer
    division** for `CorrectedX / CorrectedY` (e.g. 1920/1080→1 → shift `1090.0f`;
    2560/1080→2 → `1100.0f`; 3440/1440→2 → `1100.0f`; 5760/1080→5 → `1130.0f`).
  - Default triple-monitor config: `6056/1080 = 5.6074f` aspect, `1080 + 5*10 = 1130.0f` shift.

In the browser play shell (`runtime/web/app.mjs`), the virtual desktop is the viewport × DPR
capped at 2 (or `?screen=WxH`); compute the same way from that final desktop size. The game's
desktop is fixed before launch, so patch once per launch. If it is easier to keep one patched
translation cache, write `aspect` and `hudShift` into fixed scratch `.data` locations and make
the caves load from those addresses instead of immediates (see §6).

---

## 3. Exact plugin implementation (decompiled logic)

`Rayman_Legends` constructor stores:

```csharp
// original instructions at the three poke sites
pokeAspect1Disable = new byte[]{ D9,9E,C0,00,00,00 };      // fstp dword ptr [esi+0xC0]
pokeAspect2Disable = new byte[]{ 33,FF,39,7E,10 };         // xor edi,edi ; cmp dword ptr [esi+0x10], edi
pokeHUDDisable     = new byte[]{ D9,46,54,D9,45,FC };      // fld dword ptr [esi+0x54] ; fld dword ptr [ebp-4]

// redirection pokes: E9 rel32 (+ NOP for 6-byte sites)
pokeAspect1Enable = { E9, 00,00,00,00, 90 };
pokeAspect2Enable = { E9, 00,00,00,00 };
pokeHUDEnable     = { E9, 00,00,00,00, 90 };
```

`Enable()` sleeps 5 s, then:

- `AllocateMemory` for three RWX caves and a 4-byte `pushValue` float.
- Writes cave bytes with the final 4 bytes of the `E9` displacement patched
  (`BlockCopy(rel, array, index)` writes a 32-bit little-endian integer into `array[index..]`):
  - Aspect1: displacement at cave+17, target = `base + offsetAspect1Poke + 6`.
  - Aspect2: displacement at cave+13, target = `base + offsetAspect2Poke + 5`.
  - HUD: displacement at cave+63, target = `base + offsetHUDPoke + 6`.
- Writes `pushValue = 1080f + (float)(CorrectedX/CorrectedY*10)`; writes the address of
  `pushValue` into cave+30 (the absolute memory operand of `addss`).
- Writes aspect float `CorrectedX / CorrectedY` into cave+12 (the immediate of
  `mov dword ptr [esi+0xC0], imm32`).
- Patches the three sites with `E9 rel32` (+`90` for the 6-byte sites), rel computed from the
  next instruction:
  - `rel = cave - (base + poke + 5)`.

`Disable()` restores only the original bytes at the three poke sites (caves leak, but not used
after restoration). `Continual()` just sleeps 10 ms and waits for `StopThread`.

`UpdateOffsets()` selects the RVA triplets in §4. Note `BaseAddress` is the module base
(`0x00400000` in the normal PE); all `offset*` values in the plugin are **RVAs**.

### 3.1 Annotated cave bytes

**Aspect1 — 21 bytes**

```
00: d9 9e c0 00 00 00        fstp dword ptr [esi+0xC0]        ; original instruction
06: c7 86 c0 00 00 00 9a 99 99 40  mov dword ptr [esi+0xC0], 0x4099999a ; (4.8f initially)
10: e9 00 00 00 00           jmp rel32 -> poke+6
```
Plugin patches `cave+12` (4 bytes) to `BitConverter.GetBytes(aspect)` so the `mov` immediate
becomes the requested wide aspect. `mov` does not alter EFLAGS; FPU stack is balanced because
the original `fstp` runs first.

**Aspect2 — 17 bytes**

```
00: 33 ff                    xor edi,edi
02: 39 7e 10                 cmp dword ptr [esi+0x10], edi     ; sets flags for branch at poke+5
05: c7 46 04 39 8e e3 3f     mov dword ptr [esi+4], 0x3fe38e39 ; 16/9 float
0c: e9 00 00 00 00           jmp rel32 -> poke+5
```
`mov` preserves the flags from `xor/cmp` so the original conditional jump immediately after the
5-byte site still sees the right flags.

**HUD — 67 bytes**

```
00: 50                       push eax
01: 8b 46 54                 mov eax, dword ptr [esi+0x54]
04: 3d 00 40 88 44           cmp eax, 0x44884000              ; raw float bits vs 1089.0f
09: 7e 0a                    jle 0x15                         ; <=1089.0f bits -> add path
0b: 90 90 90 90              nop x4
0f: 7d 21                    jge 0x32                         ; > -> skip path
11: 90 90 90 90              nop x4
15: f3 0f 10 46 54           movss xmm0, dword ptr [esi+0x54]
1a: f3 0f 58 05 d4 b5 c7 00  addss xmm0, dword ptr [0xc7b5d4] ; disp32 at cave+30 patched to &pushValue
22: f3 0f 11 46 54           movss dword ptr [esi+0x54], xmm0
27: d9 46 54                 fld dword ptr [esi+0x54]          ; original instruction 1
2a: d9 45 fc                 fld dword ptr [ebp-4]             ; original instruction 2
2d: eb 0e                    jmp 0x3d
2f: 90 90 90                 nop x3
32: d9 46 54                 fld dword ptr [esi+0x54]          ; skip path (no add)
35: d9 45 fc                 fld dword ptr [ebp-4]
38: eb 03                    jmp 0x3d
3a: 90 90 90                 nop x3
3d: 58                       pop eax
3e: e9 00 00 00 00           jmp rel32 -> poke+6
```

Notes for a reimplementation:
- The threshold test is on the **raw dword** at `[esi+0x54]` interpreted as a signed 32-bit int
  compared with `0x44884000` (which is the float `1089.0f`). Float bits for positive values order
  the same as signed ints. The guard makes the add idempotent: after adding ~1090 the value is
  `>1089` and future calls skip it.
- If `cave+30` points to a writable float, set it to `hudShift`; if using a static PE patch,
  put the 4-byte float in the cave or `.data` and point at its VA (the instruction only reads it).
- Equivalent shorter cave is possible (no NOP padding / branch weirdness) as long as it preserves
  EAX, restores the two `fld`s, balances the FPU stack, and uses the same threshold/one-shot guard.

---

## 4. Version offset table (from the plugin, RVAs)

The plugin's `UpdateOffsets()` switch (`Settings.Default.GameVersion`; combo box order):

| Index | Label | Aspect1 RVA | Aspect2 RVA | HUD RVA |
|---:|---|---:|---:|---:|
| 0 | Steam v.1.3.140380 | `956105` (`0xE96C9`) | `516241` (`0x7E091`) | `1179267` (`0x11FE83`) |
| 1 | Steam v.1.2.103716 | `959401` (`0xEA3A9`) | `518145` (`0x7E801`) | `1184147` (`0x121193`) |
| 2 | Steam v.1.1.100477 | `955881` (`0xE95E9`) | `516593` (`0x7E1F1`) | `1179939` (`0x120123`) |
| 3 | Steam v.1.0.32504 | `956521` (`0xE9869`) | `516065` (`0x7DFE1`) | `1179779` (`0x120083`) |
| 4 | Retail v.1.1.100477 | `956521` (`0xE9869`) | `516065` (`0x7DFE1`) | `1179779` (`0x120083`) |

At each triple, the original bytes must equal the `*Disable` bytes above. On a supported exe
the first 6/5/6 bytes are overwritten with `E9 rel32 [90]`.

**Our checked-in exe does NOT match those offsets.** `RaymanLegends/app/Rayman Legends.exe`
version `1.0.91713`, image base `0x00400000`, `.text` RVA `0x1000`, raw `0x400` (so
`fileOffset = RVA - 0xC00`). Verified equivalent sites by disassembly/semantics:

| Patch | RVA (VA) | Raw file offset | Original bytes | Evidence / meaning |
|---|---:|---:|---|---|
| Aspect1 | `0x111E49` (`0x511E49`) | `0x111249` | `D9 9E C0 00 00 00` | function at RVA `0x111DD0` resets camera/viewport fields, computes ratio from rect `[esi+0x10..0x1c]` and screen info via globals, stores `fstp [esi+0xC0]`, then sets near=1/far=10000; called from the camera-list refresh loop at RVA `0x64730` |
| Aspect2 | `0x8E371` (`0x48E371`) | `0x8D771` | `33 FF 39 7E 10` | function at RVA `0x8E350` begins by reading camera pointer from global camera list `[0x1030708]->[0]->[+4]`, loads `[camera+0xC0]` (aspect) and stores it to `[esi+4]`; then hits the patch site. Forcing `[esi+4] = 16/9` keeps this layout/UI object at 16/9 while camera aspect changes |
| HUD | `0x14FA22` (`0x54FA22`) | `0x14EE22` | `D9 46 54 D9 45 FC` | **best candidate** — function at RVA `0x14FA00` is the 2D/UI screen-space transform (only 3 callers, used from UI/camera-space conversion at `0x619481`/`0x61A001`); it loads `[esi+0x54]` as x after the site. Other byte-matching sites in this exe: `0x14F2E2`, `0x14F353` (generic UI transform getters, 1400–1700 callers each), `0x64BE75`, `0x7F8C0D`. If the visual HUD check fails, move the same HUD cave to the next candidate; the cave bytes do not depend on the site. |

For a different exe build: do **not** assume these RVAs or the WSF table. Scan `.text` for the
original byte signatures and pick the site with the surrounding semantics above (Aspect1:
`fstp [esi+0xC0]` in the camera projection/aspect update; Aspect2: the `33 FF 39 7E 10` site
immediately after a copy of `[camera+0xC0]`; HUD: the `D9 46 54 D9 45 FC` site in the 2D/UI
screen-space transform used by the HUD, not generic 3D getters).

> Cave placement for our exe: `.text` contains alignment padding (`CC` runs). A scanner found
> an 88-byte `CC` run at RVA `0x9E29A8` (raw `0x9E1DA8`). Three caves need 21 + 17 + 67 = 105 B,
> so find any unused `CC` run(s) inside `.text` (or append/extend an executable section). All
> relative `E9` jumps stay within ±2 GB easily. Never put the cave over live instructions; only
> use function-alignment `CC` padding or an added section.

---

## 5. Reimplementation plan for the WebWindows port

Preferred: **patch a copy of the user's PE bytes before translation** in both runtime paths,
because WebWindows translates the PE ahead of time and caches the wasm by content.

1. Add a small JS module (e.g. `runtime/ratio-patch.mjs` in WebWindows, or host-side helper in
   this repo referenced by the WebWindows patches):
   - Parse PE sections to map RVA→file offset; copy exe bytes (`Uint8Array`); never write to
     the user's game folder/disc.
   - Locate/validate the three original signatures (use the verified RVAs for `1.0.91713`, or
     the WSF table/signature scan for other builds). Fail soft: if pattern mismatch, log and
     leave exe unpatched rather than corrupting it.
   - Choose free `CC` cave space in `.text` (or add a new executable section if you prefer);
     write all caves with relative jumps resolved:
     - Aspect1 cave 21 B, `jmp` → site+6; immediate aspect float at cave+12.
     - Aspect2 cave 17 B, `jmp` → site+5; immediate `0x3FE38E39`.
     - HUD cave 67 B, `jmp` → site+6; put `hudShift` float in cave/data and patch `&hudShift`
       into the `addss` disp32 at cave+30 (VA = `0x00400000 + rva`).
   - Write `E9 rel32` (+ `90` for 6-byte sites) at the three sites, where
     `rel = caveVA - (siteVA + 5)`.
2. Hook the patch pass at both places where the exe bytes are read:
   - Node: `~/projects/WebWindows/runtime/node/wine.mjs` (~line 376–377, before
     `files.set(exeDos, ...)` and before translation).
   - Browser worker: `~/projects/WebWindows/runtime/web/worker.mjs` (~line 538, after
     `const exe = new Uint8Array(exeBytes)` and before `sha256`/`translatePe`/`files.set`).
   - Pass computed `aspect` + `hudShift` from the page/runner (play shell already knows the
     fixed virtual desktop size; expose it alongside the existing `?screen=` logic in
     `runtime/web/app.mjs`). Default to the desktop's W/H; do not hardcode 16:9.
   - Since patch bytes depend on aspect/shift, either apply before hashing so the translation
     cache key (`worker.mjs` `key = sha256(exe)...`) and Node cache naturally differ per
     config, or patch the cave values at runtime after cache load (if using a scratch data
     address). Applying before the key is the simplest complete approach.
3. Why not patch after translation/runtime like WSF? It can work if the WebWindows host has a
   guest executable allocation + code-cache invalidation (fast-mode SMC handling); pre-
   translation static patching avoids the allocator, W^X and cache-invalidation problems and
   gives the same runtime result. If a runtime hook is preferred, allocate an executable cave
   (guest `VirtualAlloc`/host equivalent), write the three caves, then patch sites; trigger
   the same code-write/translation-cache path WebWindows uses for self-modifying code
   (`runtime/fastmode.mjs` / `runtime/wine/codewrite.mjs`) and do it before the game creates
   its camera / first frame.
4. Keep the patches reverted/not applied for non-Rayman programs (guard by PE name/hash or
   signature check). Keep the legal rules in `PORTING.md`: patch only in memory or a runtime
   copy; no patched executable or translated module is stored in the repo.

### Optional scratch-data variant (one cache entry per exe, dynamic settings)

Instead of embedding aspect/hudShift immediates:
- In Aspect1 cave replace the 10-byte `mov dword [esi+0xC0], imm32` with `fld dword [absAspect]; fstp dword [esi+0xC0]` (or `mov eax,[absAspect]; mov [esi+0xC0],eax`; preserve no flags needed) and point `absAspect` at a writable scratch address in `.data`.
- Keep HUD's `pushValue` pointer at a fixed scratch address in `.data`.
- Host writes 4-byte floats to those scratch addresses after module load and before the game
  reaches its first camera/UI update. This avoids re-translating when the user changes
  aspect/window size. Either approach is valid; embedding values before translation is less
  moving parts.

---

## 6. Verification checklist for the next agent

1. **Unit check on the PE patcher**: assert original bytes at the three RVAs match the
   signatures before patching; assert `E9` target math; assert patched cave bytes contain
   correct aspect/shift floats; run twice is idempotent/refuse already-patched bytes.
2. **Run in browser** at `?screen=1280x720` (16:9 control), `?screen=2560x1080` (21:9) and
   `?screen=3440x1440`:
   - title/menus render without crash at 60 fps;
   - camera FOV/projection uses supplied aspect (Aspect1);
   - menu/UI layout object retains 16/9 scale (Aspect2);
   - HUD/interface is shifted by the HUD patch but does not drift each frame (the
     `>1089.0f` guard must make it one-shot);
   - capture screenshots to compare against 16:9 (`~/rl-title.png` reference, keep captures
     out of git).
3. **Disable path**: restore original bytes at the three sites (for a static pre-translation
   patch, just stop applying the patch) and confirm baseline output is unchanged.
4. **Log**: print patch site RVAs/cave RVAs/aspect/hudShift once on startup (Node + page
   console) so future game builds can be reported quickly.

---

## 7. Quick reference formulas / constants

```
float16_9      = 0x3FE38E39  // 1.7777778f
hudThreshold   = 0x44884000  // 1089.0f (raw dword compare, signed)
hudShift       = 1080.0f + float( int(CorrectedX) / int(CorrectedY) * 10 )
aspect         = float(CorrectedX) / float(CorrectedY)
Aspect1 site   : camera/viewport update, original 6B `D9 9E C0 00 00 00`
Aspect2 site   : layout/UI update, original 5B `33 FF 39 7E 10` after camera aspect copy
HUD site       : UI screen transform, original 6B `D9 46 54 D9 45 FC`
```
