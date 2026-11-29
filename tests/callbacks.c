#include "recomp.h"
#include <stdio.h>
#include <string.h>

void sh_callbacks_register(void);
static struct { uint32_t nid; HleFn fn; } table[32];
static int n;
static uint32_t owner = 7, next_uid = 0x100, called, observed[3], delayed;
void sr_hle_register(uint32_t nid, const char *name, HleFn fn) { (void)name; table[n].nid=nid; table[n++].fn=fn; }
uint32_t sr_alloc_uid(void) { return next_uid++; }
uint32_t sched_current_uid(void) { return owner; }
void sched_delay_current(uint32_t usec) { delayed=usec; }
static uint32_t call(CpuState *s, uint32_t nid) {
    for (int i=0;i<n;i++) if (table[i].nid==nid) return table[i].fn(s);
    return 0xffffffffu;
}
void dispatch(CpuState *s, uint32_t target) {
    if (target!=0x08801000) { puts("bad callback target"); return; }
    called++;
    memcpy(observed,s->r+4,sizeof(observed));
    /* CheckCallback refuses reentrancy on this thread. */
    if (call(s,0x349d6d6c)!=0x80020064u) called=999;
    s->r[16]=0x1234;
    s->r[2]=0;
}
#define REQUIRE(expr) do { if (!(expr)) { printf("failed line %d\n",__LINE__); return 1; } } while(0)
int main(void) {
    CpuState s={0}; sh_callbacks_register();
    s.r[4]=1; s.r[5]=0x08801000; s.r[6]=0xcafe;
    uint32_t uid=call(&s,0xe81caf8f); REQUIRE(uid==0x100);
    s.r[4]=uid; s.r[5]=11; REQUIRE(call(&s,0xc11ba8c4)==0);
    s.r[5]=22; REQUIRE(call(&s,0xc11ba8c4)==0);
    REQUIRE(call(&s,0x2a3d44ff)==2);
    owner=8; REQUIRE(call(&s,0x349d6d6c)==0); REQUIRE(called==0);
    owner=7; s.r[16]=0x5678; REQUIRE(call(&s,0x349d6d6c)==1);
    REQUIRE(called==1 && observed[0]==2 && observed[1]==22 && observed[2]==0xcafe);
    REQUIRE(s.r[16]==0x5678 && call(&s,0x349d6d6c)==0);
    s.r[4]=0xffffffffu; s.r[5]=uid; REQUIRE(call(&s,0x04b7766e)==0);
    s.r[4]=1500; REQUIRE(call(&s,0x68da9e36)==0);
    REQUIRE(delayed==1500 && called==2 && observed[1]==0x10e4);
    s.r[4]=uid; s.r[5]=33; REQUIRE(call(&s,0xc11ba8c4)==0);
    REQUIRE(call(&s,0xba4051d6)==0 && call(&s,0x2a3d44ff)==0);
    REQUIRE(call(&s,0xedba5844)==0 && call(&s,0x2a3d44ff)!=0);
    puts("Callback queue, owner, arguments, restore, power, delay, cancel and delete: OK");
    return 0;
}
