#pragma once
#ifdef __cplusplus
extern "C" {
#endif
// Stage codes are fixed public diagnostics, never guest memory or game contents.
void fnv_ios_boot_begin(void);
void fnv_ios_boot_stage(const char *stage);
void fnv_ios_boot_finish(int result);
#ifdef __cplusplus
}
#endif
