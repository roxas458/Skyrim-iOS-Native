#pragma once
// Scene camera and temporal config shared with libmtld3d (windows/core/src/temporal.rs).
// The structs mirror the Rust #[repr(C)] layouts exactly: keep field order and types in sync.
#include <stdint.h>

// Mtld3dTemporalConfig: 40 bytes.
typedef struct Mtld3dTemporalConfig {
    uint32_t enabled;
    uint32_t scale_percent;
    uint32_t reactive_enabled;
    uint32_t reactive_radius;
    float reactive_value;
    float mip_bias_offset;
    float cas_sharpness;
    float mv_sign;
    float jitter_sign_x;
    float jitter_sign_y;
} Mtld3dTemporalConfig;

// Mtld3dSceneCamera: 160 bytes.
typedef struct Mtld3dSceneCamera {
    float view_proj[16];   // world to clip, row-major, D3D depth range (valid when has_vp)
    double pos[3];         // camera world position (valid when has_cam)
    float cam[15];         // dir (0..3), up (3..6), right (6..9), frustum l,r,t,b,n,f (9..15)
    uint32_t has_vp;
    uint32_t has_cam;
    uint32_t scene_w;
    uint32_t scene_h;
} Mtld3dSceneCamera;

// Returns non-zero when the provider filled `out`.
typedef int32_t (*Mtld3dCameraProviderFn)(Mtld3dSceneCamera *out);

// Fill `out` with the current scene camera. Zeroes `out` first; returns 1 when has_vp or
// has_cam is set, 0 otherwise (no camera, orthographic, or a game without a camera source yet).
int macbeth_scene_camera_query(Mtld3dSceneCamera *out);

// Returns 1 when this game build has a native NiCamera hook (FNV today; FO3/Oblivion/Skyrim later).
int macbeth_scene_camera_supported(void);

// Record the render size the scene is drawn at (reported back in scene_w / scene_h).
void macbeth_scene_camera_set_scene_size(uint32_t w, uint32_t h);

// Called on the guest render thread on a depth-only Clear (D3DCLEAR_ZBUFFER without TARGET) so the
// world camera is preserved before the 1st-person weapon pass replaces NiCamera.
void macbeth_scene_camera_note_clear(uint32_t clear_flags);

// Called on the guest render thread right before Present: pushes the frame's world camera snapshot
// into a lock-protected FIFO for the Metal presenter thread (Apple Frame Gen MetalFX Camera mode).
void macbeth_scene_camera_capture_present(void);

// Called on the Metal presenter thread inside phase 0: pops the matching camera snapshot for the
// frame being presented. Returns 1 when `out->has_cam` is populated, 0 otherwise.
int macbeth_scene_camera_consume_present(Mtld3dSceneCamera *out);

// ---- Sun direction (SceneFX god rays + screen-space contact shadows) ---------------------------
// World-space direction towards the sun, resolved via RTTI (Sky :: Sun :: NiDirectionalLight and
// Sun's billboard/root node, with TES :: Sky fallback for builds where Sky is owned by TES) across
// all four Bethesda titles (Fallout: New Vegas, Fallout 3, Oblivion, and Skyrim LE).
//
// `dir` comes from Sun::NiDirectionalLight (the engine's world lighting/shadow vector, used by
// Screen-Space Contact Shadows so shadows match the engine's N*L shading). `vis_dir` comes from
// the visible sun disc node's local translate (Sun::m_spRoot / m_spSunGlareNode) so God Rays align
// with the rendered sun disc in the sky — critical on FNV/FO3 where Bethesda's Sun::Update omits
// the Y negation on NiDirectionalLight and clamps light Z to fSunZExtreme, offsetting the light
// vector from the visible sun by 30-50 degrees. Unknown builds leave valid = 0 so SceneFX fails
// closed instead of projecting false rays onto random bright clouds.
typedef struct MacBethSunState {
    float dir[3];              // normalized world-space lighting direction TOWARDS the sun (+Z is up)
    float vis_dir[3];          // normalized world-space direction TOWARDS the visible sun disc (+Z is up)
    uint32_t valid;            // 1 if sun direction was read from engine
    uint32_t above_horizon;    // 1 if dir[2] > 0.02f
    uint32_t vis_above_horizon;// 1 if visible sun disc is above horizon and not culled
} MacBethSunState;

// Called on the guest render thread right before Present, only while a SceneFX effect that consumes
// the sun direction (god rays / contact shadows) is enabled. Cheap and bounded: resolves the
// Sky/Sun/NiDirectionalLight RTTI chain once per session and reads it in O(1) thereafter.
void macbeth_scene_sun_capture_present(void);

// Thread-safe snapshot of the last captured sun state. Returns 1 when `out->valid` is set, 0 when
// there is no engine sun (out is zeroed in that case).
int macbeth_scene_sun_get(MacBethSunState *out);
