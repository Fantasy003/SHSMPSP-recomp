/* Inspect real decoder output independently from GE textures and guest execution. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
int sr_h264_create(void);
void sr_h264_feed(int,const uint8_t*,uint32_t);
int sr_h264_frame(int,int,uint8_t*,int,int);
void sr_h264_destroy(int);
int main(int argc,char **argv) {
    if(argc!=3) return 2;
    FILE *f=fopen(argv[1],"rb"); if(!f)return 3;
    fseek(f,0,SEEK_END); long n=ftell(f); rewind(f);
    uint8_t *data=malloc(n),*pixels=calloc(512*272,4);
    if(!data||!pixels||fread(data,1,n,f)!=(size_t)n)return 4;
    fclose(f);
    uint32_t offset=((uint32_t)data[8]<<24)|((uint32_t)data[9]<<16)|((uint32_t)data[10]<<8)|data[11];
    if(offset>=(uint32_t)n)return 5;
    int id=sr_h264_create(); if(id<0)return 6;
    sr_h264_feed(id,data+offset,(uint32_t)n-offset);
    for(int frame=0;frame<120;++frame) {
        if(sr_h264_frame(id,1,pixels,512,3)<=0)break;
        if(frame==0||frame==30||frame==90) {
            char path[1024];snprintf(path,sizeof(path),"%s-%d.ppm",argv[2],frame);
            f=fopen(path,"wb");if(!f)return 7;
            fprintf(f,"P6\n480 272\n255\n");
            for(int y=0;y<272;++y)for(int x=0;x<480;++x)fwrite(pixels+(y*512+x)*4,1,3,f);
            fclose(f);
        }
    }
    sr_h264_destroy(id);free(data);free(pixels);return 0;
}
