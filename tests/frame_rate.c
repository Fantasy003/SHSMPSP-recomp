#include "../tools/psp-recompilation-project/src/rt/sched.c"
#include <assert.h>

static bool want_high_rate;
static unsigned input_samples, physical_vblanks;

uint8_t *g_mem, g_scratchpad[0x4000];
uint32_t sh_guest_pc;
uint32_t sr_alloc_uid(void) { assert(0); return 0; }
void sr_oor(uint32_t address, uint32_t value, int store) { (void)address; (void)value; (void)store; assert(0); }
bool sh_pc_high_rate(void) { return want_high_rate; }
void sr_ctrl_sample(void) { ++input_samples; }
void sr_vblank_tick(void) { ++physical_vblanks; sr_ctrl_sample(); }
uint32_t sr_vblank_handler(void) { return 0; }
uint32_t sr_vblank_arg(void) { return 0; }
void dispatch(CpuState *s, uint32_t pc) { (void)s; (void)pc; assert(0); }

int main(void) {
    s_pace_on = 1;
    s_vtime_us = 20000;
    s_vbl_next_us = 33367;
    assert(next_display_event_us() == 33367);

    want_high_rate = true;
    assert(next_display_event_us() == 25025);
    s_vtime_us = 25025;
    s_ntcb = 2;
    s_tcb[0].state = s_tcb[1].state = TH_WAIT_OBJ;
    s_tcb[0].wait_obj = RENDER_WAIT_OBJ;
    s_tcb[1].wait_obj = VBLANK_WAIT_OBJ;
    deliver_half_tick();
    assert(s_render_count == 1 && s_vbl_count == 0);
    assert(input_samples == 1 && physical_vblanks == 0);
    assert(s_tcb[0].state == TH_READY && s_tcb[1].state == TH_WAIT_OBJ);
    assert(next_display_event_us() == 33367);

    /* Let the physical vblank run without a wall-clock sleep. */
    s_pace_on = 0;
    deliver_vblank();
    assert(s_render_count == 2 && s_vbl_count == 1);
    assert(input_samples == 2 && physical_vblanks == 1);
    assert(s_tcb[1].state == TH_READY);
    assert(!s_render_half_delivered && !sched_high_rate_active());

    s_pace_on = 1;
    s_vtime_us = s_vbl_next_us;
    assert(next_display_event_us() == s_vbl_next_us);
    puts("120 FPS scheduling preserves physical vblanks and wakes display/input between them");
    return 0;
}
