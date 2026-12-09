#include "FNVDisplay.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// Configured on the main thread before the guest starts. Uses native desktop resolution
// (or scaled internal render resolution with MetalFX/bilinear upscale to output resolution).
// The guest-visible size is re-derived by apply_render_size() whenever the scale or upscaler changes.
static unsigned width = 1280, height = 720, client_width = 1280, client_height = 720;
static unsigned output_width = 0, output_height = 0;
static unsigned scale_percent = 100u; // requested render scale, 50..100
static int display_refresh_hz = 60;
static int display_max_fps = 60;  // 0 = Unlocked, >0 = cap (60/80/90/120)
static int display_vsync = 1;     // 0 = Off, 1 = On
static int graphics_upscaler = FNV_UPSCALER_SPATIAL;
static int graphics_aa = 0;       // 0 = Off, 1 = SMAA, 2 = FXAA
static int graphics_sharpness = 0; // 0 = Off, 1 = Light, 2 = Balanced, 3 = Strong

// The guest-visible size for the current scale and upscaler. Bilinear and Spatial render the
// guest at the scaled size and upscale it. Temporal keeps the guest at the native output size and
// renders only the scene at the scale (mtld3d scene-only scale), so the HUD and the back buffer stay native.
static void apply_render_size(void) {
    if (!output_width || !output_height) return;
    unsigned rw = output_width, rh = output_height;
    if (graphics_upscaler != FNV_UPSCALER_TEMPORAL && scale_percent < 100u) {
        rw = ((output_width * scale_percent / 100u) / 2u) * 2u;
        rh = ((output_height * scale_percent / 100u) / 2u) * 2u;
        if (rw < 640u) rw = 640u;
        if (rh < 480u) rh = 480u;
        if (rw > output_width) rw = output_width;
        if (rh > output_height) rh = output_height;
    }
    width = client_width = rw;
    height = client_height = rh;
}

void fnv_display_configure_scaled(unsigned native_w, unsigned native_h, unsigned scale_pct) {
    if (!native_w || !native_h) return;
    unsigned ow = (native_w / 2u) * 2u;
    unsigned oh = (native_h / 2u) * 2u;
    if (ow < 640u) ow = 640u;
    if (oh < 480u) oh = 480u;
    output_width = ow;
    output_height = oh;

    if (scale_pct == 0u) scale_pct = 100u;
    if (scale_pct < 50u) scale_pct = 50u;
    if (scale_pct > 100u) scale_pct = 100u;
    scale_percent = scale_pct;

    apply_render_size();
}

unsigned fnv_display_scale_percent(void) { return scale_percent; }

void fnv_display_configure(unsigned nw, unsigned nh) {
    fnv_display_configure_scaled(nw, nh, 100u);
}

void fnv_select_physical_panel_size(const FNVDisplayModeDesc *modes, size_t count,
                                    double cur_aspect,
                                    unsigned backing_w, unsigned backing_h,
                                    unsigned *out_panel_w, unsigned *out_panel_h) {
    // Priority tiers (pick the largest-pixel mode in the highest non-empty tier):
    //   0: native && 1x (pixel == logical) && matches active aspect ratio
    //   1: native && 1x (any aspect)
    //   2: native && matches active aspect ratio (e.g. panel that only advertises HiDPI native)
    //   3: non-native && 1x && matches active aspect ratio (external 4K/ultrawide without native flag)
    //   4: native (any)
    //   5: 1x (any)
    uint64_t best_pixels[6] = {0};
    unsigned best_w[6] = {0};
    unsigned best_h[6] = {0};

    for (size_t i = 0; i < count && modes; i++) {
        unsigned pw = modes[i].pixel_w;
        unsigned ph = modes[i].pixel_h;
        if (pw < 640u || ph < 480u || pw > 16384u || ph > 16384u) continue;
        unsigned lw = modes[i].logical_w;
        unsigned lh = modes[i].logical_h;
        int is_1x = (lw > 0u && lh > 0u && pw == lw && ph == lh);
        int is_native = modes[i].is_native != 0;
        int aspect_ok = (cur_aspect > 0.0 && fabs(((double)pw / (double)ph) - cur_aspect) <= 0.05);
        uint64_t pixels = (uint64_t)pw * (uint64_t)ph;

        int tier = -1;
        if (is_native && is_1x && aspect_ok) tier = 0;
        else if (is_native && is_1x) tier = 1;
        else if (is_native && aspect_ok) tier = 2;
        else if (is_1x && aspect_ok) tier = 3;
        else if (is_native) tier = 4;
        else if (is_1x) tier = 5;

        if (tier >= 0 && pixels > best_pixels[tier]) {
            best_pixels[tier] = pixels;
            best_w[tier] = pw;
            best_h[tier] = ph;
        }
    }

    unsigned panel_w = backing_w;
    unsigned panel_h = backing_h;
    for (int t = 0; t < 6; t++) {
        if (best_w[t] > 0u && best_h[t] > 0u) {
            panel_w = best_w[t];
            panel_h = best_h[t];
            break;
        }
    }
    if (out_panel_w) *out_panel_w = panel_w;
    if (out_panel_h) *out_panel_h = panel_h;
}

unsigned fnv_display_width(void) { return width; }
unsigned fnv_display_height(void) { return height; }
unsigned fnv_output_width(void) { return output_width; }
unsigned fnv_output_height(void) { return output_height; }

void fnv_display_client(unsigned w, unsigned h) {
    if (w && h) {
        client_width = w;
        client_height = h;
    }
}

unsigned fnv_client_width(void) { return client_width; }
unsigned fnv_client_height(void) { return client_height; }

void fnv_display_set_refresh(int hz) { if (hz > 0) display_refresh_hz = hz; }
int fnv_display_refresh(void) { return display_refresh_hz; }

void fnv_display_set_max_fps(int fps) {
    if (fps < 0) fps = 0;
    display_max_fps = fps;
}
int fnv_display_max_fps(void) {
    const char *env = getenv("FNV_MAX_FPS");
    if (env && env[0]) {
        int v = atoi(env);
        // Launcher caps are 0 (Unlocked), 60, 80 (ProMotion), 90 and 120; any positive override wins.
        return v > 0 ? v : 0;
    }
    if (getenv("FNV_NOVSYNC")) return 0;
    return display_max_fps;
}

void fnv_display_set_vsync(int enabled) { display_vsync = enabled ? 1 : 0; }
int fnv_display_vsync(void) {
    if (getenv("FNV_NOVSYNC")) return 0;
    return display_vsync;
}

// FNV_UPSCALER overrides the configured upscaler: temporal|spatial|bilinear, or 2|1|0.
// Unrecognized values are ignored.
static int upscaler_from_env(int configured) {
    const char *env = getenv("FNV_UPSCALER");
    if (!env || !env[0]) return configured;
    if (!strcasecmp(env, "temporal") || !strcmp(env, "2")) return FNV_UPSCALER_TEMPORAL;
    if (!strcasecmp(env, "spatial") || !strcmp(env, "1")) return FNV_UPSCALER_SPATIAL;
    if (!strcasecmp(env, "bilinear") || !strcmp(env, "0")) return FNV_UPSCALER_BILINEAR;
    return configured;
}

void fnv_graphics_configure(int upscaler, int aa) {
    int chosen = upscaler_from_env(upscaler);
    if (chosen < FNV_UPSCALER_BILINEAR || chosen > FNV_UPSCALER_TEMPORAL) chosen = FNV_UPSCALER_SPATIAL;
    graphics_upscaler = chosen;
    graphics_aa = aa;
    apply_render_size();
}
int fnv_graphics_upscaler(void) { return graphics_upscaler; }
int fnv_graphics_aa(void) { return graphics_aa; }

void fnv_graphics_set_sharpness(int sharpness) {
    if (sharpness < 0) sharpness = 0;
    if (sharpness > 3) sharpness = 3;
    graphics_sharpness = sharpness;
}

int fnv_graphics_sharpness(void) {
    const char *env = getenv("FNV_SHARPNESS");
    if (!env || !env[0]) env = getenv("SKYRIM_SHARPNESS");
    if (env && env[0]) {
        if (!strcasecmp(env, "off") || !strcasecmp(env, "none") || !strcmp(env, "0")) return 0;
        if (!strcasecmp(env, "light") || !strcmp(env, "1")) return 1;
        if (!strcasecmp(env, "balanced") || !strcmp(env, "2")) return 2;
        if (!strcasecmp(env, "strong") || !strcmp(env, "3")) return 3;
    }
    return graphics_sharpness;
}

// ---- Scene FX toggles (FNVSceneFX.m) ------------------------------------------------------------
// All zero by default: with nothing enabled the mtld3d bridge registers no pre-HUD scene hook and
// mtld3d skips scene depth tracking and camera capture entirely (GitHub Issue #13).
static FNVSceneFXConfig graphics_scene_fx;

static int clamp_choice(int v, int max) {
    if (v < 0) return 0;
    return v > max ? max : v;
}

void fnv_graphics_set_scene_fx(const FNVSceneFXConfig *cfg) {
    if (!cfg) {
        memset(&graphics_scene_fx, 0, sizeof graphics_scene_fx);
        return;
    }
    graphics_scene_fx.gtao = clamp_choice(cfg->gtao, 2);
    graphics_scene_fx.bloom = clamp_choice(cfg->bloom, 1);
    graphics_scene_fx.tonemap = clamp_choice(cfg->tonemap, 2);
    graphics_scene_fx.godrays = clamp_choice(cfg->godrays, 1);
    graphics_scene_fx.contact_shadows = clamp_choice(cfg->contact_shadows, 1);
    graphics_scene_fx.dof = clamp_choice(cfg->dof, 1);
    graphics_scene_fx.debug_mode = clamp_choice(cfg->debug_mode, 3);
}

// Parses one 0..max toggle from `env`; leaves `configured` untouched when unset, empty or invalid.
static int scene_fx_from_env(const char *env, int configured, int max) {
    if (!env || !env[0]) return configured;
    char *end = NULL;
    long v = strtol(env, &end, 10);
    if (end == env || *end != 0 || v < 0 || v > max) return configured;
    return (int)v;
}

void fnv_graphics_get_scene_fx(FNVSceneFXConfig *out) {
    if (!out) return;
    FNVSceneFXConfig cfg = graphics_scene_fx;
    cfg.gtao = scene_fx_from_env(getenv("FNV_SCENE_GTAO"), cfg.gtao, 2);
    cfg.bloom = scene_fx_from_env(getenv("FNV_SCENE_BLOOM"), cfg.bloom, 1);
    cfg.tonemap = scene_fx_from_env(getenv("FNV_SCENE_TONEMAP"), cfg.tonemap, 2);
    cfg.godrays = scene_fx_from_env(getenv("FNV_SCENE_GODRAYS"), cfg.godrays, 1);
    cfg.contact_shadows = scene_fx_from_env(getenv("FNV_SCENE_CONTACT_SHADOWS"), cfg.contact_shadows, 1);
    cfg.dof = scene_fx_from_env(getenv("FNV_SCENE_DOF"), cfg.dof, 1);
    cfg.debug_mode = scene_fx_from_env(getenv("FNV_SCENE_FX_DEBUG"), cfg.debug_mode, 3);
    *out = cfg;
}

int fnv_graphics_scene_fx_active(void) {
    FNVSceneFXConfig cfg;
    fnv_graphics_get_scene_fx(&cfg);
    // Every implemented effect pulls in the pre-HUD hook, including the optional subtle DoF: it needs the
    // scene depth pass and the smoothed focus state, which only exist while the hook is registered.
    return cfg.gtao || cfg.bloom || cfg.tonemap || cfg.godrays || cfg.contact_shadows || cfg.dof ||
           cfg.debug_mode;
}

// Keep the established guest adapter identity stable. Startup compares it with
// sD3DDevice before deciding whether to tear down workers and invoke the launcher.
const char *fnv_display_adapter_description(void) { return "NVIDIA GeForce GTX 580"; }
