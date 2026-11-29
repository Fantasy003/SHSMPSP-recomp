#include "recomp.h"
#include <stdio.h>
#include <string.h>
uint32_t sr_savedata_execute(uint32_t);
#define REQUIRE(x) do { if(!(x)) { fprintf(stderr,"Memory Stick failure line %d\n",__LINE__);return 1; } }while(0)
static uint32_t query(CpuState *s,uint32_t cmd,uint32_t arg,uint32_t arglen,uint32_t out,uint32_t outlen) {
    s->r[4]=0x08801000;s->r[5]=cmd;s->r[6]=arg;s->r[7]=arglen;
    MEM_W32(s->r[29]+16,out);MEM_W32(s->r[29]+20,outlen);
    sr_syscall(s,0x54f5fb11);return s->r[2];
}
int main(void) {
    sr_mem_init();CpuState s={0};s.r[29]=0x089ff000;
    strcpy((char*)SR_HOST(0x08801000),"mscmhc0:");
    REQUIRE(query(&s,0x02025801,0,0,0x08802000,4)==0 && MEM_R32(0x08802000)==4);
    REQUIRE(query(&s,0x02025806,0,0,0x08802000,4)==0 && MEM_R32(0x08802000)==1);
    REQUIRE(query(&s,0x02025806,0,0,0x08802000,0)==0x80220081u);
    strcpy((char*)SR_HOST(0x08801000),"fatms0:");
    REQUIRE(query(&s,0x02425823,0,0,0x08802000,0)==0 && MEM_R32(0x08802000)==1);
    REQUIRE(query(&s,0x02425824,0,0,0x08802000,4)==0 && MEM_R32(0x08802000)==0);
    MEM_W32(0x08803000,0x08802000);
    REQUIRE(query(&s,0x02425818,0x08803000,4,0,0)==0);
    REQUIRE(MEM_R32(0x08802000)==0x4000 && MEM_R32(0x0880200c)==512 && MEM_R32(0x08802010)==64);
    REQUIRE(query(&s,0x12345678,0,0,0,0)==0x8001b000u);
    strcpy((char*)SR_HOST(0x08801100),"MS callback");
    s.r[4]=0x08801100;s.r[5]=0x08807000;s.r[6]=0;sr_syscall(&s,0xe81caf8f);
    uint32_t cb=s.r[2];MEM_W32(0x08803000,cb);
    REQUIRE(query(&s,0x02415821,0x08803000,4,0,0)==0);
    s.r[4]=cb;sr_syscall(&s,0x2a3d44ff);REQUIRE(s.r[2]==1);
    REQUIRE(query(&s,0x02415822,0x08803000,4,0,0)==0);
    uint32_t p=0x08804000,data=0x08806000;
    memset(SR_HOST(p),0,0x600);
    strcpy((char*)SR_HOST(p+0x3c),"ULUS10450");strcpy((char*)SR_HOST(p+0x4c),"TEST");
    strcpy((char*)SR_HOST(p+0x64),"DATA.BIN");strcpy((char*)SR_HOST(p+0x100),"Roundtrip test");
    MEM_W32(p+0x74,data);MEM_W32(p+0x78,128);MEM_W32(p+0x7c,128);MEM_W32(p+0x30,1);
    for(int i=0;i<128;++i)MEM_W8(data+i,i^0x5a);
    REQUIRE(sr_savedata_execute(p)==0);
    memset(SR_HOST(data),0,128);memset(SR_HOST(p+0x100),0,128);MEM_W32(p+0x30,0);
    REQUIRE(sr_savedata_execute(p)==0);
    for(int i=0;i<128;++i)REQUIRE(MEM_R8(data+i)==(i^0x5a));
    REQUIRE(!strcmp((char*)SR_HOST(p+0x100),"Roundtrip test"));
    uint32_t si=0x08808000,entry=0x08808100;
    memset(SR_HOST(si),0,64);memset(SR_HOST(entry),0,24);
    MEM_W32(p+0x30,22);MEM_W32(p+0x5fc,si);MEM_W32(si+4,1);MEM_W32(si+12,entry);
    MEM_W32(entry,448*1024);strcpy((char*)SR_HOST(entry+8),"DATA.BIN");
    memcpy(SR_HOST(si+40),"sentinel",8);
    REQUIRE(sr_savedata_execute(p)==0 && MEM_R32(si+36)==0 && MEM_R32(si+48)==0);
    REQUIRE(!memcmp(SR_HOST(si+40),"sentinel",8));
    MEM_W32(entry,512*1024*1024+448*1024);
    REQUIRE(sr_savedata_execute(p)==0 && MEM_R32(si+36)==448 && MEM_R32(si+48)==448);
    strcpy((char*)SR_HOST(p+0x4c),"NEW");MEM_W32(entry,448*1024);
    REQUIRE(sr_savedata_execute(p)==0x80110327u && MEM_R32(si+36)==0);
    uint32_t files=0x08809000;memset(SR_HOST(files),0,36);MEM_W32(p+0x5f8,files);MEM_W32(p+0x30,12);
    REQUIRE(sr_savedata_execute(p)==0x80110327u);
    MEM_W32(p+0x30,13);MEM_W32(p+0x7c,128);REQUIRE(sr_savedata_execute(p)==0);
    MEM_W32(p+0x30,22);REQUIRE(sr_savedata_execute(p)==0);
    MEM_W32(files,16);MEM_W32(files+4,16);MEM_W32(files+8,16);MEM_W32(p+0x30,12);
    REQUIRE(sr_savedata_execute(p)==0 && MEM_R32(files+12)==1 && MEM_R32(files+16)==0 && MEM_R32(files+20)==1);
    REQUIRE(MEM_R32(p+0x34)==1021);
    strcpy((char*)SR_HOST(p+0x64),"EXTRA.BIN");MEM_W32(p+0x30,17);REQUIRE(sr_savedata_execute(p)==0);
    MEM_W32(p+0x30,12);REQUIRE(sr_savedata_execute(p)==0 && MEM_R32(files+12)==2 && MEM_R32(files+16)==0);
    MEM_W32(p+0x30,18);REQUIRE(sr_savedata_execute(p)==0);
    MEM_W32(p+0x30,12);REQUIRE(sr_savedata_execute(p)==0 && MEM_R32(files+12)==1 && MEM_R32(files+16)==1);
    strcpy((char*)SR_HOST(p+0x4c),"TEST");
    REQUIRE(sr_savedata_execute(p)==0 && MEM_R32(files+12)==0 && MEM_R32(files+16)==1);
    puts("Memory Stick: detection, capacity, callbacks and persistent save/load: OK");return 0;
}
