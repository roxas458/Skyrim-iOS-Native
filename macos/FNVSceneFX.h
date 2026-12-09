#pragma once
#include <stdint.h>
#include "d3d9_mtld3d.h"

// Native Metal SceneFX: half-resolution GTAO, LDR-safe pyramidal bloom, filmic grading / tone mapping,
// and the Phase 3 pair -- quarter-resolution screen-space god rays and half-resolution screen-space
// contact shadows -- all applied inside mtld3d's pre-HUD scene hook (mtld3d_set_scene_hook, C ABI
// mirrored by Mtld3dSceneHookInfo / MtlD3DSceneHookFn in d3d9_mtld3d.h).
//
// The hook runs on mtld3d's submit thread with the frame's command buffer open, before the HUD's
// first pass is encoded, so everything it draws lands under the HUD and Apple's frame generation
// still captures the pre-SceneFX colour. The scene colour texture is
// MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead only, so it is never bound for compute
// writes: the hook blits it into a private copy, runs every compute pass on private intermediates,
// and finishes with one fused fullscreen render pass back into the scene colour texture.
//
// God rays and contact shadows never read back from the GPU: the sun probe (atomic counters) and the
// smoothed sun state live in two 64-byte MTLStorageModePrivate buffers, cleared and consumed entirely
// by compute shaders. The engine sun direction comes from macbeth_scene_sun_get() (scene_camera.h),
// which only Skyrim LE can fill; Fallout 3 / New Vegas / Oblivion fall back to the brightness centroid
// of the sky for god rays and keep contact shadows off.
//
// Zero per-frame allocations. The library, every pipeline, the samplers and the intermediate
// textures are cached and only rebuilt when the device, the extent or the colour format changes.
//
// Toggles come from FNVSceneFXConfig through fnv_graphics_get_scene_fx() (macos/FNVDisplay.h), so
// FNV_SCENE_GTAO / FNV_SCENE_BLOOM / FNV_SCENE_TONEMAP / FNV_SCENE_GODRAYS /
// FNV_SCENE_CONTACT_SHADOWS / FNV_SCENE_FX_DEBUG override them per run. FNV_SCENE_FX_DEBUG=3
// visualises the contact shadows and god rays on their own.
// The mtld3d bridge only registers this hook when fnv_graphics_scene_fx_active() is non-zero.

// The pre-HUD scene hook itself. Matches MtlD3DSceneHookFn; all pointers are borrowed for the call.
void fnv_mtld3d_scene_hook(void *device, void *cmd_buf,
                           void *scene_color_tex, void *scene_depth_tex, void *fp_depth_tex,
                           const Mtld3dSceneHookInfo *info, void *userdata);

// Drops every cached Metal object. Called on device teardown; safe to call at any time.
void fnv_scene_fx_reset(void);