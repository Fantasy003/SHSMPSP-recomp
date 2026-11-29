/* Firmware module lifecycle for libraries linked into the host runtime.
 * GPL-2.0-or-later. Error/dependency semantics follow PPSSPP sceUtility.cpp.
 * This does not load arbitrary game PRXs or implement absent codecs. */
#include "recomp.h"
static unsigned loaded;

static uint32_t load(CpuState *s) {
    uint32_t module = s->r[4];
    if (module < 0x300 || module > 0x303) {
        sr_unimplemented(s->pc, "utility module has no native implementation");
        return 0x80111101;
    }
    unsigned bit = 1u << (module-0x300);
    if (loaded & bit) return 0x80111102;
    if ((module == 0x302 || module == 0x303) && !(loaded & 1)) return 0x8002013c;
    loaded |= bit;
    sched_delay_current(25000);
    return 0;
}

static uint32_t unload(CpuState *s) {
    uint32_t module = s->r[4];
    if (module < 0x300 || module > 0x303) return 0x80111101;
    unsigned bit = 1u << (module-0x300);
    if (!(loaded & bit)) return 0x80111103;
    loaded &= ~bit;
    sched_delay_current(400);
    return 0;
}

void sh_utility_register(void) {
    sr_hle_register(0x2a2b3de0,"sceUtilityLoadModule",load);
    sr_hle_register(0xe49bfe92,"sceUtilityUnloadModule",unload);
}
