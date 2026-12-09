#include <assert.h>
#include <stdio.h>
#include "FNVDisplay.h"

int main(void) {
    unsigned pw = 0, ph = 0;

    // 1. M1 MacBook Air 13" Retina (2560x1600 native 1x, desktop scaled "Looks like 1440x900" = 2880x1800 backing)
    {
        const FNVDisplayModeDesc modes[] = {
            { 1280,  800, 2560, 1600, 0 },
            { 1440,  900, 2880, 1800, 0 },
            { 1680, 1050, 3360, 2100, 0 },
            { 2560, 1600, 2560, 1600, 1 },
        };
        fnv_select_physical_panel_size(modes, sizeof modes / sizeof modes[0],
                                       16.0 / 10.0, 2880, 1800, &pw, &ph);
        assert(pw == 2560 && ph == 1600);
    }

    // 2. External 4K monitor with NO kDisplayModeNativeFlag, scaled "Looks like 2560x1440" (5120x2880 backing)
    {
        const FNVDisplayModeDesc modes[] = {
            { 1920, 1080, 3840, 2160, 0 },
            { 2560, 1440, 5120, 2880, 0 },
            { 3008, 1692, 6016, 3384, 0 },
            { 1920, 1080, 1920, 1080, 0 },
            { 2560, 1440, 2560, 1440, 0 },
            { 3840, 2160, 3840, 2160, 0 },
        };
        fnv_select_physical_panel_size(modes, sizeof modes / sizeof modes[0],
                                       16.0 / 9.0, 5120, 2880, &pw, &ph);
        assert(pw == 3840 && ph == 2160);
    }

    // 3. External 4K monitor with NO kDisplayModeNativeFlag, scaled "Looks like 2304x1296" (4608x2592 backing)
    {
        const FNVDisplayModeDesc modes[] = {
            { 2304, 1296, 4608, 2592, 0 },
            { 2560, 1440, 5120, 2880, 0 },
            { 3840, 2160, 3840, 2160, 0 },
        };
        fnv_select_physical_panel_size(modes, sizeof modes / sizeof modes[0],
                                       16.0 / 9.0, 4608, 2592, &pw, &ph);
        assert(pw == 3840 && ph == 2160);
    }

    // 4. External 4K monitor where BOTH 3840x2160 (1x) and 5120x2880 (2x HiDPI) carry kDisplayModeNativeFlag
    {
        const FNVDisplayModeDesc modes[] = {
            { 2560, 1440, 5120, 2880, 1 },
            { 3840, 2160, 3840, 2160, 1 },
        };
        fnv_select_physical_panel_size(modes, sizeof modes / sizeof modes[0],
                                       16.0 / 9.0, 5120, 2880, &pw, &ph);
        assert(pw == 3840 && ph == 2160);
    }

    // 5. True 5K Apple Studio Display (5120x2880 1x native, desktop "Looks like 2560x1440" = 5120x2880 backing)
    {
        const FNVDisplayModeDesc modes[] = {
            { 2560, 1440, 5120, 2880, 0 },
            { 2880, 1620, 5760, 3240, 0 },
            { 3840, 2160, 3840, 2160, 0 },
            { 5120, 2880, 5120, 2880, 1 },
        };
        fnv_select_physical_panel_size(modes, sizeof modes / sizeof modes[0],
                                       16.0 / 9.0, 5120, 2880, &pw, &ph);
        assert(pw == 5120 && ph == 2880);
    }

    // 6. External ultrawide 3440x1440 without native flag, scaled HiDPI backing 4608x1920
    {
        const FNVDisplayModeDesc modes[] = {
            { 2304,  960, 4608, 1920, 0 },
            { 2560, 1080, 2560, 1080, 0 },
            { 3440, 1440, 3440, 1440, 0 },
            { 3840, 2160, 3840, 2160, 0 }, // different aspect (16:9) should not beat 21:9
        };
        fnv_select_physical_panel_size(modes, sizeof modes / sizeof modes[0],
                                       3440.0 / 1440.0, 4608, 1920, &pw, &ph);
        assert(pw == 3440 && ph == 1440);
    }

    // 7. Empty mode list falls back cleanly to backing dimensions
    {
        fnv_select_physical_panel_size(NULL, 0, 16.0 / 9.0, 3840, 2160, &pw, &ph);
        assert(pw == 3840 && ph == 2160);
    }

    puts("display_mode_select_test: PASS");
    return 0;
}
