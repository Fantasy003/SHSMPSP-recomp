/* Exercise the runtime's actual VAG decoder and pitch mixer directly. */
#include "../tools/psp-recompilation-project/src/rt/hle.c"
#define CHECK(x) do{if(!(x)){fprintf(stderr,"SAS test failed line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static int source[84];
int main(int argc,char **argv) {
    sr_mem_init();uint32_t address=0x08800000,out=address+0x100000;
    if(argc==3) {
        FILE *f=fopen(argv[1],"rb");CHECK(f);fseek(f,0,SEEK_END);unsigned size=ftell(f);rewind(f);
        CHECK(size<0x100000 && fread(SR_HOST(address),1,size,f)==size);fclose(f);
        SasVoice v={0};v.vag=address;v.vag_size=size;v.loop_start=-1;
        f=fopen(argv[2],"wb");CHECK(f);
        for(unsigned i=0;i<size/16;i++){if(!sas_vag_block(&v))break;fwrite(v.buf,2,28,f);}
        fclose(f);return 0;
    }
    for(int block=0;block<3;block++) {
        MEM_W8(address+block*16,8);MEM_W8(address+block*16+1,0);
        for(int i=0;i<14;i++)MEM_W8(address+block*16+2+i,((2*i+1)&15)<<4|((2*i)&15));
        for(int i=0;i<28;i++){int nib=i&15;source[block*28+i]=(nib<8?nib:nib-16)*16;}
    }
    for(int test=0;test<3;test++) {
        int pitch=(int[]){1486,4096,6144}[test];
        memset(s_sasv,0,sizeof(s_sasv));SasVoice *v=&s_sasv[0];
        v->on=1;v->vag=address;v->vag_size=48;v->loop_start=-1;v->pitch=pitch;v->voll=v->volr=0x1000;
        s_sas_grain=64;unsigned time=0;
        for(int grain=0;grain<6;grain++) {
            sas_mix(out,0);
            for(int i=0;i<64;i++,time+=pitch) {
                unsigned index=time>>12,fraction=time&4095;int expected=0;
                if(index<84) {
                    int next=source[index<83?index+1:index];
                    expected=source[index]-(((source[index]-next)*(int)fraction)>>12);
                }
                int actual=(int16_t)MEM_R16(out+i*4);
                if(actual!=expected){fprintf(stderr,"pitch=%d sample=%d.%u actual=%d expected=%d\n",pitch,index,fraction,actual,expected);return 2;}
                CHECK((int16_t)MEM_R16(out+i*4+2)==actual);
            }
        }
    }
    /* Loop markers do not enable looping unless SetVoice requested it. */
    MEM_W8(address+1,6);MEM_W8(address+16+1,3);
    SasVoice loop={0};loop.vag=address;loop.vag_size=32;loop.loop_start=-1;
    CHECK(sas_vag_block(&loop) && sas_vag_block(&loop));CHECK(!sas_vag_block(&loop));
    memset(&loop,0,sizeof(loop));loop.vag=address;loop.vag_size=32;loop.loop_start=-1;loop.loop_enabled=1;
    CHECK(sas_vag_block(&loop) && sas_vag_block(&loop) && sas_vag_block(&loop));
    /* CoreWithMix scales pre-existing input independently of the voices. */
    memset(s_sasv,0,sizeof(s_sasv));s_sas_grain=64;
    for(int i=0;i<64;i++){MEM_W16(out+i*4,1200);MEM_W16(out+i*4+2,(uint16_t)-2400);}
    sas_mix_volume(out,1,0,0x800);
    for(int i=0;i<64;i++)CHECK(MEM_R16(out+i*4)==0 && (int16_t)MEM_R16(out+i*4+2)==-1200);
    puts("SAS pitch: low/native/high rate, interpolation, ADPCM block crossings, grain continuity and EOF: OK");return 0;
}
