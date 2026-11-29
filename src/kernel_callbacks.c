/* Minimal PSP callback objects for the SHSM bring-up runtime. GPL-2.0-or-later.
 * Semantics checked against PPSSPP's sceKernelThread.cpp and scePower.cpp.
 * Callback-aware timed-wait interruption is not implemented yet. */
#include "recomp.h"
#include <string.h>

typedef struct {
    uint32_t uid, owner, entry, common, count, argument;
    int active;
} Callback;
static Callback callbacks[64];
static uint32_t power_slots[16], umd_callback;

static Callback *find(uint32_t uid) {
    for (unsigned i = 0; i < 64; ++i)
        if (callbacks[i].uid == uid && uid) return &callbacks[i];
    return 0;
}

static uint32_t create(CpuState *s) {
    if (!s->r[4]) return 0x80020001u;
    if (s->r[5] & 0xf0000000u) return 0x800200d3u;
    for (unsigned i = 0; i < 64; ++i) if (!callbacks[i].uid) {
        Callback *cb = &callbacks[i];
        memset(cb, 0, sizeof(*cb));
        cb->uid = sr_alloc_uid(); cb->owner = sched_current_uid();
        cb->entry = s->r[5]; cb->common = s->r[6];
        return cb->uid;
    }
    return 0x80020190u;
}

static uint32_t notify(CpuState *s) {
    Callback *cb = find(s->r[4]);
    if (!cb) return 0x800201a1u;
    ++cb->count; cb->argument = s->r[5];
    return 0;
}

static uint32_t remove_callback(CpuState *s) {
    Callback *cb = find(s->r[4]);
    if (!cb) return 0x800201a1u;
    memset(cb, 0, sizeof(*cb));
    return 0;
}

static uint32_t cancel(CpuState *s) {
    Callback *cb = find(s->r[4]);
    if (!cb) return 0x800201a1u;
    cb->count = cb->argument = 0;
    return 0;
}

static uint32_t get_count(CpuState *s) {
    Callback *cb = find(s->r[4]);
    return cb ? cb->count : 0x800201a1u;
}

static uint32_t check(CpuState *s) {
    uint32_t owner = sched_current_uid(), processed = 0;
    for (unsigned i = 0; i < 64; ++i)
        if (callbacks[i].uid && callbacks[i].owner == owner && callbacks[i].active)
            return 0x80020064u;
    for (unsigned i = 0; i < 64; ++i) {
        Callback *cb = &callbacks[i];
        if (!cb->uid || cb->owner != owner || !cb->count) continue;
        CpuState saved = *s;
        uint32_t uid = cb->uid;
        s->r[4] = cb->count; s->r[5] = cb->argument; s->r[6] = cb->common;
        s->r[31] = 0;
        cb->count = cb->argument = 0; cb->active = 1;
        dispatch(s, cb->entry);
        uint32_t result = s->r[2];
        *s = saved;
        if (cb->uid == uid) {
            cb->active = 0;
            if (result) memset(cb, 0, sizeof(*cb));
        }
        processed = 1;
    }
    return processed;
}

static uint32_t delay_cb(CpuState *s) {
    uint32_t usec = s->r[4];
    check(s);
    sched_delay_current(usec);
    return 0;
}

static uint32_t register_umd(CpuState *s) {
    if (!find(s->r[4])) return 0x80010016u;
    umd_callback = s->r[4];
    return 0;
}

static uint32_t register_power(CpuState *s) {
    int slot = (int32_t)s->r[4], automatic = slot == -1;
    Callback *cb = find(s->r[5]);
    if (!cb) return 0x80000100u;
    if (slot < -1 || slot >= 32) return 0x80000102u;
    if (slot >= 16) return 0x80000023u;
    if (automatic) {
        for (slot = 0; slot < 16 && power_slots[slot]; ++slot) {}
        if (slot == 16) return 0x80000022u;
    } else if (power_slots[slot]) return 0x80000020u;
    power_slots[slot] = cb->uid;
    ++cb->count; cb->argument = 0x1000u | 0x80u | 0x64u; /* AC, battery present, 100% */
    return automatic ? (uint32_t)slot : 0;
}

void sh_callbacks_register(void) {
    sr_hle_register(0xe81caf8f, "sceKernelCreateCallback", create);
    sr_hle_register(0x349d6d6c, "sceKernelCheckCallback", check);
    sr_hle_register(0xc11ba8c4, "sceKernelNotifyCallback", notify);
    sr_hle_register(0xedba5844, "sceKernelDeleteCallback", remove_callback);
    sr_hle_register(0xba4051d6, "sceKernelCancelCallback", cancel);
    sr_hle_register(0x2a3d44ff, "sceKernelGetCallbackCount", get_count);
    sr_hle_register(0x68da9e36, "sceKernelDelayThreadCB", delay_cb);
    sr_hle_register(0xaee7404d, "sceUmdRegisterUMDCallBack", register_umd);
    sr_hle_register(0x04b7766e, "scePowerRegisterCallback", register_power);
}
