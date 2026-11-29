#include "recomp.h"
#include "ge_shared.h"
#include <stdio.h>
#include <string.h>
#include "vfpu_cases.h"
extern uint32_t sh_thread_info(uint32_t,uint32_t);
static uint32_t signals,finishes,signal_token,finish_token,signal_argument,finish_argument;
static void signal_callback(CpuState *s) { ++signals; signal_token=s->r[4]; signal_argument=s->r[5]; }
static void finish_callback(CpuState *s) { ++finishes; finish_token=s->r[4]; finish_argument=s->r[5]; }
#define REQUIRE(expr) do { if (!(expr)) { printf("failed line %d\n",__LINE__); return 1; } } while(0)
static uint32_t syscall4(CpuState *s,uint32_t nid,uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
    s->r[4]=a; s->r[5]=b; s->r[6]=c; s->r[7]=d;
    sr_syscall(s,nid); return s->r[2];
}
int main(void) {
    sr_mem_init(); CpuState s={0};
    /* Scratchpad is a separate 16KB region; cached/uncached aliases share bytes. */
    MEM_W32(0x00010000,0x12345678);MEM_W8(0x00013fff,0xab);
    REQUIRE(MEM_R32(0x40010000)==0x12345678 && MEM_R8(0x80013fff)==0xab);
    REQUIRE(sr_inrange(0x10000) && sr_inrange(0x13fff) && !sr_inrange(0x14000));
    REQUIRE(SR_HOST(0x10000)==g_scratchpad && SR_HOST(0x13fff)==g_scratchpad+0x3fff);
    MEM_W16(0x40010002,0xcdef);REQUIRE(MEM_R32(0x10000)==0xcdef5678);
    REQUIRE(MEM_R16(0x13fff)==0 && MEM_R32(0x0bfffffd)==0);
    MEM_W32(0x40013ffd,0);
    REQUIRE(MEM_R8(0x13fff)==0xab);
    MEM_W32(0x08800101,0x12345678);
    REQUIRE(MEM_R32(0x48800101)==0x12345678);
    s.f[0]=-123.0f;syscall4(&s,0xdba6c4c4,0,0,0,0);
    REQUIRE(fabsf(s.f[0]-59.9400599f)<0.0001f);
    s.vfpuCtrl[0]=s.vfpuCtrl[1]=0xe4;
    s.vi[16]=65536; s.vi[17]=(uint32_t)-32768; s.vi[18]=0x7fffffff; s.vi[19]=0x80000000;
    case_i2f(&s);
    REQUIRE(s.v[16]==1.0f && s.v[17]==-0.5f && s.v[18]==32768.0f && s.v[19]==-32768.0f);
    s.v[16]=3.9f; s.v[17]=-3.9f; s.v[18]=NAN; s.v[19]=-INFINITY;
    case_f2iz(&s);
    REQUIRE(s.vi[16]==3 && s.vi[17]==(uint32_t)-3 && s.vi[18]==0x7fffffff && s.vi[19]==0x80000000);
    s.v[16]=2.5f; s.v[17]=3.5f; s.v[18]=-2.5f; s.v[19]=-3.5f;
    case_f2in(&s);
    REQUIRE(s.vi[16]==2 && s.vi[17]==4 && s.vi[18]==(uint32_t)-2 && s.vi[19]==(uint32_t)-4);
    s.vi[4]=0xffffffff; s.vi[5]=0; s.vi[6]=127u<<23; s.vi[7]=255u<<23;
    case_i2uc(&s); REQUIRE(s.vi[16]==0xff7f0000u);
    case_uc2i(&s);
    REQUIRE(s.vi[16]==0 && s.vi[17]==0 && s.vi[18]==0x3fbfbfbfu && s.vi[19]==0x7fffffffu);
    s.v[0]=1; s.v[1]=2; s.v[2]=3; s.v[3]=4; case_bfy1(&s);
    REQUIRE(s.v[0]==3 && s.v[1]==-1 && s.v[2]==7 && s.v[3]==-1);
    s.vi[0]=0; s.vi[1]=0x80000000; s.vi[2]=0x7fc00000; s.vi[3]=0xffc00000; case_sgn(&s);
    REQUIRE(s.v[0]==0 && s.v[1]==0 && s.v[2]==1 && s.v[3]==-1);
    for(int i=0;i<16;++i) s.v[i]=(float)i;
    s.v[0]=2; case_mscl(&s);
    REQUIRE(s.v[16]==4);
    for(int i=1;i<16;++i) REQUIRE(s.v[16+i]==2.0f*i);
    s.v[28]=123; s.vfpuCtrl[0]=0x100e4; s.vfpuCtrl[1]=0x20e4; s.vfpuCtrl[2]=0x100;
    case_mscl(&s); REQUIRE(s.v[28]==123 && s.v[29]==0 && s.v[30]==28 && s.v[31]==30);
    s.r[10]=0x11223344; case_bitrev(&s); REQUIRE(s.r[10]==0x22cc4488);
    s.v[0]=1; s.v[1]=2; s.v[2]=-1; s.v[3]=NAN;
    s.v[4]=2; s.v[5]=2; s.v[6]=-2; s.v[7]=0; case_vslt(&s);
    REQUIRE(s.v[8]==1 && s.v[9]==0 && s.v[10]==0 && s.v[11]==0);
    s.v[0]=1; s.v[1]=2; s.v[2]=3; case_fad(&s); REQUIRE(s.v[16]==6);
    s.vfpuCtrl[0]=0; case_fad(&s); REQUIRE(s.v[16]==4);
    REQUIRE(fabsf(sr_vfpu_sin(1.0f)-1.0f)<0.000001f);
    REQUIRE(fabsf(sr_vfpu_rcp(2.0f)-0.5f)<0.000001f);
    /* Pause inside a nested GE CALL, then resume without losing the return stack. */
    uint32_t p=0x08801000, sub=0x08802000;
    MEM_W32(p,0x10080000); MEM_W32(p+4,0x0a802000);
    MEM_W32(p+8,0x01803000); MEM_W32(p+12,0x0f000000); MEM_W32(p+16,0x0c000000);
    MEM_W32(sub,0x01804000); MEM_W32(sub+4,0x0b000000);
    GeListCursor cursor={0}; cursor.pc=p;
    REQUIRE(!ge_resume_list(&cursor,sub+4));
    REQUIRE(cursor.pc==sub+4 && cursor.sp==1 && ge_state_ptr()->vaddr==0x08804000);
    REQUIRE(!ge_resume_list(&cursor,(sub+4)|0x40000000));
    REQUIRE(ge_resume_list(&cursor,0));
    REQUIRE(cursor.sp==0 && ge_state_ptr()->vaddr==0x08803000);
    /* A queued list must not run past its producer's stall. */
    uint32_t id=syscall4(&s,0xab49e76a,p,p,0xffffffffu,0);
    REQUIRE(syscall4(&s,0x03444eb4,id,1,0,0)==3);
    REQUIRE(syscall4(&s,0xe0d68148,id,0,0,0)==0);
    REQUIRE(syscall4(&s,0x03444eb4,id,1,0,0)==0);
    /* SIGNAL and FINISH callbacks receive command tokens, not queue IDs. */
    sr_register(0x08807000,signal_callback); sr_register(0x08807100,finish_callback);
    uint32_t cb=0x08807800;
    MEM_W32(cb,0x08807000); MEM_W32(cb+4,0x12345678);
    MEM_W32(cb+8,0x08807100); MEM_W32(cb+12,0x87654321);
    uint32_t cbid=syscall4(&s,0xa4fc06a4,cb,0,0,0);
    MEM_W32(p,0x0e01002a); MEM_W32(p+4,0x0c000000);
    MEM_W32(p+8,0x0f00002b); MEM_W32(p+12,0x0c000000);
    id=syscall4(&s,0xab49e76a,p,0,cbid,0);
    REQUIRE(syscall4(&s,0x03444eb4,id,1,0,0)==0);
    REQUIRE(signals==1 && finishes==1 && signal_token==42 && finish_token==43);
    REQUIRE(signal_argument==0x12345678 && finish_argument==0x87654321);
    /* Thread status returns real attributes, stack, name and current priority. */
    uint32_t name=0x08805000,out=0x08806000;
    memcpy(SR_HOST(name),"worker",7);
    s.r[8]=0x80000000u;
    uint32_t uid=syscall4(&s,0x446d8de6,name,0x08809000,41,0x8000);
    sched_set_priority(uid,23); MEM_W32(out,108);
    REQUIRE(sh_thread_info(uid,out)==0);
    REQUIRE(!strcmp((char *)SR_HOST(out+4),"worker"));
    REQUIRE(MEM_R32(out+36)==0x80000000u && MEM_R32(out+44)==0x08809000);
    REQUIRE(MEM_R32(out+52)==0x8000 && MEM_R32(out+60)==41 && MEM_R32(out+64)==23);
    uint32_t free_stack=syscall4(&s,0x52089ca1,uid,0,0,0);
    REQUIRE(free_stack>0x7000 && free_stack<0x8000);
    MEM_W32(MEM_R32(out+48)+128,0);
    REQUIRE(syscall4(&s,0x52089ca1,uid,0,0,0)==112);
    REQUIRE(syscall4(&s,0x9944f31f,uid,0,0,0)==0x800201a2u);
    sched_start_thread(uid,0,0);
    REQUIRE(syscall4(&s,0x9944f31f,uid,0,0,0)==0);
    MEM_W32(out,108); REQUIRE(sh_thread_info(uid,out)==0 && MEM_R32(out+40)==8);
    REQUIRE(syscall4(&s,0x9944f31f,uid,0,0,0)==0x800201a3u);
    REQUIRE(syscall4(&s,0x75156e8f,uid,0,0,0)==0);
    REQUIRE(syscall4(&s,0x75156e8f,uid,0,0,0)==0x800201a5u);
    REQUIRE(syscall4(&s,0x9944f31f,0xffffffffu,0,0,0)==0x80020198u);
    /* Native module state rejects double loads and absent dependencies. */
    REQUIRE(syscall4(&s,0x2a2b3de0,0x302,0,0,0)==0x8002013cu);
    REQUIRE(syscall4(&s,0x2a2b3de0,0x301,0,0,0)==0);
    REQUIRE(syscall4(&s,0x2a2b3de0,0x301,0,0,0)==0x80111102u);
    REQUIRE(syscall4(&s,0xe49bfe92,0x301,0,0,0)==0);
    REQUIRE(syscall4(&s,0xe49bfe92,0x301,0,0,0)==0x80111103u);
    REQUIRE(syscall4(&s,0xebd177d6,333,333,166,0)==0);
    REQUIRE(syscall4(&s,0xfdb5bfe9,0,0,0,0)==333);
    REQUIRE(syscall4(&s,0xebd177d6,333,334,166,0)==0x800001feu);
    REQUIRE(syscall4(&s,0xe1619d7c,3000007,0,out,out+4)==0);
    REQUIRE(MEM_R32(out)==3 && MEM_R32(out+4)==7);
    uint32_t mutex=syscall4(&s,0xb7d098c6,name,0x200,0,0);
    REQUIRE(syscall4(&s,0xb011b11f,mutex,2,0,0)==0);
    REQUIRE(syscall4(&s,0x0ddcd2c9,mutex,1,0,0)==0);
    REQUIRE(syscall4(&s,0x6b30100f,mutex,4,0,0)==0x800201c7u);
    REQUIRE(syscall4(&s,0x6b30100f,mutex,3,0,0)==0);
    REQUIRE(syscall4(&s,0x6b30100f,mutex,1,0,0)==0x800201c5u);
    REQUIRE(syscall4(&s,0xf8170fbe,mutex,0,0,0)==0);
    REQUIRE(syscall4(&s,0xb011b11f,mutex,1,0,0)==0x800201c3u);
    memcpy(SR_HOST(name),"disc0:/PSP_GAME/USRDIR/",23);
    uint32_t dir=syscall4(&s,0xb29ddf9c,name,0,0,0), files=0;
    REQUIRE((dir&0xfffffff0)==0x60000000u);
    MEM_W32(out+0x158,0xcafebabe);
    while (syscall4(&s,0xe3eb004c,dir,out,0,0)==1) {
        REQUIRE(MEM_R32(out+4)==0x20 && MEM_R32(out+8)>0 && MEM_R32(out+0x40)>=0x1000);
        REQUIRE(MEM_R32(out+0x158)==0xcafebabe);
        REQUIRE(++files<=2);
    }
    REQUIRE(files==2 && syscall4(&s,0xeb092469,dir,0,0,0)==0);
    puts("GE stalls/CALL stack, queues, thread status, modules, clocks, mutexes, directories: OK");
    return 0;
}
