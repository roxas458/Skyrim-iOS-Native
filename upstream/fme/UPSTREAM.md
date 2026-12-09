# Vendored Upstream: FNV-Mac-Extension (FME)

- **Repository:** https://github.com/bmbowdish/FNV-Mac-Extension
- **License:** GPL-3.0-or-later (Copyright (C) 2026 Braden Bowdish; see `LICENSE` and `CREDITS.md`)
- **Vendored commit:** `fa3b7ec56f4efb24fa4872deb6aed86d11f08bee`
- **Local MacBeth deltas (kept minimal for easy upstream sync):**
  1. `fme_jip.c`: `#ifdef MACBETH_HOST` in the two `fpop()` helpers to read Ghidra/MacBeth's shift-register x87 layout via `fme_x87_pop(cpu)` (`return fme_x87_pop(cpu);` in both).
  2. `plugin_names.txt`: a `#Project Nevada` section (base `2125`) for the eight `PN_*` commands below; nothing
     else in the file moved.
  3. `fme_nvse_input.c`: `fme_nvse_list_clear()`, a non-static entry point onto the file's own `ListClear` code, so
     `fme_jip.c` can give Project Nevada's `PN_ListClear` the same BGSListForm handling instead of a copy of it.
  4. `fme_jip.c`: 17 extender-plugin commands, written here (none copied from an extender; see the file header for the
     sources read for behaviour). Their layouts were checked against xNVSE's, JIP LN NVSE's and CommonLibNV's headers:
     * Project Nevada (`pn_nvse.dll`) — the eight commands Project Nevada Core and Rebalance call:
       `PN_GetProjectileExplosion`, `PN_GetExplosionDamage`, `PN_GetExplosionForce`, `PN_SetExplosionDamage`,
       `PN_SetExplosionForce`, `PN_ListClear`, `PN_GetConditionDamagePenalty`, `PN_SetConditionDamagePenalty`.
     * Just Assorted Mods (JAM) — its JIP LN NVSE and JohnnyGuitar NVSE commands: `SetIdleAnimPath`, `StopIdle`,
       `GetNifBlockTranslation`, `GetAnimSequenceFrequency`, `PlayAnimSequence`, `RefreshItemsList`,
       `GetSelectedItemRef`, `ShowQuantityMenu`, `HighlightBodyPartAlt`.
     With these registered, both mods scan as `Ready` in the mod manager instead of `Partial`.
  5. Nothing else is modified. Everything else MacBeth needs lives outside this directory:
     - `upstream/recomp/host/fme_shim/` — the isolated runtime view (`rt32.h`, `cpu32.h`) the 18
       translation units here are compiled against, plus the declarative host hook list.
     - `upstream/recomp/host/fme_macbeth_shim.{h,c}` — the host side of that contract, including the
       Data/ VFS routing these sources expect (MacBeth's overlay resolver in `shims_files.c`).

## How MacBeth builds it

`tools/build.py` compiles the 18 `*.c` files listed in `fme.mk` with

    -DWITH_FME -DMACBETH_HOST -I upstream/recomp/host/fme_shim -I upstream/fme -I <tmp, plugin_names.inc>

and deliberately **not** with `-I upstream/recomp` or `-I upstream/recomp/host`: these sources must
never see `rt.h`/`host.h`, whose `CPU` and accessors differ from `fme_shim/cpu32.h` and
`fme_shim/rt32.h`. `plugin_names.inc` is generated from `plugin_names.txt` by the same rule `fme.mk`
uses, and the extension is linked with `-lz` (`fme_compat.c` unpacks plugin BSAs).

`--legacy-script-ext` (Fallout: New Vegas only) keeps the older `upstream/recomp/host/script_ext.c`
shim and skips this directory entirely. Fallout 3, Oblivion and Skyrim never compile it.