// Exercises cross-game RTTI sun discovery in upstream/recomp/host/scene_camera.c
// across all 4 Bethesda Gamebryo / Creation Engine build defines:
//   - Fallout: New Vegas (default)
//   - Fallout 3 (-DFNV_GAME_FALLOUT3)
//   - Oblivion (-DFNV_GAME_OBLIVION)
//   - Skyrim LE (-DFNV_GAME_SKYRIM)
// Builds a synthetic 32-bit PE image with .text/.rdata/.data RTTI TypeDescriptors,
// CompleteObjectLocators, and vtables for Sky, Sun, NiDirectionalLight, TES, and the
// game's camera owner + NiCamera, then exercises both direct Sky** and TES** -> Sky* discovery.
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "scene_camera.h"

uint8_t *MEM = NULL;

static void w16(uint32_t va, uint16_t v) { memcpy(MEM + va, &v, sizeof v); }
static void w32(uint32_t va, uint32_t v) { memcpy(MEM + va, &v, sizeof v); }
static void wf32(uint32_t va, float v) { memcpy(MEM + va, &v, sizeof v); }

typedef struct {
    uint32_t rdata_cur;
    uint32_t data_cur;
    uint32_t text_fn;
} MockPE;

static uint32_t add_rtti_class(MockPE *pe, const char *name) {
    uint32_t td = pe->data_cur;
    w32(td + 0, 0x00401010u);
    w32(td + 4, 0u);
    size_t len = strlen(name) + 1u;
    memcpy(MEM + td + 8u, name, len);
    pe->data_cur = (td + 8u + (uint32_t)len + 7u) & ~3u;

    uint32_t col = pe->rdata_cur;
    w32(col + 0, 0u);
    w32(col + 4, 0u);
    w32(col + 8, 0u);
    w32(col + 12, td);
    w32(col + 16, 0u);
    pe->rdata_cur += 24u;

    uint32_t vt_meta = pe->rdata_cur;
    w32(vt_meta + 0, col);
    uint32_t vt = vt_meta + 4u;
    w32(vt + 0, pe->text_fn);
    pe->text_fn += 0x10u;
    pe->rdata_cur += 16u;
    return vt;
}

static void init_mock_pe(MockPE *pe) {
    // Minimal PE header at 0x00400000 with .text (0x00401000), .rdata (0x01000000), .data (0x01100000..0x01C00000)
    const uint32_t ib = 0x00400000u;
    MEM[ib] = 'M';
    MEM[ib + 1] = 'Z';
    w32(ib + 0x3cu, 0x80u);
    uint32_t hdr = ib + 0x80u;
    MEM[hdr] = 'P';
    MEM[hdr + 1] = 'E';
    w16(hdr + 6u, 3u);    // 3 sections
    w16(hdr + 20u, 0xe0u); // optional header size
    uint32_t sec = hdr + 24u + 0xe0u;

    // .text: VA 0x00001000 (0x00401000), size 0x10000
    memcpy(MEM + sec, ".text\0\0\0", 8);
    w32(sec + 8u, 0x10000u);
    w32(sec + 12u, 0x1000u);
    sec += 40u;

    // .rdata: VA 0x00C00000 (0x01000000), size 0x10000
    memcpy(MEM + sec, ".rdata\0\0", 8);
    w32(sec + 8u, 0x10000u);
    w32(sec + 12u, 0x00C00000u);
    sec += 40u;

    // .data: VA 0x00D00000 (0x01100000), size 0x00B00000 (covers FNV 0x011CCB78 & Skyrim 0x01B1160C)
    memcpy(MEM + sec, ".data\0\0\0", 8);
    w32(sec + 8u, 0x00B00000u);
    w32(sec + 12u, 0x00D00000u);

    pe->rdata_cur = 0x01000100u;
    pe->data_cur = 0x01100100u;
    pe->text_fn = 0x00401100u;
}

int main(int argc, char **argv) {
    int use_tes_indirect = (argc > 1 && strcmp(argv[1], "tes") == 0);
    // Allocate 64 MiB guest space (covers 0x00400000 .. 0x03FFFFFF)
    MEM = (uint8_t *)calloc(1u, 64u * 1024u * 1024u);
    assert(MEM != NULL);

    MockPE pe;
    init_mock_pe(&pe);

    uint32_t vt_sky = add_rtti_class(&pe, ".?AVSky@@");
    uint32_t vt_sun = add_rtti_class(&pe, ".?AVSun@@");
    uint32_t vt_dirlight = add_rtti_class(&pe, ".?AVNiDirectionalLight@@");
    uint32_t vt_tes = add_rtti_class(&pe, ".?AVTES@@");
    uint32_t vt_nicam = add_rtti_class(&pe, ".?AVNiCamera@@");
    uint32_t vt_ninode = add_rtti_class(&pe, ".?AVNiNode@@");
    uint32_t vt_billboard = add_rtti_class(&pe, ".?AVNiBillboardNode@@");

    // Heap objects above .data (0x02000000+)
    uint32_t obj_cam = 0x02001000u;
    uint32_t obj_sky = 0x02002000u;
    uint32_t obj_sun = 0x02003000u;
    uint32_t obj_light = 0x02004000u;
    uint32_t obj_tes = 0x02005000u;
    uint32_t obj_sun_root = 0x02009000u;
    uint32_t obj_sun_base = 0x0200A000u;
    uint32_t obj_sun_glare = 0x0200B000u;

    w32(obj_cam, vt_nicam);
    // Wire camera owner so resolve_scene_camera() returns non-zero (in-game)
#if defined(FNV_GAME_FALLOUT3)
    uint32_t vt_owner = add_rtti_class(&pe, ".?AVBSSceneGraph@@");
    uint32_t obj_owner = 0x02006000u;
    w32(obj_owner, vt_owner);
    w32(obj_owner + 0xACu, obj_cam);
    w32(0x01318E64u, obj_owner);
#elif defined(FNV_GAME_OBLIVION)
    uint32_t vt_owner = add_rtti_class(&pe, ".?AVSceneGraph@@");
    uint32_t obj_owner = 0x02006000u;
    w32(obj_owner, vt_owner);
    w32(obj_owner + 0xDCu, obj_cam);
    w32(0x01120000u, obj_owner); // discovered via .data scan
#elif defined(FNV_GAME_SKYRIM)
    uint32_t vt_owner = add_rtti_class(&pe, ".?AVPlayerCamera@@");
    uint32_t obj_owner = 0x02006000u;
    uint32_t obj_node = 0x02007000u;
    uint32_t obj_arr = 0x02008000u;
    w32(obj_owner, vt_owner);
    w32(obj_owner + 0x1Cu, obj_node);
    w32(obj_node + 0xACu, obj_arr);
    w16(obj_node + 0xB2u, 1u);
    w32(obj_arr, obj_cam);
    w32(0x012E7288u, obj_owner);
#else
    // Fallout: New Vegas
    w32(0x011f9684u, obj_cam);
#endif

    // Build Sky -> Sun -> NiDirectionalLight with sunlight pointing downwards (-0.6, 0.0, -0.8)
    // so the direction TOWARDS the lighting sun is (+0.6, 0.0, +0.8), above_horizon = 1.
    // Meanwhile place Sun::m_spRoot (+0x04) at (+300, -400, +500) -> visible sun disc in E-SE,
    // reproducing FNV's Sun::Update mismatch between NiDirectionalLight and the rendered sun disc.
    w32(obj_sky, vt_sky);
#if !defined(FNV_GAME_FALLOUT3) && !defined(FNV_GAME_OBLIVION) && !defined(FNV_GAME_SKYRIM)
    w32(obj_sky + 0x28u, obj_sun);
#else
    w32(obj_sky + 0x48u, obj_sun);
#endif
    w32(obj_sun, vt_sun);
    w32(obj_sun + 0x04u, obj_sun_root);
    w32(obj_sun + 0x08u, obj_sun_base);
    w32(obj_sun + 0x0Cu, obj_sun_glare);
    w32(obj_sun + 0x1Cu, obj_light);
    w32(obj_light, vt_dirlight);
    w32(obj_sun_root, vt_ninode);
    w32(obj_sun_base, vt_billboard);
    w32(obj_sun_glare, vt_billboard);

#if defined(FNV_GAME_SKYRIM)
    const uint32_t rot_off = 0x54u;
    const uint32_t wd_off = 0xD4u;
    const uint32_t local_pos_off = 0x44u;
    const uint32_t flags_off = 0x98u;
    const int flags_u16 = 0;
#elif defined(FNV_GAME_OBLIVION)
    const uint32_t rot_off = 0x64u;
    const uint32_t wd_off = 0u;
    const uint32_t local_pos_off = 0x54u;
    const uint32_t flags_off = 0x18u;
    const int flags_u16 = 1;
#else
    const uint32_t rot_off = 0x68u;
    const uint32_t wd_off = 0xF0u;
    const uint32_t local_pos_off = 0x58u;
    const uint32_t flags_off = 0x30u;
    const int flags_u16 = 0;
#endif
    // Visible sun billboard local translate on Sun + 0x04: (300, -400, 500), norm = 500*sqrt(2)
    wf32(obj_sun_root + local_pos_off + 0u, 300.0f);
    wf32(obj_sun_root + local_pos_off + 4u, -400.0f);
    wf32(obj_sun_root + local_pos_off + 8u, 500.0f);
    // Glare node culled (e.g. sun behind a ridge): must NOT cull vis_above_horizon.
    if (flags_u16) w16(obj_sun_glare + flags_off, 1u);
    else w32(obj_sun_glare + flags_off, 1u);

    // Column 0 of rot = (-0.6, 0.0, -0.8)
    wf32(obj_light + rot_off + 0u, -0.6f);
    wf32(obj_light + rot_off + 12u, 0.0f);
    wf32(obj_light + rot_off + 24u, -0.8f);
    if (wd_off) {
        wf32(obj_light + wd_off + 0u, -0.6f);
        wf32(obj_light + wd_off + 4u, 0.0f);
        wf32(obj_light + wd_off + 8u, -0.8f);
    }

    if (use_tes_indirect) {
        // Place Sky* inside TES* (Oblivion / fallback pattern)
        w32(obj_tes, vt_tes);
        w32(obj_tes + 0x0Cu, obj_sky);
        w32(0x01150000u, obj_tes);
    } else {
#if defined(FNV_GAME_SKYRIM)
        w32(0x01B1160Cu, obj_sky);
#elif defined(FNV_GAME_FALLOUT3) || defined(FNV_GAME_OBLIVION)
        w32(0x01150000u, obj_sky);
#else
        w32(0x011CCB78u, obj_sky);
#endif
    }

    macbeth_scene_sun_capture_present();
    MacBethSunState sun;
    int ok = macbeth_scene_sun_get(&sun);
    assert(ok == 1 && sun.valid == 1 && sun.above_horizon == 1 && sun.vis_above_horizon == 1);
    assert(fabsf(sun.dir[0] - 0.6f) < 1e-4f);
    assert(fabsf(sun.dir[1] - 0.0f) < 1e-4f);
    assert(fabsf(sun.dir[2] - 0.8f) < 1e-4f);
    float expected_inv = 1.0f / sqrtf(300.0f * 300.0f + 400.0f * 400.0f + 500.0f * 500.0f);
    assert(fabsf(sun.vis_dir[0] - 300.0f * expected_inv) < 1e-4f);
    assert(fabsf(sun.vis_dir[1] - (-400.0f) * expected_inv) < 1e-4f);
    assert(fabsf(sun.vis_dir[2] - 500.0f * expected_inv) < 1e-4f);

    // AppCulled on Sun + 0x08 (m_spSunBaseNode, e.g. night/underwater) must suppress vis_above_horizon.
    if (flags_u16) w16(obj_sun_base + flags_off, 1u);
    else w32(obj_sun_base + flags_off, 1u);
    macbeth_scene_sun_capture_present();
    ok = macbeth_scene_sun_get(&sun);
    assert(ok == 1 && sun.valid == 1 && sun.above_horizon == 1 && sun.vis_above_horizon == 0);
    if (flags_u16) w16(obj_sun_base + flags_off, 0u);
    else w32(obj_sun_base + flags_off, 0u);

    // Flip sun below horizon (nighttime: light points UP +0.8 -> sun at -0.8, billboard z negative)
    wf32(obj_light + rot_off + 24u, 0.8f);
    if (wd_off) wf32(obj_light + wd_off + 8u, 0.8f);
    wf32(obj_sun_root + local_pos_off + 8u, -500.0f);
    macbeth_scene_sun_capture_present();
    ok = macbeth_scene_sun_get(&sun);
    assert(ok == 1 && sun.valid == 1 && sun.above_horizon == 0 && sun.vis_above_horizon == 0);
    assert(fabsf(sun.dir[2] - (-0.8f)) < 1e-4f);
    assert(sun.vis_dir[2] < -0.5f);

    free(MEM);
    MEM = NULL;
    printf("scene_sun_test (%s): PASS\n", use_tes_indirect ? "TES->Sky" : "direct Sky");
    return 0;
}
