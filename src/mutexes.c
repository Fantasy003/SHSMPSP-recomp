/* Stateful PSP mutexes on the cooperative scheduler. GPL-2.0-or-later. */
#include "recomp.h"
#include <limits.h>
#include <string.h>
typedef struct { uint32_t uid, attributes, owner, count; } Mutex;
static Mutex mutexes[64];
static Mutex *find(uint32_t uid) {
    for (unsigned i=0;i<64;++i) if (uid && mutexes[i].uid==uid) return &mutexes[i];
    return 0;
}
static uint32_t create(CpuState *s) {
    uint32_t attributes=s->r[5],count=s->r[6];
    if (!s->r[4]) return 0x80020001u;
    if ((int32_t)count<0 || (!(attributes&0x200) && count>1)) return 0x800201bdu;
    for (unsigned i=0;i<64;++i) if (!mutexes[i].uid) {
        Mutex *m=&mutexes[i]; m->uid=sr_alloc_uid(); m->attributes=attributes;
        m->count=count; m->owner=count ? sched_current_uid() : 0;
        return m->uid;
    }
    return 0x80020190u;
}
static uint32_t acquire(Mutex *m,uint32_t count) {
    if (!count || (int32_t)count<0 || (!(m->attributes&0x200) && count>1)) return 0x800201bdu;
    if (!m->count) { m->count=count; m->owner=sched_current_uid(); return 0; }
    if (m->owner!=sched_current_uid()) return 0x800201c4u;
    if (!(m->attributes&0x200)) return 0x800201c8u;
    if (count>INT_MAX-m->count) return 0x800201c6u;
    m->count+=count; return 0;
}
static uint32_t try_lock(CpuState *s) {
    Mutex *m=find(s->r[4]); return m ? acquire(m,s->r[5]) : 0x800201c3u;
}
static uint32_t lock(CpuState *s) {
    uint32_t uid=s->r[4],count=s->r[5],timeout=s->r[6];
    extern uint64_t sh_sched_time_us(void);
    if (timeout && ((timeout&3) || !sr_inrange(timeout) || !sr_inrange(timeout+3))) return 0x800200d3u;
    uint64_t deadline=timeout ? sh_sched_time_us()+MEM_R32(timeout) : 0;
    for (;;) {
        Mutex *m=find(uid); if (!m) return 0x800201c3u;
        uint32_t result=acquire(m,count);
        if (result!=0x800201c4u) return result;
        if (!sr_sched_on) return result;
        if (timeout) {
            uint64_t now=sh_sched_time_us();
            uint32_t usec=now<deadline ? (uint32_t)(deadline-now) : 0;
            if (!usec || sched_block_on_timeout(uid,usec)) {
                MEM_W32(timeout,0); return 0x800201a8u;
            }
            now=sh_sched_time_us();
            MEM_W32(timeout,now<deadline ? (uint32_t)(deadline-now) : 0);
        } else sched_block_on(uid);
        if (!find(uid)) return 0x800201b5u;
    }
}
static uint32_t unlock(CpuState *s) {
    Mutex *m=find(s->r[4]); uint32_t count=s->r[5];
    if (!m) return 0x800201c3u;
    if (!count || (int32_t)count<0) return 0x800201bdu;
    if (!m->count || m->owner!=sched_current_uid()) return 0x800201c5u;
    if (count>m->count) return 0x800201c7u;
    m->count-=count;
    if (!m->count) { m->owner=0; sched_wake(m->uid); sched_preempt(); }
    return 0;
}
static uint32_t remove_mutex(CpuState *s) {
    Mutex *m=find(s->r[4]); if (!m) return 0x800201c3u;
    uint32_t uid=m->uid; memset(m,0,sizeof(*m)); sched_wake(uid); return 0;
}
void sh_mutexes_register(void) {
    sr_hle_register(0xb7d098c6,"sceKernelCreateMutex",create);
    sr_hle_register(0xb011b11f,"sceKernelLockMutex",lock);
    sr_hle_register(0x0ddcd2c9,"sceKernelTryLockMutex",try_lock);
    sr_hle_register(0x6b30100f,"sceKernelUnlockMutex",unlock);
    sr_hle_register(0xf8170fbe,"sceKernelDeleteMutex",remove_mutex);
}
