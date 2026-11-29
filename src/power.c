/* Guest clock configuration. Native CPU frequency is controlled by the host.
 * GPL-2.0-or-later. PSP input limits follow PPSSPP scePower.cpp. */
#include "recomp.h"
static uint32_t pll = 222, cpu = 222, bus = 111;

static uint32_t set_clock(CpuState *s) {
    uint32_t p = s->r[4], c = s->r[5], b = s->r[6];
    if (p < 19 || p > 333 || c == 0 || c > p || b == 0 || b > 166) return 0x800001feu;
    uint32_t old = pll;
    pll = p; cpu = c; bus = p/2;
    if (old != pll) sched_delay_current(150000);
    return 0;
}
static uint32_t get_cpu(CpuState *s) { (void)s; return cpu; }
static uint32_t get_bus(CpuState *s) { (void)s; return bus; }
void sh_power_register(void) {
    sr_hle_register(0xebd177d6,"scePowerSetClockFrequency350",set_clock);
    sr_hle_register(0x737486f2,"scePowerSetClockFrequency",set_clock);
    sr_hle_register(0x469989ad,"scePowerSetClockFrequency630",set_clock);
    sr_hle_register(0xfee03a2f,"scePowerGetCpuClockFrequency",get_cpu);
    sr_hle_register(0xfdb5bfe9,"scePowerGetCpuClockFrequencyInt",get_cpu);
    sr_hle_register(0x478fe6f5,"scePowerGetBusClockFrequency",get_bus);
    sr_hle_register(0xbd681969,"scePowerGetBusClockFrequencyInt",get_bus);
}
