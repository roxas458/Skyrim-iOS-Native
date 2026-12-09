# Session Report — Fallout 3 Micro-Stutter (#13) & Apple Frame Gen Pacing / Synchronization Fix (2026-12-05)

## 1. Overview
This session resolved two distinct frame-pacing bugs spanning Fallout 3 (native, without Frame Generation) and Skyrim (Apple Frame Gen 2x/4x):

1. **Fallout 3 GOTY periodic micro-stutter without Frame Gen (GitHub Issue #13, commit `8aaaf10`)**: unconditional per-frame `scene_camera` capture and an unbounded `.data` memory scan running on the `Present()` thread even when camera-driven Frame Gen was disabled.
2. **Skyrim Apple Frame Gen permanent half-FPS lock and intermittent 1–10s drops**: a two-part pacing and synchronization issue in `FNVPostProcess.m`, `d3d9_metal.m`, and `FNVAppleFG.m` that first locked 2x Frame Gen into an infinite 1-frame-late drop spiral (`30 FPS`), and then allowed dense GPU-bound scenes to miss the ANE completion window by a few milliseconds.

---

## 2. Part 1 — Fallout 3 GOTY Micro-Stutter Without Frame Gen (#13)

### Symptom
Users reported periodic micro-stutters in Fallout 3 GOTY with Frame Generation turned off, particularly on 1.7.0.3 Steam/GOG builds where the hardcoded `BSSceneGraph` singleton address from 1.7.0.4 (`0x01318E64`) does not match.

### Root Cause
1. In `upstream/recomp/host/d3d9_mtld3d.c`, `M_Dev_Present`, `M_Dev_PresentEx`, `M_Swap_Present`, and `M_Dev_Clear` called `macbeth_scene_camera_capture_present()` and `macbeth_scene_camera_note_clear()` on every frame even when camera-driven Apple Frame Gen (`MetalFX Camera`) was inactive.
2. In `upstream/recomp/host/scene_camera.c`, when `KNOWN_SINGLETON_VA` failed to resolve a valid `NiCamera`, the fallback `.data` scanner re-ran every 30 frames indefinitely (`g_scan_cooldown = 30`), issuing thousands of `mach_vm_read_overwrite` syscalls per scan directly on the `Present()` path.
3. On Fallout 3 builds, the scene graph owner vtable can also match `.?AVSceneGraph@@` rather than only `.?AVBSSceneGraph@@`.

### Resolution (Commit `8aaaf10`)
- **`upstream/recomp/host/d3d9_mtld3d.c`**: Added an atomic `g_scene_camera_capture_needed` flag driven by `d3d9_mtld3d_set_scene_color_capture()`, gating `macbeth_scene_camera_capture_present()` and `macbeth_scene_camera_note_clear()` so zero camera-capture work runs when camera-driven Frame Gen is off.
- **`upstream/recomp/host/scene_camera.c`**:
  - Added `.?AVSceneGraph@@` (`OWNER_RTTI_NAME_ALT`) as a valid owner vtable on Fallout 3.
  - Filtered out `.text` and `.rdata` pointers before calling `extract_cam_from_owner()` during `.data` scans.
  - Bounded `.data` fallback discovery with exponential backoff (`g_scan_cooldown = 60u << g_scan_attempts`, capped at `MAX_DATA_SCAN_ATTEMPTS = 6`), cleanly disabling further scans if a build does not match.

---

## 3. Part 2 — Apple Frame Gen Permanent Half-FPS Lock (Skyrim)

### Symptom
In Skyrim (`1920x1200 -> 2560x1600`, MetalFX Spatial, MSAA 2x, 60 Hz VSync, 6 visual mods) with **Apple Frame Gen 2x (Performance)** enabled, gameplay held a locked **60 FPS** for ~30 seconds, then dropped to **30 FPS** and remained stuck at half frame rate permanently. (This was not seen with LSFG because LSFG encodes synchronously inside the present command buffer and always takes the 2-drawable path.)

### Diagnostic Capture (`FNV_APPLE_FG_DEBUG=1`)
Capturing `stderr` in `/Users/pedro/Library/Logs/Skyrim/skyrim.log` showed:
- **Frames 24–1313 (~30s gameplay)**: ANE `1280x720 2x` ran smoothly at `avg 8.7 ms`, never slowed down, and never fell back to MetalFX.
- **Frame 1314**: A single frame entered `fg_present_impl` slightly before `ANE submit 1313-1314` finished (`have == 0`).
- **Frames 1315–1405 (infinite 1-frame-late drop spiral)**:
```text
[apple-fg] generate 1313-1314 (ANE)
[apple-fg] ANE submit 1313-1314 count=1 out=1
[apple-fg] generate 1314-1315 (ANE)
[apple-fg] ANE submit 1314-1315 count=1 out=0
[apple-fg] drop image 1313-1314 (last capture 1315)
[apple-fg] generate 1315-1316 (ANE)
[apple-fg] ANE submit 1315-1316 count=1 out=1
[apple-fg] drop image 1314-1315 (last capture 1316)
...
[apple-fg] 91 intervals without an image; pausing for 10 s
```
- **Frames 1766–1769 (immediate re-entry after 10s pause)**: The post-pause warmup frame also returned `FNVAppleFGReal` and immediately fell back into the exact same drop loop.

### Root Cause #1 — Pacing Collapse on `FNVAppleFGReal`
1. When `fg.status == FNVAppleFGGenerated`, `macos/FNVPostProcess.m` presents **2 drawables** (4 in 4x mode) at `slot_dur` (`1 / (ref_hz + 2) ≈ 16.13 ms` at 60 Hz), establishing a **33.33 ms** real-frame interval (`30 real FPS -> 60 presented FPS`). GPU completion + ANE (`8.7 ms`) easily fits inside `33.33 ms`.
2. Whenever **any** single frame misses (a micro-hitch, a scene cut via `fg_cut_is_cut`, or post-pause warmup), `fg_present_impl` returns `FNVAppleFGReal`.
3. `macos/FNVPostProcess.m` (and legacy `upstream/recomp/host/d3d9_metal.m`) presented `FNVAppleFGReal` as **1 drawable** with `present_dur` (**16.17 ms = 1 VSync**).
4. Cutting the real-frame interval from `33.33 ms` to `16.67 ms` caused `GPU completion + 8.7 ms ANE` to exceed `16.67 ms` by a few milliseconds on every subsequent frame. Every generated image arrived 1 frame late, got discarded (`drop image`), returned `FNVAppleFGReal` (`16.17 ms`) again, and locked into a permanent drop spiral.
5. **Scope**: Affected all async Apple Frame Gen modes (`ANE 2x`, `ANE 4x`, `MetalFX Quality 2x`). Did not affect MetalFX Temporal upscaling on its own.

### Fix #1 — Preserve Base Cadence on `FNVAppleFGReal`
- **`macos/FNVPostProcess.m`**: In the `fg.status == FNVAppleFGReal && fg.realTex` branch, when `min_dur > 0.0`, pace the single real drawable at `base_slot * fg_mult` (e.g., `~32.26 ms` for 2x at 60 Hz, `~64.52 ms` for 4x), where `base_slot = min(slot_dur, present_dur)` avoids overshooting hardware VSync boundaries across 60/120 Hz refresh rates and FPS caps. `FNVAppleFGInactive` remains paced at `present_dur` so native FPS is uncapped when FG is truly paused or inactive.
- **`upstream/recomp/host/d3d9_metal.m`**: Applied the same `afterMinimumDuration` base-cadence pacing to `FNVAppleFGReal` when `layer.displaySyncEnabled` is enabled (legacy `--no-mtld3d` backend parity).

---

## 4. Part 3 — Intermittent 1–10s Drops Under Heavy GPU Load

### Post-Fix #1 Observation
With Fix #1 applied, the permanent 30 FPS lock was eliminated and Apple Frame Gen always recovered, but dense modded areas in Skyrim still triggered noticeable 1–10 second drops before recovering.

### Root Cause #2 — CPU Encode vs. GPU+ANE Completion Race
In `mtld3d`, `fg_present_impl(N+1)` runs on the presenter thread at **CPU encode time**, while `render_cb(N+1)` still has ~15–25 ms of GPU work queued ahead of `present_cb(N+1)`. Because `ANE(N-1, N)` only starts in `present_cb(N)`'s `addCompletedHandler` (after `render_cb(N)` finishes on GPU), whenever `GPU_time(N) + 8.5 ms` slightly exceeded `33.33 ms`, `ANE(N-1, N)` finished **1–8 ms after** `fg_present_impl(N+1)` checked `g_res_valid`. Without waiting, `fg_present_impl(N+1)` immediately took a miss; sustained dense scenes (> 90 consecutive misses, ~3s) then hit `g_miss_streak > 90` and triggered the 10-second pause.

### Fix #2 — Bounded Result Wait in `macos/FNVAppleFG.m`
- Added a lightweight `pthread_mutex_t` / `pthread_cond_t` synchronizer (`fg_wait_expect`, `fg_wait_notify`, `fg_wait_reset`, `fg_wait_for_seq` using `pthread_cond_timedwait_relative_np` for monotonic relative timeouts).
- At the start of `fg_present_impl`, when an engine is active and the expected pair (`prev_seq`) is still in flight, the presenter thread releases `g_lock` and waits up to `clamp(interval * 0.40, 4 ms, 14 ms)` (e.g., up to `13.3 ms` at 30 Hz base).
- `fg_wait_notify()` wakes the presenter immediately on ANE/MetalFX publish, scene cut, error, or reset (`fg_wait_reset()`). Because the GPU is still busy executing `render_cb(N+1)` during this window, absorbing the 1–13 ms overlap adds zero GPU overhead and prevents late-arrival drops.

---

## 5. Verification
Re-tested Skyrim (`1920x1200 -> 2560x1600`, MetalFX Spatial, MSAA 2x, 6 visual mods, Apple Frame Gen 2x Performance) on Apple Silicon M1 with `FNV_APPLE_FG_DEBUG=1` while walking and panning the camera rapidly:

- `drop image` occurrences: **0**
- `pausing for 10 s` occurrences: **0**
- `scene cut` / `ANE failed` / `no free` / MetalFX fallback occurrences: **0**
- Every captured pair (`ANE submit N-N+1`) completed and presented cleanly. Brief HUD dips to ~57 FPS during rapid camera stress reflect normal native GPU frame-time peaks rather than Frame Generation drops or desynchronization.

---

## 6. Addendum (2026-12-06) — Thermal Throttling Diagnosis, Tick Fix / Havok Fix Audit, `fnv-mac` Comparison & Skyrim VSync Toggle

### 6.1 Native Half-FPS Drop Without Frame Gen (M1 Fanless Thermal Throttling)
A follow-up investigation checked why Skyrim running natively without Frame Generation (`2560x1600`, 60 FPS cap) could drop roughly in half after 30–60 seconds (`~41 -> ~20 FPS`, or `~30 -> ~15 FPS` with Enhanced Visuals), resembling the earlier Apple FG lock.

- **Apple FG decoupling verified:** With Frame Generation off, `g_scene_camera_capture_needed == 0` and `FNVPostProcess.m` takes the zero-overhead fast path; Apple FG does not interfere with native frame pacing on Skyrim or Fallout.
- **`powermetrics` root cause:** Capturing `sudo powermetrics --samplers gpu_power,thermal -i 2000` on a fanless `MacBookAir10,1` (Apple M1) showed the GPU frequency ramping to **`1273 MHz`** for ~16 seconds, stepping down to **`859 MHz`**, and then collapsing and staying pinned at **`396 MHz`** (< 1/3 peak clock). That 3.2× clock drop directly explains GPU time doubling (`17.9 ms -> 37.4 ms`) and FPS halving, as well as why `75%` (`1920x1200`) MetalFX Spatial + 2x Frame Generation (30 real FPS) avoids crossing the thermal/power cliff.

### 6.2 Tick Fix / Havok Fix Status Across All Four Games
Audited `upstream/recomp/rt_dispatch.c`, `upstream/recomp/host/d3d9.c`, `upstream/recomp/host/d3d9_mtld3d.c`, and `upstream/recomp/host/shims_kernel32.c`:

- **Fallout: New Vegas & Fallout 3 — Working:**
  - `rt_tickfix_discover_image()` (`rt_dispatch.c`) performs a case-insensitive scan (`rt_tf_find_str`) for `"fmaxtime:havok"` and `"ifpsclamp:general"`, supporting both `.data` globals and `.text` static-initializer fallbacks, and both VS2005/2008 (`getint`: FNV, FO3 GOG 1.7.0.3) and VS2019 (`inlined`: FO3 Steam 1.7.0.4).
  - Driven on every `Present()` in both legacy `d3d9.c` and `d3d9_mtld3d.c`, decoupling `BSTimer::fClamp` (`0.25..50 ms`, keeping game speed exactly `1.000x` up to 4000 FPS) from Havok `fMaxTime` (`(fClamp / 1000) * 0.995`, clamped to a safe 300 Hz floor), plus secondary `BSTimer::Update(GetTickCount())` hooks in `shims_kernel32.c` (`rt_fallout_tickfix_before_gtc`) to bypass the 10 ms `Sleep(10 - d)` floor.
  - Verified by `tests/tickfix_discover_test.c` (all assertions passing across 60–400 FPS).
- **Oblivion (1.2.0416) — Working:**
  - `rt_oblivion_tickfix_update()` (`rt_dispatch.c`) triggers directly from `rt_call()` on the Win32 import call at return address `0x0040D8A5` (right before `TimeGlobal::Update` `0x0047D170`), so it is backend-agnostic (works under both `mtld3d` and legacy). It updates `TimeGlobal::fClamp` (`0x00B33E94`) and Havok `fMaxTime` (`0x00B097C0`) with the `0.995` factor.
- **Skyrim LE (1.9.32.0.8) — Bug Found & Fixed (`upstream/recomp/host/d3d9.c`):**
  - **Bug:** `skyrim_find_cstr()` used case-sensitive `memcmp` for `"fMaxTime:Havok"` and `"fMaxTimeComplex:Havok"`, whereas `TESV.exe` stores both strings in uppercase (`"fMaxTime:HAVOK"` at `0x1161fd4` -> Setting data at `0x12d19e8`; `"fMaxTimeComplex:HAVOK"` at `0x1161f8c` -> Setting data at `0x12d19c4`). Discovery therefore always failed silently on Skyrim LE.
  - **Fix:** Updated `skyrim_find_cstr()` to match `rt_tf_find_str()` (case-insensitive ASCII folding with trailing NUL check) searching `"fMaxTime:HAVOK"` / `"fMaxTimeComplex:HAVOK"`, and applied the same `dt * 0.995` anti-`CVTTSS2SI`-truncation factor used in Fallout and Oblivion (`fMaxTime` clamped to `[1/300, 1/60]`, `fMaxTimeComplex` clamped to `[1/150, 1/30]`).

### 6.3 Comparison with `fnv-mac` / `fnv-decomp-4-mac`
Inspected `fnv-mac` (`game.c`, `hooks.txt`, `launcher.m`) to compare frame-rate unlocking approaches:
- `fnv-mac` unlocks frame rate via hardcoded FNV-specific hooks/addresses (patching `iPresentInterval`, `BSTimer` / `GetTickCount`, and fixed `fMaxTime` adjustments tailored to a single `FalloutNV.exe` layout).
- MacBeth's Fallout Tick Fix is more general and robust: it discovers `fMaxTime`, `iFPSClamp`, `g_BSTimer`, and secondary `BSTimer::Update` `GetTickCount()` call sites dynamically from the loaded PE image (supporting FNV, FO3 1.7.0.3 GOG, and FO3 1.7.0.4 Steam without hardcoded addresses), decouples `fClamp` from Havok's 300 Hz floor so game speed never drifts at 400+ FPS, and applies the `0.995` truncation margin to eliminate alternating 0/1/2-step Havok micro-stutter.

### 6.4 Skyrim VSync Toggle (`macos/OptionsSkyrim.m`) & Empirical Results
Previously `OptionsSkyrim.m` hardcoded `vsync = YES` in `FNVLaunchSettings` and did not write `iPresentInterval` to `SkyrimPrefs.ini`.
- Added a **Vertical Sync** checkbox (`SkyrimVSync` preference, default ON, overridden by `FNV_NOVSYNC=1`), wired `opts.vsync` into `FNVLaunchSettings`, and persisted `iPresentInterval` (`1`/`0`) under `[Display]` in `SkyrimPrefs.ini`.
- **In-game verification on M1 (60 Hz panel):**
  - `1920x1200 -> 2560x1600` (MetalFX Spatial, High, no FG): at identical GPU time (`15.46 ms` vs `15.42 ms`), **VSync On** yielded **36.9 FPS** (16.7 ↔ 33.3 ms vblank snapping), while **VSync Off** yielded **49.3 FPS** (+33%).
  - `1280x800 -> 2560x1600` (Low, VSync Off, Unlocked): flat **77.7 FPS** (`7.61 ms` GPU, `12.87 ms` frame interval) with the repaired Skyrim Havok Fix active.
- **Recommended VSync guidance:**
  - **VSync ON:** Best when using **Frame Generation 2x** targeting the display refresh (e.g., 30 real -> 60 presented FPS on a 60 Hz display), because `FNVPostProcess.m` applies the 60 Hz VSync margin (`1 / (ref_hz + 2) ≈ 16.13 ms` per drawable slot) for a flat `16.67 ms` cadence; also best when native FPS holds 60/80/120 Hz cleanly.
  - **VSync OFF:** Best for native rendering **without Frame Gen** when GPU-bound in the 35–55 FPS range on a 60 Hz display (avoids vblank half-rate drops), or when running **Unlocked / > 60 FPS** for minimum latency.
