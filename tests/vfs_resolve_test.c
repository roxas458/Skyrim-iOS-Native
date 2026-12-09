// The Data/-relative VFS entry points the native script extension uses
// (host_vfs_resolve_read / host_vfs_resolve_write / host_vfs_list_dir), driven through a real host
// filesystem with the same precedence the Win32 file shims use: overwrite/ -> mod layers (highest
// priority first) -> vanilla Data/, case-insensitively, with MO2 ".mohidden" files hidden.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "shims.h"

uint8_t *MEM;
_Thread_local uint32_t host_last_error;
extern const ShimTable file_shims;

static void *objects[64];
static int types[64];
uint32_t handle_new(int type, void *object) { for (int i = 1; i < 64; i++) if (!objects[i]) { objects[i] = object; types[i] = type; return (uint32_t)i; } abort(); }
void *handle_get(uint32_t h, int type) { return h < 64 && types[h] == type ? objects[h] : NULL; }
int handle_type(uint32_t h) { return h < 64 ? types[h] : 0; }
void *handle_get_ref(uint32_t h, int type, void (*ref)(void *)) { void *o = handle_get(h, type); if (o) ref(o); return o; }
void handle_close(uint32_t h) { if (h < 64 && objects[h]) { if (types[h] == H_FILE) file_close_obj(objects[h]); objects[h] = NULL; types[h] = 0; } }

enum { OUT_FIND = 0x40000 };
static int failed;
static void check(const char *what, int good) { printf("%s: %s\n", good ? "PASS" : "FAIL", what); failed += !good; }

static const char *root;
static void mkdir_p(const char *rel) {
    char p[1400];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    for (char *q = p + strlen(root) + 1; *q; q++) if (*q == '/') { *q = 0; mkdir(p, 0755); *q = '/'; }
    mkdir(p, 0755);
}
static void put_file(const char *rel, const char *text) {
    char p[1400];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    const char *slash = strrchr(rel, '/');
    if (slash) { char dir[1400]; size_t n = (size_t)(slash - rel); memcpy(dir, rel, n); dir[n] = 0; mkdir_p(dir); }
    FILE *f = fopen(p, "wb");
    if (!f) { fprintf(stderr, "cannot create %s: %s\n", p, strerror(errno)); exit(2); }
    fputs(text, f);
    fclose(f);
}
static int exists(const char *rel) {
    char p[1400];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    struct stat st;
    return stat(p, &st) == 0;
}
static int text_of(const char *rel, char *out, size_t n) {
    char p[1400];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    size_t got = fread(out, 1, n - 1, f);
    fclose(f);
    out[got] = 0;
    return 1;
}
static int ends_with_ci(const char *s, const char *suffix) {
    size_t l = strlen(s), m = strlen(suffix);
    return l >= m && !strcasecmp(s + l - m, suffix);
}

// ---- list_dir: collect into a plain array ---------------------------------------------------------
typedef struct { char names[64][128]; int dirs[64]; int count; } Listing;
static void collect(const char *name, int is_dir, void *ctx) {
    Listing *l = ctx;
    if (l->count >= 64) return;
    snprintf(l->names[l->count], sizeof l->names[0], "%s", name);
    l->dirs[l->count] = is_dir;
    l->count++;
}
static int listed(const Listing *l, const char *name) {
    for (int i = 0; i < l->count; i++) if (!strcasecmp(l->names[i], name)) return 1;
    return 0;
}
static const char *listed_spelling(const Listing *l, const char *name) {
    for (int i = 0; i < l->count; i++) if (!strcasecmp(l->names[i], name)) return l->names[i];
    return "";
}

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    root = argv[1];
    if (chdir(root)) return 2;
    setenv("FNV_ROOT", root, 1);
    unsetenv("FNV_USER_DIR");
    unsetenv("SKYRIM_ROOT");
    unsetenv("SKYRIM_USER_DIR");
    unsetenv("FNV_SAVES_DIR");
    unsetenv("FNV_PROFILE_INI_DIR");
    MEM = calloc(1, 1 << 21);
    if (!MEM) return 2;

    static const struct { const char *rel; const char *text; } files[] = {
        {"Data/Textures/skin.dds", "base"},
        {"Data/Textures/base_only.dds", "base only"},
        {"Data/Config/base.ini", "[General]\nKeep=1\n"},
        {"Data/vanilla.dds", "base vanilla"},
        {"mods/mod1/Textures/skin.dds", "mod1"},
        {"mods/mod1/Textures/mod1_only.dds", "mod1 only"},
        {"mods/mod2/Textures/Skin.dds", "mod2"},
        {"mods/mod2/Textures/mod2_only.dds", "mod2 only"},
        {"overwrite/Textures/over_only.dds", "overwrite"},
        {"UserDocuments/My Games/FalloutNV/Saves/save1.fos", "save"},
    };
    for (size_t i = 0; i < sizeof files / sizeof *files; i++) put_file(files[i].rel, files[i].text);

    char mod1[1024], mod2[1024], overwrite[1024], p[1024], text[256];
    snprintf(mod1, sizeof mod1, "%s/mods/mod1", root);
    snprintf(mod2, sizeof mod2, "%s/mods/mod2", root);
    snprintf(overwrite, sizeof overwrite, "%s/overwrite", root);

    // a) reads follow the overlay's precedence, case-insensitively -------------------------------
    host_vfs_clear();
    host_vfs_add_mod_dir(mod1);
    host_vfs_add_mod_dir(mod2);            // last added: highest priority
    host_vfs_resolve_read("Textures/skin.dds", p, sizeof p);
    check("read: the highest-priority mod layer wins", !strncmp(p, mod2, strlen(mod2)));
    host_vfs_resolve_read("textures/SKIN.DDS", p, sizeof p);
    check("read: the extension's own spelling is matched case-insensitively", !strncmp(p, mod2, strlen(mod2)));
    host_vfs_resolve_read("vanilla.dds", p, sizeof p);
    check("read: a layer-less file falls back to vanilla Data/", ends_with_ci(p, "Data/vanilla.dds"));
    host_vfs_resolve_read("./Data/Config/base.ini", p, sizeof p);
    check("read: a redundant Data/ prefix is harmless", ends_with_ci(p, "Data/Config/base.ini"));

    // b) writes go to overwrite/, create parents, and can copy the readable file first ------------
    host_vfs_set_overwrite_dir(overwrite);
    host_vfs_resolve_write("Config/new.ini", p, sizeof p, 0);
    check("write: lands in overwrite/", !strncmp(p, overwrite, strlen(overwrite)) && ends_with_ci(p, "Config/new.ini"));
    check("write: parent directories were created", exists("overwrite/Config"));
    host_vfs_resolve_write("Config/base.ini", p, sizeof p, 0);
    check("write: no copy requested leaves no file behind", !exists("overwrite/Config/base.ini"));
    host_vfs_resolve_write("Config/base.ini", p, sizeof p, 1);
    check("write: copy_existing materialises the vanilla file",
          text_of("overwrite/Config/base.ini", text, sizeof text) && strstr(text, "Keep=1"));
    check("write: vanilla Data/Config/base.ini is untouched", text_of("Data/Config/base.ini", text, sizeof text) && strstr(text, "Keep=1"));
    host_vfs_resolve_read("Config/base.ini", p, sizeof p);
    check("write: the copy is what a later read sees", !strncmp(p, overwrite, strlen(overwrite)));
    // nothing under Data/ means no overlay either
    host_vfs_clear();
    host_vfs_resolve_write("Config/new2.ini", p, sizeof p, 1);
    check("write: without an overwrite dir writes stay in Data/", ends_with_ci(p, "Data/Config/new2.ini"));

    // c) directory listings merge every layer, deduplicated, .mohidden skipped --------------------
    char live[1400], hidden[1400];
    snprintf(live, sizeof live, "%s/Textures/Skin.dds", mod2);
    snprintf(hidden, sizeof hidden, "%s/Textures/Skin.dds.mohidden", mod2);
    int renamed = rename(live, hidden) == 0;
    check("fixture: mod2's texture renamed to .mohidden", renamed);

    host_vfs_clear();
    host_vfs_add_mod_dir(mod1);
    host_vfs_add_mod_dir(mod2);
    host_vfs_set_overwrite_dir(overwrite);
    Listing l;
    memset(&l, 0, sizeof l);
    host_vfs_list_dir("Textures", collect, &l);
    check("list: every layer contributes", listed(&l, "mod2_only.dds") && listed(&l, "mod1_only.dds") && listed(&l, "base_only.dds") && listed(&l, "over_only.dds"));
    check("list: a .mohidden file is skipped", !listed(&l, "Skin.dds.mohidden"));
    check("list: the lower layer's copy shows through the hidden one", listed(&l, "Skin.dds") && !strcmp(listed_spelling(&l, "Skin.dds"), "skin.dds"));
    check("list: '.' and '..' are not reported", !listed(&l, ".") && !listed(&l, ".."));
    check("list: files are not directories", l.count > 0 && !l.dirs[0]);

    memset(&l, 0, sizeof l);
    host_vfs_list_dir("Textures/", collect, &l);   // trailing slash tolerated
    check("list: a trailing slash is tolerated", listed(&l, "base_only.dds"));
    memset(&l, 0, sizeof l);
    host_vfs_list_dir("Nowhere", collect, &l);
    check("list: a directory no layer has reports nothing", l.count == 0);
    memset(&l, 0, sizeof l);
    host_vfs_list_dir("", collect, &l);            // Data/ itself
    check("list: Data/ itself lists its own entries", listed(&l, "vanilla.dds") && listed(&l, "Textures"));

    rename(hidden, live);                          // restore for any later run
    host_vfs_clear();
    free(MEM);
    printf("%s\n", failed ? "FAILED" : "PASS: Data/-relative VFS helpers verified (precedence, writes, merged listings)");
    return failed ? 1 : 0;
}