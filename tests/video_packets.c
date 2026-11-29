#include <assert.h>
#include "../tools/psp-recompilation-project/src/rt/h264_mf.c"
int main(void) {
    /* Delimiters and slice data split at every possible byte boundary. */
    uint8_t stream[]={0,0,0,1,9,0x10,0,0,1,5,7,8,9,10,0,0,1,9,0x30,0,0,1,1,42,43,0,0,0,1,9,0x30};
    for(unsigned step=1;step<=sizeof(stream);++step) {
        Dec d={0};
        for(unsigned p=0;p<sizeof(stream);) {
            unsigned n=sizeof(stream)-p;if(n>step)n=step;
            es_append(&d,stream+p,n,90000);p+=n;
        }
        assert(d.nCk==2 && d.ck[0].off==0 && d.ck[0].len==14);
        assert(d.ck[1].off==14 && d.ck[1].len==11 && d.auStart==25);
        assert(!memcmp(d.es,stream,sizeof(stream)));
        free(d.es);free(d.ck);
    }
    /* Consuming the final queued AU used to index ck[nCk] out of bounds. */
    Dec d={0};d.esLen=(1u<<20)+32;d.esCap=d.esLen;d.es=malloc(d.esLen);
    memset(d.es,77,d.esLen);d.nCk=d.curCk=d.capCk=1;d.ck=calloc(1,sizeof(EsChunk));
    d.auStart=1u<<20;d.scanPos=d.esLen-3;es_compact(&d);
    assert(d.esLen==32 && d.auStart==0 && d.scanPos==29 && d.nCk==0);
    free(d.es);free(d.ck);
    puts("H264 access units: arbitrary packet splits and FIFO compaction: OK");return 0;
}
