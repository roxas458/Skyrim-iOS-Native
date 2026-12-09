#pragma once
#include <stddef.h>
#include <stdint.h>

// Graphics upscaler, as fnv_graphics_configure takes it.
//   0 = Bilinear        the guest renders at the scaled size; the present stretches it.
//   1 = MetalFX Spatial the guest renders at the scaled size; MetalFX Spatial upscales it.
//   2 = MetalFX Temporal the guest sees the full native output size; only the scene is
//                        rendered at fnv_display_scale_percent() (mtld3d scene-only scale).
// FNV_UPSCALER=temporal|spatial|bilinear (or 2|1|0) overrides the configured value.
#define FNV_UPSCALER_BILINEAR 0
#define FNV_UPSCALER_SPATIAL 1
#define FNV_UPSCALER_TEMPORAL 2

void fnv_display_configure(unsigned native_width, unsigned native_height);

// Physical display mode descriptor passed from CoreGraphics to fnv_select_physical_panel_size().
typedef struct FNVDisplayModeDesc {
    unsigned logical_w;
    unsigned logical_h;
    unsigned pixel_w;
    unsigned pixel_h;
    int is_native;
} FNVDisplayModeDesc;

// Selects the physical panel resolution from CoreGraphics display modes, preferring 1x non-scaled
// physical modes over 2x HiDPI scaled backing modes (fixes external 4K monitors without
// kDisplayModeNativeFlag or with HiDPI modes marked native from rendering at ~5K backing size).
void fnv_select_physical_panel_size(const FNVDisplayModeDesc *modes, size_t count,
                                    double cur_aspect,
                                    unsigned backing_w, unsigned backing_h,
                                    unsigned *out_panel_w, unsigned *out_panel_h);
// Native output size, the render scale in percent (50..100, default 100) and the guest-visible
// size. The guest-visible size depends on the upscaler: scaled for 0/1, native for 2.
void fnv_display_configure_scaled(unsigned native_w, unsigned native_h, unsigned scale_pct);
unsigned fnv_display_scale_percent(void);
unsigned fnv_display_width(void);
unsigned fnv_display_height(void);
void fnv_display_client(unsigned width, unsigned height);
unsigned fnv_client_width(void);
unsigned fnv_client_height(void);
const char *fnv_display_adapter_description(void);
void fnv_display_set_refresh(int hz);
int fnv_display_refresh(void);
void fnv_display_set_max_fps(int fps);
int fnv_display_max_fps(void);
void fnv_display_set_vsync(int enabled);
int fnv_display_vsync(void);
// Re-derives the guest-visible size for the new upscaler, so either call order gives the same size.
void fnv_graphics_configure(int upscaler, int aa);
int fnv_graphics_upscaler(void);
void fnv_graphics_set_sharpness(int sharpness);
int fnv_graphics_sharpness(void);

// Native Metal scene effects (macos/FNVSceneFX.m), applied by mtld3d's pre-HUD scene hook.
// Every field defaults to 0, which is the zero-overhead case: with nothing enabled the
// bridge registers no scene hook at all, so mtld3d never tracks depth or the scene camera
// for it (GitHub Issue #13 invariant).
typedef struct FNVSceneFXConfig {
    int gtao;            // 0 = off, 1 = medium (2 dirs x 4 steps), 2 = high (3 dirs x 4 steps)
    int bloom;           // 0 = off, 1 = on (4-level LDR-safe pyramid)
    int tonemap;         // 0 = off, 1 = subtle SE, 2 = filmic warm SE
    int godrays;         // 0 = off, 1 = on (quarter-res screen-space light shafts)
    int contact_shadows; // 0 = off, 1 = on (half-res screen-space contact shadows)
    int dof;             // 0 = off, 1 = on (optional subtle depth of field, never blurs 1st person)
    int debug_mode;      // 0 = off, 1 = pure AO, 2 = linear depth + FP mask, 3 = SSCS + god rays
} FNVSceneFXConfig;

// Stores the configured scene-FX toggles (values are clamped to their valid ranges).
void fnv_graphics_set_scene_fx(const FNVSceneFXConfig *cfg);
// Returns the configured toggles with the FNV_SCENE_* environment overrides applied on top.
void fnv_graphics_get_scene_fx(FNVSceneFXConfig *out);
// Non-zero when the configured scene FX needs the pre-HUD hook. Every effect pulls it in, DoF included.
int fnv_graphics_scene_fx_active(void);
