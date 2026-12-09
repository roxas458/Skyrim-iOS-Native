// Scene camera provider for libmtld3d's temporal upscaler (MetalFX Temporal) and
// Apple Frame Gen (MetalFX Camera mode).
//
// Supported games (all 4 Bethesda Gamebryo / Creation Engine 32-bit titles):
//   - Fallout: New Vegas (1.4.0.525):  *(NiCamera**)0x011f9684
//   - Fallout 3 (1.7.0.4 & 1.7.0.3):   (*(BSSceneGraph**)sg_slot)->camera (+0xAC),
//                                      fast-path 0x01318E64 on 1.7.0.4 + RTTI .data discovery
//   - Oblivion (1.2.0416):             (*(SceneGraph**)0x00B333CC)->camera (+0xDC) + RTTI fallback
//   - Skyrim LE (1.9.32.0.8):          (*(PlayerCamera**)0x012E7288)->cameraNode (+0x1C)->children[i]
//                                      matching NiCamera RTTI vtable + RTTI fallback
//
// In all four engines NiCamera inherits NiAVObject (world transform rotate 3x3 + translate 3f),
// followed by worldToCam 4x4 (row-major, D3D depth range) and NiFrustum (l, r, t, b, n, f, ortho).
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__APPLE__)
#include <mach/mach.h>
#include <TargetConditionals.h>
#if !(TARGET_OS_IOS && !TARGET_OS_MACCATALYST)
#include <mach/mach_vm.h>
#endif
#endif
#include "com.h"
#include "scene_camera.h"

static uint32_t g_scene_w;
static uint32_t g_scene_h;

void macbeth_scene_camera_set_scene_size(uint32_t w, uint32_t h) {
    __atomic_store_n(&g_scene_w, w, __ATOMIC_RELAXED);
    __atomic_store_n(&g_scene_h, h, __ATOMIC_RELAXED);
}

// Per-frame camera FIFO handing world-camera snapshots from the guest render thread (Present)
// to the Metal presenter thread (FNVPostProcess / FNVAppleFG) without racing frame N+1.
#define CAM_PRESENT_RING 8
static pthread_mutex_t g_cam_q_mu = PTHREAD_MUTEX_INITIALIZER;
static Mtld3dSceneCamera g_cam_q[CAM_PRESENT_RING];
static int g_cam_q_valid[CAM_PRESENT_RING];
static int g_cam_q_head, g_cam_q_tail, g_cam_q_count;
static Mtld3dSceneCamera g_world_cam_snap;
static int g_have_world_cam_snap;

void macbeth_scene_camera_note_clear(uint32_t clear_flags) {
    // D3DCLEAR_ZBUFFER (2) without D3DCLEAR_TARGET (1): first-person depth clear over the world.
    if ((clear_flags & 2u) == 0u || (clear_flags & 1u) != 0u) return;
    if (g_have_world_cam_snap) return;
    Mtld3dSceneCamera snap;
    if (macbeth_scene_camera_query(&snap) && snap.has_cam) {
        g_world_cam_snap = snap;
        g_have_world_cam_snap = 1;
    }
}

void macbeth_scene_camera_capture_present(void) {
    Mtld3dSceneCamera snap;
    int valid = 0;
    if (g_have_world_cam_snap) {
        snap = g_world_cam_snap;
        valid = snap.has_cam ? 1 : 0;
        g_have_world_cam_snap = 0;
    } else {
        valid = (macbeth_scene_camera_query(&snap) && snap.has_cam) ? 1 : 0;
    }
    pthread_mutex_lock(&g_cam_q_mu);
    if (g_cam_q_count == CAM_PRESENT_RING) {
        g_cam_q_head = (g_cam_q_head + 1) % CAM_PRESENT_RING;
        g_cam_q_count--;
    }
    g_cam_q[g_cam_q_tail] = snap;
    g_cam_q_valid[g_cam_q_tail] = valid;
    g_cam_q_tail = (g_cam_q_tail + 1) % CAM_PRESENT_RING;
    g_cam_q_count++;
    pthread_mutex_unlock(&g_cam_q_mu);
}

int macbeth_scene_camera_consume_present(Mtld3dSceneCamera *out) {
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    int valid = 0;
    pthread_mutex_lock(&g_cam_q_mu);
    // If occluded presents were skipped, drop stale entries so camera stays locked to the latest pair.
    while (g_cam_q_count > 2) {
        g_cam_q_head = (g_cam_q_head + 1) % CAM_PRESENT_RING;
        g_cam_q_count--;
    }
    if (g_cam_q_count > 0) {
        *out = g_cam_q[g_cam_q_head];
        valid = g_cam_q_valid[g_cam_q_head];
        g_cam_q_head = (g_cam_q_head + 1) % CAM_PRESENT_RING;
        g_cam_q_count--;
    }
    pthread_mutex_unlock(&g_cam_q_mu);
    return valid && out->has_cam;
}

// ---- Sun direction ------------------------------------------------------------------------------
// Written from the guest render thread in macbeth_scene_sun_capture_present(), read from the Metal
// presenter thread by macbeth_scene_sun_get(). Small enough that a plain mutex beats a lock-free
// protocol: the capture runs at most once per Present and only while a sun-consuming effect is on.
static pthread_mutex_t g_sun_mu = PTHREAD_MUTEX_INITIALIZER;
static MacBethSunState g_sun_state;

int macbeth_scene_sun_get(MacBethSunState *out) {
    if (!out) return 0;
    pthread_mutex_lock(&g_sun_mu);
    *out = g_sun_state;
    pthread_mutex_unlock(&g_sun_mu);
    if (!out->valid) {
        memset(out, 0, sizeof *out);
        return 0;
    }
    return 1;
}

static void engine_sun_capture(void);

void macbeth_scene_sun_capture_present(void) {
    engine_sun_capture();
}

int macbeth_scene_camera_supported(void) { return 1; }

// Guest pointers outside this range are not objects (null, or the top of the 4 GiB space).
static int guest_ptr_ok(uint32_t a) { return a >= 0x10000u && a < 0xFFF00000u; }

static uint16_t guest_u16(uint32_t a) {
    uint16_t v;
    memcpy(&v, MEM + a, sizeof v);
    return v;
}

// Fault-safe guest memory probe for speculative RTTI / .data singleton discovery.
// MacBeth maps uncommitted pages inside the 4 GiB guest space as PROT_NONE, so
// dereferencing an unverified candidate pointer would SIGSEGV.
static int safe_guest_read(uint32_t addr, void *dst, size_t len) {
    if (!MEM || !dst || len == 0 || (uint64_t)addr + (uint64_t)len > 0x100000000ull) return 0;
#if defined(__APPLE__) && TARGET_OS_IOS && !TARGET_OS_MACCATALYST
    // vm_read_overwrite is available through the iPhone SDK. On arm64 the
    // pointer-sized vm_address_t can address the full mapped guest arena.
    vm_size_t out_sz = 0;
    kern_return_t kr = vm_read_overwrite(mach_task_self(),
        (vm_address_t)(uintptr_t)(MEM + addr), (vm_size_t)len,
        (vm_address_t)(uintptr_t)dst, &out_sz);
    return kr == KERN_SUCCESS && out_sz == (vm_size_t)len;
#elif defined(__APPLE__)
    mach_vm_size_t out_sz = 0;
    kern_return_t kr = mach_vm_read_overwrite(
        mach_task_self(),
        (mach_vm_address_t)(uintptr_t)(MEM + addr),
        (mach_vm_size_t)len,
        (mach_vm_address_t)(uintptr_t)dst,
        &out_sz);
    return kr == KERN_SUCCESS && out_sz == (mach_vm_size_t)len;
#else
    memcpy(dst, MEM + addr, len);
    return 1;
#endif
}

static int safe_guest_u32(uint32_t addr, uint32_t *out) {
    return safe_guest_read(addr, out, sizeof *out);
}

#if defined(FNV_GAME_SKYRIM)
static int safe_guest_u16(uint32_t addr, uint16_t *out) {
    return safe_guest_read(addr, out, sizeof *out);
}
#endif

// ---- Shared MSVC 32-bit PE / RTTI vtable discovery (all 4 games) -------------------------------

#define GAME_IMAGE_BASE 0x00400000u
#define MAX_DATA_SCAN_ATTEMPTS 6u

typedef struct {
    uint32_t text_va, text_sz;
    uint32_t rdata_va, rdata_sz;
    uint32_t data_va, data_sz;
    int valid;
} GamePESections;

static int parse_pe_sections(uint32_t ib, GamePESections *s) {
    memset(s, 0, sizeof *s);
    uint8_t mz[2] = {0, 0};
    if (!MEM || !safe_guest_read(ib, mz, sizeof mz) || mz[0] != 'M' || mz[1] != 'Z') return 0;
    uint32_t pe_off = 0;
    if (!safe_guest_u32(ib + 0x3cu, &pe_off) || pe_off < 0x40u || pe_off > 0x4000u) return 0;
    uint32_t pe = ib + pe_off;
    uint8_t pe_sig[4] = {0};
    if (!safe_guest_read(pe, pe_sig, sizeof pe_sig) ||
        pe_sig[0] != 'P' || pe_sig[1] != 'E' || pe_sig[2] != 0 || pe_sig[3] != 0) return 0;
    uint16_t nsec = guest_u16(pe + 6u);
    uint16_t opt_sz = guest_u16(pe + 20u);
    if (nsec == 0 || nsec > 32) return 0;
    uint32_t sec = pe + 24u + (uint32_t)opt_sz;
    for (uint16_t i = 0; i < nsec; i++, sec += 40u) {
        char name[9];
        if (!safe_guest_read(sec, name, 8)) break;
        name[8] = 0;
        uint32_t vsz = G32(sec + 8u);
        uint32_t va = ib + G32(sec + 12u);
        if (vsz == 0 || vsz > 0x08000000u || va < ib || va > 0x20000000u) continue;
        if (strcmp(name, ".text") == 0) { s->text_va = va; s->text_sz = vsz; }
        else if (strcmp(name, ".rdata") == 0) { s->rdata_va = va; s->rdata_sz = vsz; }
        else if (strcmp(name, ".data") == 0) { s->data_va = va; s->data_sz = vsz; }
    }
    s->valid = (s->text_sz > 0 && s->rdata_sz > 0 && s->data_sz > 0);
    return s->valid;
}

static uint32_t find_rtti_vtable(const GamePESections *s, const char *rtti_name) {
    size_t nlen = strlen(rtti_name);
    if (!s->valid || nlen == 0 || nlen > 64) return 0;
    // TypeDescriptor lives in .data: { void *pVFTable (+0), void *spare (+4), char name[] (+8) }.
    const uint8_t *dbase = MEM + s->data_va;
    uint32_t td_va = 0;
    for (uint32_t off = 8u; off + nlen < s->data_sz; off++) {
        if (dbase[off] == (uint8_t)rtti_name[0] && memcmp(dbase + off, rtti_name, nlen + 1) == 0) {
            td_va = s->data_va + off - 8u;
            break;
        }
    }
    if (!td_va) return 0;

    // Locate CompleteObjectLocator in .rdata with sig=0, offset=0, pTypeDescriptor=td_va (+12).
    for (uint32_t a = s->rdata_va + 12u; a + 4u <= s->rdata_va + s->rdata_sz; a += 4u) {
        if (G32(a) != td_va) continue;
        if (G32(a - 12u) != 0 || G32(a - 8u) != 0) continue;
        uint32_t col_va = a - 12u;
        // Locate vtable[-1] == col_va in .rdata with vtable[0] pointing inside .text.
        for (uint32_t b = s->rdata_va; b + 8u <= s->rdata_va + s->rdata_sz; b += 4u) {
            if (G32(b) != col_va) continue;
            uint32_t vt = b + 4u;
            uint32_t fn0 = G32(vt);
            if (fn0 >= s->text_va && fn0 < s->text_va + s->text_sz) {
                return vt;
            }
        }
    }
    return 0;
}

static GamePESections g_pe;
static int g_pe_inited;

static void ensure_pe_inited(void) {
    if (g_pe_inited) return;
    if (!MEM) return;
    g_pe_inited = 1;
    parse_pe_sections(GAME_IMAGE_BASE, &g_pe);
}

static float guest_f32(uint32_t a) {
    uint32_t bits = G32(a);
    float f;
    memcpy(&f, &bits, sizeof f);
    return f;
}

static uint8_t guest_u8(uint32_t a) { return MEM[a]; }

static int all_finite(const float *v, int n) {
    for (int i = 0; i < n; i++)
        if (!isfinite(v[i])) return 0;
    return 1;
}

// Per-game NiCamera struct field offsets (verified from NVSE / OpenNV / xOBSE / SKSE).
typedef struct {
    uint32_t rot_off;     // NiAVObject world rotate (3x3 float, col0=dir, col1=up, col2=right)
    uint32_t pos_off;     // NiAVObject world translate (3 floats)
    uint32_t vp_off;      // NiCamera m_aafWorldToCam (4x4 float, row-major)
    uint32_t frustum_off; // NiCamera m_frustum (l, r, t, b, n, f)
    uint32_t ortho_off;   // NiFrustum::m_bOrtho (frustum_off + 0x18)
} NiCameraLayout;

static void read_view_proj(uint32_t cam, const NiCameraLayout *lay, Mtld3dSceneCamera *out) {
    float m[16];
    for (int i = 0; i < 16; i++) m[i] = guest_f32(cam + lay->vp_off + 4u * (uint32_t)i);
    if (!all_finite(m, 16)) return;
    memcpy(out->view_proj, m, sizeof m);
    out->has_vp = 1;
}

static void read_camera_frame(uint32_t cam, const NiCameraLayout *lay, Mtld3dSceneCamera *out) {
    float basis[9], pos_f[3], frustum[6];
    for (uint32_t i = 0; i < 3; i++) {
        // Column i of the rotate: dir (offsets 0,3,6), up (1,4,7), right (2,5,8).
        for (uint32_t row = 0; row < 3; row++)
            basis[3 * i + row] = guest_f32(cam + lay->rot_off + 4u * (3u * row + i));
        pos_f[i] = guest_f32(cam + lay->pos_off + 4u * i);
    }
    for (uint32_t i = 0; i < 6; i++) frustum[i] = guest_f32(cam + lay->frustum_off + 4u * i);

    if (!all_finite(basis, 9) || !all_finite(pos_f, 3) || !all_finite(frustum, 6)) return;
    if (!(frustum[4] > 0.0f && frustum[5] > frustum[4])) return;   // near > 0, far > near
    if (!(frustum[1] > frustum[0] && frustum[2] > frustum[3])) return; // r > l, t > b
    float d2 = basis[0] * basis[0] + basis[1] * basis[1] + basis[2] * basis[2];
    if (!(d2 > 0.5f && d2 < 2.0f)) return; // reject zeroed / corrupt rotation matrices

    memcpy(out->cam, basis, sizeof basis);
    memcpy(out->cam + 9, frustum, sizeof frustum);
    for (int i = 0; i < 3; i++) out->pos[i] = (double)pos_f[i];
    out->has_cam = 1;
}

#if !defined(FNV_GAME_FALLOUT3) && !defined(FNV_GAME_OBLIVION) && !defined(FNV_GAME_SKYRIM)

// ---- Fallout: New Vegas (1.4.0.525) -------------------------------------------------------------

#define FNV_SCENE_CAMERA_PTR 0x011f9684u

static const NiCameraLayout kCamLayout = { 0x68u, 0x8cu, 0x9cu, 0xdcu, 0xf4u };

static uint32_t resolve_scene_camera(void) {
    uint32_t cam = G32(FNV_SCENE_CAMERA_PTR);
    if (!guest_ptr_ok(cam) || cam > 0xFFF00000u - 0x200u) return 0;
    return cam;
}

#else

// ---- MSVC 32-bit RTTI camera owner discovery for Fallout 3, Oblivion, and Skyrim LE ------------

static int g_rtti_inited;
static uint32_t g_owner_vt;
static uint32_t g_owner_vt_alt;
static uint32_t g_nicam_vt;
static uint32_t g_singleton_slot;
static uint32_t g_scan_cooldown;
static uint32_t g_scan_attempts;

#if defined(FNV_GAME_FALLOUT3)

// ---- Fallout 3 (1.7.0.4 Steam & 1.7.0.3 GOG/Steam) ---------------------------------------------
// NiCamera layout matches FNV: rotate +0x68, pos +0x8C, worldToCam +0x9C, frustum +0xDC, ortho +0xF4.
// BSSceneGraph::spCamera is at +0xAC; singleton VA is 0x01318E64 on 1.7.0.4 (auto-discovered on 1.7.0.3).
static const NiCameraLayout kCamLayout = { 0x68u, 0x8cu, 0x9cu, 0xdcu, 0xf4u };
#define OWNER_RTTI_NAME ".?AVBSSceneGraph@@"
#define OWNER_RTTI_NAME_ALT ".?AVSceneGraph@@"
#define KNOWN_SINGLETON_VA 0x01318E64u
#define SCENE_GRAPH_CAM_OFF 0xACu

static int owner_vt_matches(uint32_t vt) {
    if (!g_owner_vt && !g_owner_vt_alt) return 1;
    return (g_owner_vt && vt == g_owner_vt) || (g_owner_vt_alt && vt == g_owner_vt_alt);
}

static uint32_t extract_cam_from_owner(uint32_t sg) {
    if (!guest_ptr_ok(sg) || (sg & 3u) != 0u || sg > 0xFFF00000u - 0x200u) return 0;
    uint32_t vt = 0, cam = 0, cam_vt = 0;
    if (!safe_guest_u32(sg, &vt)) return 0;
    if (!owner_vt_matches(vt)) return 0;
    if (!safe_guest_u32(sg + SCENE_GRAPH_CAM_OFF, &cam)) return 0;
    if (!guest_ptr_ok(cam) || (cam & 3u) != 0u || cam > 0xFFF00000u - 0x200u) return 0;
    if (!safe_guest_u32(cam, &cam_vt)) return 0;
    if (g_nicam_vt && cam_vt != g_nicam_vt) return 0;
    return cam;
}

#elif defined(FNV_GAME_OBLIVION)

// ---- Oblivion (1.2.0416, xOBSE) ----------------------------------------------------------------
// NiAVObject: worldRotate +0x64, worldTranslate +0x88; NiCamera: worldToCam +0xAC, frustum +0xEC, ortho +0x104.
// SceneGraph **g_worldSceneGraph = 0x00B333CC; SceneGraph::camera = +0xDC.
static const NiCameraLayout kCamLayout = { 0x64u, 0x88u, 0xACu, 0xECu, 0x104u };
#define OWNER_RTTI_NAME ".?AVSceneGraph@@"
#define KNOWN_SINGLETON_VA 0x00B333CCu
#define SCENE_GRAPH_CAM_OFF 0xDCu

static uint32_t extract_cam_from_owner(uint32_t sg) {
    if (!guest_ptr_ok(sg) || (sg & 3u) != 0u || sg > 0xFFF00000u - 0x200u) return 0;
    uint32_t vt = 0, cam = 0, cam_vt = 0;
    if (!safe_guest_u32(sg, &vt)) return 0;
    if (g_owner_vt && vt != g_owner_vt) return 0;
    if (!safe_guest_u32(sg + SCENE_GRAPH_CAM_OFF, &cam)) return 0;
    if (!guest_ptr_ok(cam) || (cam & 3u) != 0u || cam > 0xFFF00000u - 0x200u) return 0;
    if (!safe_guest_u32(cam, &cam_vt)) return 0;
    if (g_nicam_vt && cam_vt != g_nicam_vt) return 0;
    return cam;
}

#elif defined(FNV_GAME_SKYRIM)

// ---- Skyrim LE (1.9.32.0.8, SKSE) --------------------------------------------------------------
// NiAVObject: m_worldTransform.rot +0x54, .pos +0x78; NiCamera: worldToCam +0xA8, frustum +0xE8, ortho +0x100.
// PlayerCamera **singleton = 0x012E7288; TESCamera::cameraNode = +0x1C;
// NiNode::m_children (NiTArray) at +0xA8: m_data at +0xAC, m_emptyRunStart (u16) at +0xB2.
static const NiCameraLayout kCamLayout = { 0x54u, 0x78u, 0xA8u, 0xE8u, 0x100u };
#define OWNER_RTTI_NAME ".?AVPlayerCamera@@"
#define KNOWN_SINGLETON_VA 0x012E7288u

static uint32_t extract_cam_from_owner(uint32_t pc) {
    if (!guest_ptr_ok(pc) || (pc & 3u) != 0u || pc > 0xFFF00000u - 0x200u) return 0;
    uint32_t vt = 0, node = 0, arr_data = 0;
    uint16_t count = 0;
    if (!safe_guest_u32(pc, &vt)) return 0;
    if (g_owner_vt && vt != g_owner_vt) return 0;
    if (!safe_guest_u32(pc + 0x1Cu, &node)) return 0;
    if (!guest_ptr_ok(node) || (node & 3u) != 0u || node > 0xFFF00000u - 0x200u) return 0;
    if (!safe_guest_u32(node + 0xACu, &arr_data) || !safe_guest_u16(node + 0xB2u, &count)) return 0;
    if (!guest_ptr_ok(arr_data) || (arr_data & 3u) != 0u || count == 0) return 0;
    if (count > 16u) count = 16u;
    for (uint16_t i = 0; i < count; i++) {
        uint32_t child = 0, child_vt = 0;
        if (!safe_guest_u32(arr_data + 4u * (uint32_t)i, &child)) continue;
        if (!guest_ptr_ok(child) || (child & 3u) != 0u || child > 0xFFF00000u - 0x200u) continue;
        if (!safe_guest_u32(child, &child_vt)) continue;
        if (!g_nicam_vt || child_vt == g_nicam_vt) return child;
    }
    return 0;
}

#endif

static void ensure_rtti_inited(void) {
    if (g_rtti_inited) return;
    ensure_pe_inited();
    g_rtti_inited = 1;
    if (g_pe.valid) {
        g_owner_vt = find_rtti_vtable(&g_pe, OWNER_RTTI_NAME);
#ifdef OWNER_RTTI_NAME_ALT
        g_owner_vt_alt = find_rtti_vtable(&g_pe, OWNER_RTTI_NAME_ALT);
#endif
        g_nicam_vt = find_rtti_vtable(&g_pe, ".?AVNiCamera@@");
        if (g_owner_vt || g_owner_vt_alt || g_nicam_vt) {
            fprintf(stderr, "[scene-camera] RTTI discovered: owner_vt=%#x alt_vt=%#x nicam_vt=%#x\n",
                    g_owner_vt, g_owner_vt_alt, g_nicam_vt);
        }
    }
}

static uint32_t resolve_scene_camera(void) {
    ensure_rtti_inited();
    // 1. Cached or known-build fast path.
    if (g_singleton_slot) {
        uint32_t cam = extract_cam_from_owner(G32(g_singleton_slot));
        if (cam) return cam;
    }
    if (!g_singleton_slot) {
        uint32_t known_val = 0;
        uint32_t cam = safe_guest_u32(KNOWN_SINGLETON_VA, &known_val)
            ? extract_cam_from_owner(known_val)
            : 0;
        if (cam) {
            g_singleton_slot = KNOWN_SINGLETON_VA;
            fprintf(stderr, "[scene-camera] bound singleton at %#x (cam=%#x)\n",
                    g_singleton_slot, cam);
            return cam;
        }
    }
    // 2. Build-independent .data singleton discovery (e.g. Fallout 3 1.7.0.3 GOG/Steam or localized builds).
    // Bounded with exponential backoff so a mismatched build never stalls Present() indefinitely.
    if (!g_singleton_slot && g_pe.valid && (g_owner_vt || g_owner_vt_alt) && g_nicam_vt &&
        g_scan_attempts < MAX_DATA_SCAN_ATTEMPTS) {
        if (g_scan_cooldown > 0) {
            g_scan_cooldown--;
            return 0;
        }
        g_scan_cooldown = 60u << g_scan_attempts;
        g_scan_attempts++;
        uint32_t end = g_pe.data_va + g_pe.data_sz;
        uint32_t text_end = g_pe.text_va + g_pe.text_sz;
        uint32_t rdata_end = g_pe.rdata_va + g_pe.rdata_sz;
        for (uint32_t a = g_pe.data_va; a + 4u <= end; a += 4u) {
            uint32_t cand = G32(a);
            // Heap-allocated scene graph / camera owners never live in .text or .rdata.
            if (!guest_ptr_ok(cand) || (cand & 3u) != 0u) continue;
            if ((cand >= g_pe.text_va && cand < text_end) ||
                (cand >= g_pe.rdata_va && cand < rdata_end)) continue;
            uint32_t cam = extract_cam_from_owner(cand);
            if (cam) {
                g_singleton_slot = a;
                fprintf(stderr, "[scene-camera] discovered singleton in .data at %#x (cam=%#x)\n",
                        g_singleton_slot, cam);
                return cam;
            }
        }
        if (g_scan_attempts >= MAX_DATA_SCAN_ATTEMPTS) {
            fprintf(stderr, "[scene-camera] singleton not found after %u scans; disabling .data scan\n",
                    g_scan_attempts);
        }
    }
    return 0;
}

#endif // camera owner discovery

// ---- Cross-game sun direction (Sky :: Sun :: NiDirectionalLight, with TES :: Sky fallback) -----
// All four Bethesda Gamebryo / Creation Engine titles keep a single Sky* (".?AVSky@@") whose Sun
// child (".?AVSun@@") holds a NiDirectionalLight* (".?AVNiDirectionalLight@@") pointing downwards
// along the sunlight vector. Every link in the chain is RTTI-verified and read through
// safe_guest_read(), so an unknown or localized build fails closed (valid = 0) instead of faulting.
//
// NiDirectionalLight::UpdateWorldData copies column 0 of NiAVObject::m_worldTransform.rot into
// m_kWorldDir on every game (verified in TESV.exe @ 0xac7d90 and FalloutNV.exe @ 0xa75cb0).
// Sun::Update writes the visible sun disc's 3D sky-dome vector into NiAVObject::m_local.m_Translate
// (always kCamLayout.pos_off - 0x34) on Sun + 0x04 (SkyObject::m_spRoot) and Sun + 0x0C
// (m_spSunGlareNode), verified in FalloutNV.exe @ 0x642253..0x642280 and TESV.exe @ 0x597588..0x5975b5.
#if defined(FNV_GAME_SKYRIM)
// Skyrim LE 1.9.32.0.8: Sky** = 0x01B1160C, Sky::sun = +0x48, Sun::light = +0x1C, m_kWorldDir = +0xD4,
// rot = +0x54, m_local.pos = +0x44, m_flags = +0x98 (u32, bit 0 = AppCulled).
#define KNOWN_SKY_SINGLETON_VA 0x01B1160Cu
#define KNOWN_SKY_SUN_OFF 0x48u
#define KNOWN_SUN_LIGHT_OFF 0x1Cu
#define SUN_LIGHT_WORLD_DIR_OFF 0xD4u
#define SUN_LIGHT_ROT_OFF 0x54u
#define SUN_NODE_LOCAL_POS_OFF 0x44u
#define SUN_NODE_FLAGS_OFF 0x98u
#define SUN_NODE_FLAGS_U16 0
#elif defined(FNV_GAME_FALLOUT3)
// Fallout 3 (1.7.0.3 / 1.7.0.4): Sky** discovered in .data (or via TES*), Sun::light = +0x1C,
// m_kWorldDir = +0xF0, rot = +0x68, m_local.pos = +0x58, m_flags = +0x30 (u32, bit 0 = AppCulled).
#define KNOWN_SKY_SINGLETON_VA 0u
#define KNOWN_SKY_SUN_OFF 0u
#define KNOWN_SUN_LIGHT_OFF 0x1Cu
#define SUN_LIGHT_WORLD_DIR_OFF 0xF0u
#define SUN_LIGHT_ROT_OFF 0x68u
#define SUN_NODE_LOCAL_POS_OFF 0x58u
#define SUN_NODE_FLAGS_OFF 0x30u
#define SUN_NODE_FLAGS_U16 0
#elif defined(FNV_GAME_OBLIVION)
// Oblivion 1.2.0416: Sky* discovered in .data or inside TES*, rot = +0x64 (column 0 = world light dir),
// m_local.pos = +0x54, m_uFlags = +0x18 (u16, bit 0 = AppCulled).
#define KNOWN_SKY_SINGLETON_VA 0u
#define KNOWN_SKY_SUN_OFF 0u
#define KNOWN_SUN_LIGHT_OFF 0u
#define SUN_LIGHT_WORLD_DIR_OFF 0u
#define SUN_LIGHT_ROT_OFF 0x64u
#define SUN_NODE_LOCAL_POS_OFF 0x54u
#define SUN_NODE_FLAGS_OFF 0x18u
#define SUN_NODE_FLAGS_U16 1
#else
// Fallout: New Vegas 1.4.0.525: Sky** = 0x011CCB78 (@ 0x46dd86), Sky::sun = +0x28, Sun::light = +0x1C
// (@ 0x64167e), NiDirectionalLight::m_kWorldDir = +0xF0 (@ 0xa75c41), m_worldTransform.rot = +0x68
// (@ 0xa75cbd), NiAVObject::m_local.pos = +0x58 (@ 0x44046d), m_flags = +0x30 (@ 0x43b382).
#define KNOWN_SKY_SINGLETON_VA 0x011CCB78u
#define KNOWN_SKY_SUN_OFF 0x28u
#define KNOWN_SUN_LIGHT_OFF 0x1Cu
#define SUN_LIGHT_WORLD_DIR_OFF 0xF0u
#define SUN_LIGHT_ROT_OFF 0x68u
#define SUN_NODE_LOCAL_POS_OFF 0x58u
#define SUN_NODE_FLAGS_OFF 0x30u
#define SUN_NODE_FLAGS_U16 0
#endif
#define SKY_SUN_SCAN_END 0x180u   // Sky -> Sun* lives inside this window
#define SUN_LIGHT_SCAN_END 0x80u  // Sun -> NiDirectionalLight* lives inside this window
#define TES_SKY_SCAN_END 0x100u   // TES -> Sky* lives inside this window (Oblivion / fallback)

static uint32_t g_sky_vt, g_sun_vt, g_dirlight_vt, g_tes_vt, g_ninode_vt, g_billboard_vt;
static uint32_t g_sky_singleton_slot; // .data slot holding Sky* directly (0 = not found)
static uint32_t g_tes_singleton_slot; // .data slot holding TES* when Sky* lives inside TES
static uint32_t g_tes_sky_off;        // TES -> Sky* field offset
static uint32_t g_sky_sun_off;        // Sky -> Sun* field offset (0 = not found yet)
static uint32_t g_sun_light_off;      // Sun -> NiDirectionalLight* field offset (0 = not found yet)
static uint32_t g_sun_scan_cooldown, g_sun_scan_attempts;
static int g_sun_rtti_inited, g_sun_logged, g_sun_debug = -1;

// Candidate object pointer: inside the guest space, 4-byte aligned, and outside the image sections.
// Sky / Sun / NiDirectionalLight / TES are always heap allocations, so an image address is a false hit.
static int sun_object_ok(uint32_t a) {
    if (!guest_ptr_ok(a) || (a & 3u) != 0u || a > 0xFFF00000u - 0x200u) return 0;
    if (g_pe.text_sz && a >= g_pe.text_va && a < g_pe.text_va + g_pe.text_sz) return 0;
    if (g_pe.rdata_sz && a >= g_pe.rdata_va && a < g_pe.rdata_va + g_pe.rdata_sz) return 0;
    if (g_pe.data_sz && a >= g_pe.data_va && a < g_pe.data_va + g_pe.data_sz) return 0;
    return 1;
}

// Reads NiDirectionalLight::m_kWorldDir (when known), falling back to m_worldTransform.rot column 0,
// and converts it into the direction TOWARDS the sun: the directional light points the way sunlight
// travels (downwards), so -worldDir points back up towards the sun (+Z up).
static int sun_dir_from_light(uint32_t light, MacBethSunState *st) {
#if SUN_LIGHT_WORLD_DIR_OFF != 0u
    float wd[3];
    if (safe_guest_read(light + SUN_LIGHT_WORLD_DIR_OFF, wd, sizeof wd) && all_finite(wd, 3)) {
        float len2 = wd[0] * wd[0] + wd[1] * wd[1] + wd[2] * wd[2];
        if (len2 > 0.85f && len2 < 1.15f) {
            float inv = 1.0f / sqrtf(len2);
            st->dir[0] = -wd[0] * inv;
            st->dir[1] = -wd[1] * inv;
            st->dir[2] = -wd[2] * inv;
            st->above_horizon = st->dir[2] > 0.02f ? 1u : 0u;
            st->valid = 1;
            return 1;
        }
    }
#endif
    float rot[9];
    if (!safe_guest_read(light + SUN_LIGHT_ROT_OFF, rot, sizeof rot)) return 0;
    if (!all_finite(rot, 9)) return 0;
    float x = rot[0], y = rot[3], z = rot[6];
    float len2 = x * x + y * y + z * z;
    if (!(len2 > 0.85f && len2 < 1.15f)) return 0;
    float inv = 1.0f / sqrtf(len2);
    st->dir[0] = -x * inv;
    st->dir[1] = -y * inv;
    st->dir[2] = -z * inv;
    st->above_horizon = st->dir[2] > 0.02f ? 1u : 0u;
    st->valid = 1;
    return 1;
}

static uint32_t find_light_in_sun(uint32_t sun) {
    for (uint32_t off = 4u; off < SUN_LIGHT_SCAN_END; off += 4u) {
        uint32_t cand = 0, vt = 0;
        MacBethSunState probe;
        if (!safe_guest_u32(sun + off, &cand) || !sun_object_ok(cand)) continue;
        if (!safe_guest_u32(cand, &vt) || vt != g_dirlight_vt) continue;
        if (!sun_dir_from_light(cand, &probe)) continue; // reject before anything gets cached
        g_sun_light_off = off;
        return cand;
    }
    return 0;
}

static uint32_t find_sun_in_sky(uint32_t sky) {
    for (uint32_t off = 4u; off < SKY_SUN_SCAN_END; off += 4u) {
        uint32_t cand = 0, vt = 0;
        if (!safe_guest_u32(sky + off, &cand) || !sun_object_ok(cand)) continue;
        if (!safe_guest_u32(cand, &vt) || vt != g_sun_vt) continue;
        g_sun_light_off = 0;                              // offsets belong to a fresh Sun object
        if (!find_light_in_sun(cand)) continue;            // needs a readable light to be the sun
        g_sky_sun_off = off;
        return cand;
    }
    return 0;
}

static int sun_node_vt_ok(uint32_t vt) {
    return (g_ninode_vt && vt == g_ninode_vt) || (g_billboard_vt && vt == g_billboard_vt);
}

static int sun_node_is_culled(uint32_t node) {
#if SUN_NODE_FLAGS_U16
    uint16_t flags = 0;
    if (!safe_guest_read(node + SUN_NODE_FLAGS_OFF, &flags, sizeof flags)) return 0;
    return (flags & 1u) != 0u;
#else
    uint32_t flags = 0;
    if (!safe_guest_u32(node + SUN_NODE_FLAGS_OFF, &flags)) return 0;
    return (flags & 1u) != 0u;
#endif
}

// Reads the visible sun disc direction from Sun's billboard/root NiAVObject::m_local.m_Translate.
// Sun::Update places the sun disc at `pos` on Sun + 0x04 (SkyObject::m_spRoot) and Sun + 0x0C
// (m_spSunGlareNode); Sun + 0x08 (m_spSunBaseNode) is a child billboard whose AppCulled flag tracks
// hidden/underwater/night states without culling when the sun is merely behind a mountain or tree
// (unlike m_spSunGlareNode, which Skyrim culls on occlusion — exactly when god rays should peak).
static void sun_vis_dir_from_sun(uint32_t sun, MacBethSunState *st) {
    st->vis_dir[0] = st->dir[0];
    st->vis_dir[1] = st->dir[1];
    st->vis_dir[2] = st->dir[2];
    st->vis_above_horizon = st->above_horizon;
    if (!sun || (!g_ninode_vt && !g_billboard_vt)) return;

    static const uint32_t kNodeOffs[3] = { 0x04u, 0x0Cu, 0x08u };
    for (int i = 0; i < 3; i++) {
        uint32_t node = 0, vt = 0;
        if (!safe_guest_u32(sun + kNodeOffs[i], &node) || !sun_object_ok(node)) continue;
        if (!safe_guest_u32(node, &vt) || !sun_node_vt_ok(vt)) continue;
        float pos[3];
        if (!safe_guest_read(node + SUN_NODE_LOCAL_POS_OFF, pos, sizeof pos)) continue;
        if (!all_finite(pos, 3)) continue;
        float len2 = pos[0] * pos[0] + pos[1] * pos[1] + pos[2] * pos[2];
        // Gamebryo places the sun dome at radius ~400..20000; skip unpositioned (0,0,0) child nodes.
        if (!(len2 > 1.0f)) continue;
        float inv = 1.0f / sqrtf(len2);
        st->vis_dir[0] = pos[0] * inv;
        st->vis_dir[1] = pos[1] * inv;
        st->vis_dir[2] = pos[2] * inv;

        // Check AppCulled on m_spRoot (+0x04) and m_spSunBaseNode (+0x08) only — never on
        // m_spSunGlareNode (+0x0C), which is culled whenever geometry occludes the sun disc.
        int culled = 0;
        static const uint32_t kCullOffs[2] = { 0x04u, 0x08u };
        for (int c = 0; c < 2; c++) {
            uint32_t cn = 0, cvt = 0;
            if (safe_guest_u32(sun + kCullOffs[c], &cn) && sun_object_ok(cn) &&
                safe_guest_u32(cn, &cvt) && sun_node_vt_ok(cvt) && sun_node_is_culled(cn)) {
                culled = 1;
                break;
            }
        }
        st->vis_above_horizon = (!culled && st->vis_dir[2] > 0.02f) ? 1u : 0u;
        return;
    }
}

// Full Sky* -> Sun* -> NiDirectionalLight* walk, reusing the cached field offsets when they still
// verify. Offsets are dropped (and re-discovered) when the engine recreated either object.
static uint32_t resolve_sun_chain(uint32_t sky, uint32_t *out_sun) {
    if (out_sun) *out_sun = 0;
    uint32_t sun = 0, vt = 0;
    if (g_sky_sun_off) {
        if (!safe_guest_u32(sky + g_sky_sun_off, &sun) || !sun_object_ok(sun) ||
            !safe_guest_u32(sun, &vt) || vt != g_sun_vt) {
            g_sky_sun_off = g_sun_light_off = 0;
            sun = 0;
        }
    }
    if (!sun) {
        sun = find_sun_in_sky(sky);
        if (!sun) return 0;
    }
    uint32_t light = 0;
    if (g_sun_light_off) {
        MacBethSunState probe;
        if (!safe_guest_u32(sun + g_sun_light_off, &light) || !sun_object_ok(light) ||
            !safe_guest_u32(light, &vt) || vt != g_dirlight_vt || !sun_dir_from_light(light, &probe)) {
            g_sun_light_off = 0;
            light = 0;
        }
    }
    if (!light) light = find_light_in_sun(sun);
    if (light && out_sun) *out_sun = sun;
    return light;
}

static uint32_t find_sky_in_tes(uint32_t tes) {
    for (uint32_t off = 4u; off < TES_SKY_SCAN_END; off += 4u) {
        uint32_t cand = 0, vt = 0;
        if (!safe_guest_u32(tes + off, &cand) || !sun_object_ok(cand)) continue;
        if (!safe_guest_u32(cand, &vt) || vt != g_sky_vt) continue;
        if (!resolve_sun_chain(cand, NULL)) continue;
        g_tes_sky_off = off;
        return cand;
    }
    return 0;
}

// Bounded .data scan for the Sky* singleton (or TES* -> Sky* when Sky lives inside TES), with the
// same exponential backoff as the camera scan so an unrecognised build costs at most six scans.
static uint32_t discover_sky_light(uint32_t *out_sun) {
    if (out_sun) *out_sun = 0;
    if (!g_pe.valid || g_sun_scan_attempts >= MAX_DATA_SCAN_ATTEMPTS) return 0;
    if (g_sun_scan_cooldown > 0) {
        g_sun_scan_cooldown--;
        return 0;
    }
    g_sun_scan_cooldown = 60u << g_sun_scan_attempts;
    g_sun_scan_attempts++;
    uint32_t end = g_pe.data_va + g_pe.data_sz;
    uint32_t tes_slot = 0, tes_obj = 0;
    for (uint32_t a = g_pe.data_va; a + 4u <= end; a += 4u) {
        uint32_t cand = G32(a), vt = 0;
        if (!sun_object_ok(cand)) continue;
        if (!safe_guest_u32(cand, &vt)) continue;
        if (vt == g_sky_vt) {
            uint32_t light = resolve_sun_chain(cand, out_sun);
            if (light) {
                g_sky_singleton_slot = a;
                return light;
            }
        } else if (g_tes_vt && vt == g_tes_vt && !tes_slot) {
            tes_slot = a;
            tes_obj = cand;
        }
    }
    if (tes_slot && tes_obj) {
        uint32_t sky = find_sky_in_tes(tes_obj);
        if (sky) {
            uint32_t light = resolve_sun_chain(sky, out_sun);
            if (light) {
                g_tes_singleton_slot = tes_slot;
                return light;
            }
        }
    }
    if (g_sun_scan_attempts >= MAX_DATA_SCAN_ATTEMPTS) {
        fprintf(stderr, "[scene-camera] sun singleton not found after %u scans; disabling .data scan\n",
                g_sun_scan_attempts);
    }
    return 0;
}

static void ensure_sun_rtti_inited(void) {
    if (g_sun_rtti_inited || !MEM) return;
    g_sun_rtti_inited = 1;
    ensure_pe_inited();
    if (!g_pe.valid) return;
    g_sky_vt = find_rtti_vtable(&g_pe, ".?AVSky@@");
    g_sun_vt = find_rtti_vtable(&g_pe, ".?AVSun@@");
    g_dirlight_vt = find_rtti_vtable(&g_pe, ".?AVNiDirectionalLight@@");
    g_tes_vt = find_rtti_vtable(&g_pe, ".?AVTES@@");
    g_ninode_vt = find_rtti_vtable(&g_pe, ".?AVNiNode@@");
    g_billboard_vt = find_rtti_vtable(&g_pe, ".?AVNiBillboardNode@@");
    if (g_sky_vt && g_sun_vt && g_dirlight_vt) {
        fprintf(stderr, "[scene-camera] sun RTTI discovered: sky_vt=%#x sun_vt=%#x dirlight_vt=%#x "
                        "tes_vt=%#x ninode_vt=%#x billboard_vt=%#x\n",
                g_sky_vt, g_sun_vt, g_dirlight_vt, g_tes_vt, g_ninode_vt, g_billboard_vt);
    }
}

static uint32_t resolve_sun_light(uint32_t *out_sun) {
    if (out_sun) *out_sun = 0;
    if (!MEM) return 0;
    ensure_sun_rtti_inited();
    if (!g_sky_vt || !g_sun_vt || !g_dirlight_vt) return 0;

    // 1. Cached direct Sky* slot or cached TES* -> Sky* slot.
    if (g_sky_singleton_slot) {
        uint32_t sky = 0, vt = 0, light = 0;
        if (safe_guest_u32(g_sky_singleton_slot, &sky) && sun_object_ok(sky) &&
            safe_guest_u32(sky, &vt) && vt == g_sky_vt) {
            light = resolve_sun_chain(sky, out_sun);
        }
        if (light) return light;
    }
    if (g_tes_singleton_slot && g_tes_sky_off) {
        uint32_t tes = 0, sky = 0, vt = 0, light = 0;
        if (safe_guest_u32(g_tes_singleton_slot, &tes) && sun_object_ok(tes) &&
            safe_guest_u32(tes + g_tes_sky_off, &sky) && sun_object_ok(sky) &&
            safe_guest_u32(sky, &vt) && vt == g_sky_vt) {
            light = resolve_sun_chain(sky, out_sun);
        }
        if (light) return light;
    }
    // 2. Known-build fast path (Skyrim 1.9.32.0.8, FNV 1.4.0.525).
    if (!g_sky_singleton_slot && !g_tes_singleton_slot) {
#if KNOWN_SKY_SINGLETON_VA != 0u
        uint32_t sky = 0, vt = 0;
        if (safe_guest_u32(KNOWN_SKY_SINGLETON_VA, &sky) && sun_object_ok(sky) &&
            safe_guest_u32(sky, &vt) && vt == g_sky_vt) {
#if KNOWN_SKY_SUN_OFF != 0u
            if (!g_sky_sun_off) g_sky_sun_off = KNOWN_SKY_SUN_OFF;
#endif
#if KNOWN_SUN_LIGHT_OFF != 0u
            if (!g_sun_light_off) g_sun_light_off = KNOWN_SUN_LIGHT_OFF;
#endif
            uint32_t light = resolve_sun_chain(sky, out_sun);
            if (light) {
                g_sky_singleton_slot = KNOWN_SKY_SINGLETON_VA;
                return light;
            }
        }
#endif
        // Do not burn .data scan attempts while on the main menu (no world NiCamera yet).
        if (!resolve_scene_camera()) return 0;
    }

    // 3. Bounded .data discovery (Fallout 3, Oblivion, or localized/alternate builds).
    return discover_sky_light(out_sun);
}

static void engine_sun_capture(void) {
    MacBethSunState st;
    memset(&st, 0, sizeof st);
    uint32_t sun_obj = 0;
    uint32_t light = resolve_sun_light(&sun_obj);
    int ok = light ? sun_dir_from_light(light, &st) : 0;
    if (ok) {
        sun_vis_dir_from_sun(sun_obj, &st);
    } else {
        memset(&st, 0, sizeof st);
    }

    if (g_sun_debug < 0) {
        const char *env = getenv("FNV_SCENE_SUN_DEBUG");
        g_sun_debug = (env && env[0] && env[0] != '0') ? 1 : 0;
    }
    if (ok && !g_sun_logged) {
        g_sun_logged = 1;
        fprintf(stderr, "[scene-camera] sun bound: sky_slot=%#x tes_slot=%#x(+%#x) sky_sun_off=%#x "
                        "sun_light_off=%#x dir=(%.3f %.3f %.3f) above=%u vis=(%.3f %.3f %.3f) vis_above=%u\n",
                g_sky_singleton_slot, g_tes_singleton_slot, g_tes_sky_off, g_sky_sun_off,
                g_sun_light_off, st.dir[0], st.dir[1], st.dir[2], st.above_horizon,
                st.vis_dir[0], st.vis_dir[1], st.vis_dir[2], st.vis_above_horizon);
    }
    if (g_sun_debug) {
        static uint64_t tick;
        if ((tick++ % 60u) == 0u) {
            fprintf(stderr, "[scene-camera] sun_dir=(%.3f %.3f %.3f) vis_dir=(%.3f %.3f %.3f) "
                            "valid=%u above=%u vis_above=%u\n",
                    st.dir[0], st.dir[1], st.dir[2], st.vis_dir[0], st.vis_dir[1], st.vis_dir[2],
                    st.valid, st.above_horizon, st.vis_above_horizon);
        }
    }

    pthread_mutex_lock(&g_sun_mu);
    g_sun_state = st;
    pthread_mutex_unlock(&g_sun_mu);
}

int macbeth_scene_camera_query(Mtld3dSceneCamera *out) {
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    out->scene_w = __atomic_load_n(&g_scene_w, __ATOMIC_RELAXED);
    out->scene_h = __atomic_load_n(&g_scene_h, __ATOMIC_RELAXED);
    if (!MEM) return 0;

    uint32_t cam = resolve_scene_camera();
    if (!cam) return 0;
    if (guest_u8(cam + kCamLayout.ortho_off)) return 0; // orthographic: no perspective view-projection

    read_view_proj(cam, &kCamLayout, out);
    read_camera_frame(cam, &kCamLayout, out);
    return out->has_vp || out->has_cam;
}
