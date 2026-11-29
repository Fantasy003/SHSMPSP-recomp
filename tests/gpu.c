/* Real Vulkan upload/draw/readback regression: guest row stride is not image width. */
#include "recomp.h"
#include "gpu_sdl3vk/ge_gpu.h"
#include "gpu_sdl3vk/sdl3vk.h"
#include "ge_shared.h"
#include "../src/video_options.h"
#include "../src/movie_hd.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
static uint16_t pattern(int x,int y) { return (uint16_t)(((y&31)<<11)|((x&63)<<5)|((x+y)&31)); }
int main(void) {
    sr_mem_init();
    for(int y=0;y<272;++y) for(int x=0;x<1024;++x) MEM_W16(0x04000000+(y*1024+x)*2,pattern(x,y));
    gui_init("Vulkan stride regression");
    Sdl3VkInfo vk;
    if(!sdl3vk_get_vk(&vk)) return 2;
    uint32_t vertex=0x08809000,pc=0x08808000;
    struct { uint32_t color; float x,y,z; } vertices[2]={{0xffffffff,13,200,0},{0xffffffff,14,201,0}};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    uint32_t commands[]={0x10080000,0x01809000,0x1280019c,
                         0x9c000000,0x9d040400,0x9e100000,0x9f040400,0xd2000000,
                         0x04060002,0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),commands,sizeof(commands));
    ge_run_list(pc);
    gui_present(0x04000000,0,1024);
    for(int y=0;y<272;++y) for(int x=0;x<480;++x) {
        if(x==13 && y==200) {
            if(MEM_R16(0x04000000+(y*1024+x)*2)!=0xffff) { fputs("GPU did not draw into the expected guest row\n",stderr); return 5; }
            continue;
        }
        uint16_t got=MEM_R16(0x04000000+(y*1024+x)*2);
        if(got!=pattern(x,y)) { fprintf(stderr,"GPU roundtrip mismatch x=%d y=%d got=%04x expected=%04x\n",x,y,got,pattern(x,y)); return 3; }
    }
    if(MEM_R16(0x04000000+(200*1024+700)*2)!=pattern(700,200)) return 4;
    /* Draw into and present the second display region in the same GE surface. */
    vertices[0].x=493; vertices[1].x=494;
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    uint32_t wide_commands[]={0x01809000,0xd5043fbf,0x04060002,0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),wide_commands,sizeof(wide_commands));
    ge_run_list(pc);
    if(gegpu_present(0x040003c0,0,1024)<0) { fputs("Second display region fell back to CPU\n",stderr); return 6; }
    if(MEM_R16(0x04000000+(200*1024+493)*2)!=0xffff) { fputs("Right region was clipped\n",stderr); return 7; }
    /* A small glyph update can lie between every old sparse texture-hash probe. */
    GeState *g=ge_state_ptr();g->tex_enable=1;g->tex_addr=0x08810000;
    g->tex_w=g->tex_h=g->tex_bufw=256;g->tex_fmt=3;g->tex_swizzle=0;
    g->tex_func=0x103;g->tex_filter=0;g->tex_wrap=0;
    for(int i=0;i<256*256;++i)MEM_W32(0x08810000+i*4,0xff000000);
    struct { float u,v;uint32_t color;float x,y,z; } glyph[2]={
        {5,5,0xffffffff,25,200,0},{5,5,0xffffffff,26,201,0}};
    memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    uint32_t glyph_commands[]={0x01809000,0x1280019f,0xcb000000,0x04060002,0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),glyph_commands,sizeof(glyph_commands));ge_run_list(pc);
    MEM_W32(0x08810000+(5*256+5)*4,0xffffffff);
    glyph[0].x=26;glyph[1].x=27;memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    ge_run_list(pc);gui_present(0x04000000,0,1024);
    if(MEM_R16(0x04000000+(200*1024+25)*2)!=0)return 9;
    if(MEM_R16(0x04000000+(200*1024+26)*2)!=0xffff) { fputs("Updated glyph remained stale in Vulkan cache\n",stderr);return 10; }
    /* A whole-cache writeback must order queued work and refresh RAM textures
     * without replacing GPU-rendered color contents with stale guest bytes. */
    MEM_W32(0x08810000+(5*256+5)*4,0xff0000ff);
    CpuState cpu={0};sr_syscall(&cpu,0xb435dec5);
    glyph[0].x=27;glyph[1].x=28;memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    uint32_t cache_commands[]={0x01809000,0x04060002,0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),cache_commands,sizeof(cache_commands));ge_run_list(pc);
    gui_present(0x04000000,0,1024);
    if(MEM_R16(0x04000000+(200*1024+26)*2)!=0xffff ||
       MEM_R16(0x04000000+(200*1024+27)*2)!=0x001f) {
        fputs("Whole-cache barrier damaged the render target or left stale texture pixels\n",stderr);return 11;
    }
    /* A CPU pixel write followed by a whole-cache writeback must refresh a cached
     * surface, while the earlier test preserves GPU-only content. */
    MEM_W16(0x04000000+(100*1024+80)*2,0x07e0);
    sr_syscall(&cpu,0xb435dec5);
    glyph[0].x=28;glyph[1].x=29;memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    ge_run_list(pc);gui_present(0x04000000,0,1024);
    if(MEM_R16(0x04000000+(100*1024+80)*2)!=0x07e0) {
        fputs("Whole-cache writeback ignored a CPU-updated framebuffer pixel\n",stderr);return 12;
    }
    glyph[0].x=29;glyph[1].x=30;memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    ge_run_list(pc);sr_syscall(&cpu,0xb435dec5);gui_present(0x04000000,0,1024);
    if(MEM_R16(0x04000000+(200*1024+29)*2)!=0x001f) {
        fputs("Whole-cache writeback discarded a GPU-only pixel update\n",stderr);return 13;
    }
    /* CPU writes can coexist with GPU pixels which have never reached guest RAM. */
    glyph[0].x=30;glyph[1].x=31;memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    ge_run_list(pc);
    MEM_W16(0x04000000+(100*1024+81)*2,0x07e0);
    sr_syscall(&cpu,0xb435dec5);gui_present(0x04000000,0,1024);
    if(MEM_R16(0x04000000+(200*1024+30)*2)!=0x001f ||
       MEM_R16(0x04000000+(100*1024+81)*2)!=0x07e0) {
        fputs("Mixed CPU/GPU writes lost pixels at whole-cache writeback\n",stderr);return 17;
    }
    /* Cache maintenance over a VRAM range may cover old CPU bytes while
     * the current frame lives only on the GPU. */
    const uint32_t cpu_pixel=0x04000000+(100*1024+82)*2;
    glyph[0].x=31;glyph[1].x=32;memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    ge_run_list(pc);
    cpu.r[4]=cpu_pixel;cpu.r[5]=2;
    sr_syscall(&cpu,0x3ee30821);
    if(gegpu_present(0x04000000,0,1024)<0 ||
       MEM_R16(0x04000000+(200*1024+31)*2)!=0x001f) {
        fputs("Unchanged cache range discarded the GPU frame\n",stderr);return 33;
    }
    glyph[0].x=32;glyph[1].x=33;memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    ge_run_list(pc);
    MEM_W16(cpu_pixel,0x07e0);
    sr_syscall(&cpu,0x34b9fa9e);
    glyph[0].x=33;glyph[1].x=34;memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    ge_run_list(pc);gui_present(0x04000000,0,1024);
    if(MEM_R16(cpu_pixel)!=0x07e0 ||
       MEM_R16(0x04000000+(200*1024+32)*2)!=0x001f) {
        fputs("Ranged writeback lost CPU edits or GPU-only pixels\n",stderr);return 34;
    }
    if(getenv("SH_GPU_BENCH")) {
        g->clut_addr=0x04000000;
        Uint64 start=SDL_GetPerformanceCounter();
        for(int i=0;i<128;i++){ge_run_list(pc);gegpu_flush("loadclut");}
        double ms=(double)(SDL_GetPerformanceCounter()-start)*1000/SDL_GetPerformanceFrequency();
        printf("readback benchmark: %.3f ms total, %.3f ms/readback\n",ms,ms/128);
    }
    sdl3vk_buttons();
    SDL_Event tap; memset(&tap,0,sizeof(tap)); tap.type=SDL_EVENT_KEY_DOWN; tap.key.scancode=SDL_SCANCODE_E;
    SDL_PushEvent(&tap);
    tap.type=SDL_EVENT_KEY_UP; SDL_PushEvent(&tap);
    gegpu_present(0x04000000,0,1024);
    uint32_t first=sdl3vk_buttons(),second=sdl3vk_buttons();
    int focused=SDL_GetKeyboardFocus()!=NULL;
    if((focused && !(first&0x4000)) || (!focused && (first&0x4000)) || (second&0x4000)) {
        fprintf(stderr,"tap first=%x second=%x focus=%p\n",first,second,(void*)SDL_GetKeyboardFocus());
        fputs("Short keyboard tap was lost or repeated\n",stderr); return 8;
    }
    /* An offscreen surface can start inside an older surface's VRAM range.
     * Sampling it must select that exact surface, not the stale broader one. */
    g->fbp=0x04010000;g->fbw=512;g->tex_enable=0;
    vertices[0]=(typeof(vertices[0])){0xff00ff00,0,0,0};
    vertices[1]=(typeof(vertices[0])){0xff00ff00,1,1,0};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    uint32_t offscreen[]={0x01809000,0x1280019c,0x04060002,0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),offscreen,sizeof(offscreen));ge_run_list(pc);gegpu_flush("test-submit");
    g->fbp=0x04090000;g->fbw=512;g->tex_enable=1;g->tex_addr=0x04010000;
    g->tex_fmt=0;g->tex_bufw=512;g->tex_w=g->tex_h=1;g->tex_swizzle=0;
    glyph[0]=(typeof(glyph[0])){0,0,0xffffffff,10,10,0};
    glyph[1]=(typeof(glyph[0])){0,0,0xffffffff,11,11,0};
    memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    uint32_t sample_surface[]={0x01809000,0x1280019f,0xcb000000,0x04060002,0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),sample_surface,sizeof(sample_surface));ge_run_list(pc);
    g->clut_addr=0x04090000;gegpu_flush("loadclut");
    if(MEM_R16(0x04090000+(10*512+10)*2)!=0x07e0) {
        fputs("Overlapping RTT lookup sampled an older surface\n",stderr);return 14;
    }
    /* Phone/effect canvases use 512 rows, independently of the 272-row display. */
    g->fbp=0x04040000;g->fbw=512;g->fbfmt=3;g->tex_enable=0;g->scis_y2=511;
    MEM_W32(g->fbp+(400*512+16)*4,0x40000000);
    vertices[0]=(typeof(vertices[0])){0xff0000ff,16,400,0};
    vertices[1]=(typeof(vertices[0])){0xff0000ff,17,401,0};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    memcpy(SR_HOST(pc),offscreen,sizeof(offscreen));ge_run_list(pc);
    MEM_W32(g->fbp+(450*512+100)*4,0xff123456);
    g->clut_addr=g->fbp;gegpu_flush("loadclut");
    if(MEM_R32(g->fbp+(400*512+16)*4)!=0x400000ff) {
        fputs("Offscreen canvas did not retain color and stencil below the display height\n",stderr);return 15;
    }
    if(MEM_R32(g->fbp+(450*512+100)*4)!=0xff123456) {
        fputs("Readback overwrote an untouched part of an overlapping surface\n",stderr);return 18;
    }
    g->fbp=0x04000000;g->fbw=1024;g->fbfmt=0;g->tex_enable=1;
    g->tex_addr=0x04040000;g->tex_fmt=3;g->tex_bufw=512;g->tex_w=g->tex_h=512;
    glyph[0]=(typeof(glyph[0])){16,400,0xffffffff,35,200,0};
    glyph[1]=(typeof(glyph[0])){16,400,0xffffffff,36,201,0};
    memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    memcpy(SR_HOST(pc),sample_surface,sizeof(sample_surface));ge_run_list(pc);
    g->clut_addr=g->fbp;gegpu_flush("loadclut");
    if(MEM_R16(g->fbp+(200*1024+35)*2)!=0x001f) {
        fputs("Bottom of a 512-row RTT canvas sampled incorrectly\n",stderr);return 16;
    }
    puts("Vulkan: 512-row offscreen draw/readback/sampling: OK");
    /* A surface near the end of eDRAM cannot materialize rows beyond its 2 MiB. */
    memset(SR_HOST(0x04200000),0x5a,64);
    g->fbp=0x041ffc00;g->fbw=512;g->fbfmt=3;g->tex_enable=0;
    MEM_W32(g->fbp,0x11000000);
    vertices[0]=(typeof(vertices[0])){0xff00ff00,0,0,0};
    vertices[1]=(typeof(vertices[0])){0xff00ff00,1,1,0};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    memcpy(SR_HOST(pc),offscreen,sizeof(offscreen));ge_run_list(pc);
    g->clut_addr=g->fbp;gegpu_flush("loadclut");
    if(MEM_R32(g->fbp)!=0x1100ff00)return 19;
    for(int i=0;i<64;i++)if(SR_HOST(0x04200000)[i]!=0x5a) {
        fputs("Readback wrote past the end of guest eDRAM\n",stderr);return 20;
    }
    /* GE ALWAYS/REPLACE changes stencil, while RGB uses the fragment's alpha. */
    vertices[0].color=vertices[1].color=0x400000ff;
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    uint32_t stencil_commands[]={0x01809000,0x1280019c,0x24000001,0xdcff9001,
        0xdd020202,0x21000001,0xdf000032,0x04060002,0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),stencil_commands,sizeof(stencil_commands));ge_run_list(pc);
    gegpu_flush("loadclut");
    if(MEM_R32(g->fbp)!=0x9000bf40) {
        fprintf(stderr,"Stencil replacement or RGB blending was wrong: %08x\n",MEM_R32(g->fbp));return 21;
    }
    stencil_commands[4]=0xdd010101; /* ZERO */
    stencil_commands[5]=0x21000000; /* no RGB blend */
    memcpy(SR_HOST(pc),stencil_commands,sizeof(stencil_commands));ge_run_list(pc);
    gegpu_flush("loadclut");
    if(MEM_R32(g->fbp)!=0x000000ff) {
        fputs("Stencil zero did not preserve source RGB\n",stderr);return 22;
    }
    puts("Vulkan: stencil preservation, replacement, zero, and independent RGB blending: OK");
    /* The flashlight uses bit 0 and bit 7 of the same stencil byte. */
    vertices[0]=(typeof(vertices[0])){0x800000ff,0,0,32768};
    vertices[1]=(typeof(vertices[0])){0x800000ff,2,1,32768};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    uint32_t clear_stencil[]={0x01809000,0xd3000701,0x04060002,0xd3000000,0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),clear_stencil,sizeof(clear_stencil));ge_run_list(pc);
    vertices[1].x=1;
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    uint32_t set_low_bit[]={0x01809000,0x24000001,0xdc010101,0xdd020202,0xe8ffffff,
        0xe90000fe,0x04060002,0x0f000000,0x0c000000};
    /* Submit the clear before reusing the vertex buffer, exactly as the game does. */
    memcpy(SR_HOST(pc),set_low_bit,sizeof(set_low_bit));ge_run_list(pc);
    vertices[0].color=vertices[1].color=0x1000ff00;
    vertices[1].x=2;
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    uint32_t draw_masked[]={0x01809000,0xdc818102,0xdd000000,0xe8000000,0xe9000000,
        0x04060002,0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),draw_masked,sizeof(draw_masked));ge_run_list(pc);
    gegpu_flush("loadclut");
    if(MEM_R32(g->fbp)!=0x8100ff00 || MEM_R32(g->fbp+4)!=0x800000ff) {
        fprintf(stderr,"Masked stencil comparison: %08x %08x\n",MEM_R32(g->fbp),MEM_R32(g->fbp+4));
        return 23;
    }
    uint32_t depth_mask[]={0x01809000,0xdc808001,0xdd010202,0xe8ffffff,0xe900007f,
        0x23000001,0xde000006,0xe7000001,0x04060002,0x0f000000,0x0c000000};
    vertices[0].z=vertices[1].z=50000;
    vertices[1].x=1;
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    memcpy(SR_HOST(pc),depth_mask,sizeof(depth_mask));ge_run_list(pc);
    gegpu_flush("loadclut");
    if(MEM_R32(g->fbp)!=0x0100ff00) {
        fprintf(stderr,"Depth pass stencil mask: %08x\n",MEM_R32(g->fbp));return 24;
    }
    vertices[0].z=vertices[1].z=10000;
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));ge_run_list(pc);
    gegpu_flush("loadclut");
    if(MEM_R32(g->fbp)!=0x8100ff00) {
        fprintf(stderr,"Depth fail stencil mask: %08x\n",MEM_R32(g->fbp));return 25;
    }
    puts("Vulkan: flashlight stencil mask preserves adjacent bits and honors depth pass/fail: OK");
    /* The color address can stay fixed while GE switches to another depth buffer. */
    uint32_t original_depth = g->zbp;
    g->zbp = 0x04180000;
    vertices[0].z=vertices[1].z=0;
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    clear_stencil[1]=0xd3000401; /* clear only the new depth buffer */
    memcpy(SR_HOST(pc),clear_stencil,sizeof(clear_stencil));ge_run_list(pc);
    g->zbp = original_depth;
    vertices[0].z=vertices[1].z=20000;
    vertices[0].color=vertices[1].color=0xffffffff;
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    uint32_t depth_swap[]={0x01809000,0x24000000,0xe8000000,0xe9000000,0x04060002,0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),depth_swap,sizeof(depth_swap));ge_run_list(pc);
    gegpu_flush("loadclut");
    if(MEM_R32(g->fbp)!=0x8100ff00) {
        fputs("Depth attachment was changed while clearing a different buffer\n",stderr);return 26;
    }
    g->zbp = 0x04180000;
    ge_run_list(pc);gegpu_flush("loadclut");
    if(MEM_R32(g->fbp)!=0x81ffffff) {
        fputs("New depth attachment was not selected for the same color surface\n",stderr);return 27;
    }
    puts("Vulkan: depth buffer switches independently of the color surface: OK");
    /* Postprocessing reinterprets 32-bit pixels as palette indices. Updating
     * only the high byte or palette must invalidate the decoded texture. */
    g->fbp=0x04000000;g->fbw=1024;g->fbfmt=0;g->ztest_enable=0;
    g->tex_enable=1;g->tex_fmt=7;g->tex_addr=0x088f0000;
    g->tex_w=g->tex_h=g->tex_bufw=1;
    g->clut_addr=0x088f0400;g->clut_fmt=0x0000ff63; /* RGBA8888, shift 24 */
    MEM_W32(g->clut_addr+2*4,0xff00ff00);
    MEM_W32(g->clut_addr+3*4,0xff0000ff);
    MEM_W32(g->tex_addr,0x02000000);
    uint32_t load_palette[]={0xc4000020,0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),load_palette,sizeof(load_palette));ge_run_list(pc);
    glyph[0]=(typeof(glyph[0])){0,0,0xffffffff,40,200,0};
    glyph[1]=(typeof(glyph[1])){0,0,0xffffffff,41,201,0};
    memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    memcpy(SR_HOST(pc),sample_surface,sizeof(sample_surface));ge_run_list(pc);
    MEM_W32(g->tex_addr,0x03000000);
    glyph[0].x++;glyph[1].x++;memcpy(SR_HOST(vertex),glyph,sizeof(glyph));ge_run_list(pc);
    MEM_W32(g->clut_addr+3*4,0xffff0000);
    memcpy(SR_HOST(pc),load_palette,sizeof(load_palette));ge_run_list(pc);
    glyph[0].x++;glyph[1].x++;memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    memcpy(SR_HOST(pc),sample_surface,sizeof(sample_surface));ge_run_list(pc);
    g->tex_fmt=6;g->clut_fmt=0x0000ff23; /* shift 8 */
    MEM_W16(g->tex_addr,0x0200);
    glyph[0].x++;glyph[1].x++;memcpy(SR_HOST(vertex),glyph,sizeof(glyph));ge_run_list(pc);
    g->clut_addr=g->fbp;gegpu_flush("loadclut");
    uint32_t paletted_row=g->fbp+(200*1024+40)*2;
    if(MEM_R16(paletted_row)!=0x07e0 || MEM_R16(paletted_row+2)!=0x001f ||
       MEM_R16(paletted_row+4)!=0xf800 || MEM_R16(paletted_row+6)!=0x07e0) {
        fputs("CLUT16/32 decoding or cache refresh failed\n",stderr);return 28;
    }
    puts("Vulkan: CLUT16/32 high-byte indices and palette updates: OK");
    /* The doorway draws color and depth while setting only stencil bit 6.
     * The following multiply pass must affect that geometry alone. */
    g->fbp=0x041ffc00;g->fbw=512;g->fbfmt=3;g->tex_enable=0;
    vertices[0]=(typeof(vertices[0])){0x81000000,0,0,32768};
    vertices[1]=(typeof(vertices[1])){0x81000000,2,1,32768};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    uint32_t clear_portal[]={0x1280019c,0x01809000,0xd3000701,0x04060002,0xd3000000,0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),clear_portal,sizeof(clear_portal));ge_run_list(pc);
    uint32_t portal_geometry[]={0x01809000,0x24000001,0xdc404001,0xdd020000,0xe90000bf,
        0x23000001,0xde000007,0xe7000000,0x04060002,0x0f000000,0x0c000000};
    vertices[0]=(typeof(vertices[0])){0xff0000ff,0,0,50000};
    vertices[1]=(typeof(vertices[1])){0xff0000ff,1,1,50000};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    memcpy(SR_HOST(pc),portal_geometry,sizeof(portal_geometry));ge_run_list(pc);
    vertices[0]=(typeof(vertices[0])){0xff00ff00,0,0,40000};
    vertices[1]=(typeof(vertices[1])){0xff00ff00,2,1,40000};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    /* This draw overlaps the first; only the second pixel may pass depth. */
    ge_run_list(pc);
    uint32_t portal_shadow[]={0x01809000,0xdc404002,0xdd000000,0xe9000000,0x23000000,
        0x21000001,0xdf0000a0,0xe1000000,0x04060002,0x0f000000,0x0c000000};
    vertices[0].color=vertices[1].color=0xff404040;
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    memcpy(SR_HOST(pc),portal_shadow,sizeof(portal_shadow));ge_run_list(pc);
    g->clut_addr=g->fbp;gegpu_flush("loadclut");
    if(MEM_R32(g->fbp)!=0xc1000040 || MEM_R32(g->fbp+4)!=0xc1004000) {
        fprintf(stderr,"Doorway color/depth/stencil composite: %08x %08x\n",MEM_R32(g->fbp),MEM_R32(g->fbp+4));
        return 29;
    }
    puts("Vulkan: doorway stencil survives depth writes and masks the shadow composite: OK");
    /* The swing apparition blends its noise quad only inside stencil bit 6.
     * Successful pixels also replace the stencil with 0x40. */
    vertices[0]=(typeof(vertices[0])){0x80000000,0,0,0};
    vertices[1]=(typeof(vertices[1])){0x80000000,2,1,0};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    memcpy(SR_HOST(pc),clear_portal,sizeof(clear_portal));ge_run_list(pc);
    vertices[0].color=vertices[1].color=0xc1000000;
    vertices[1].x=1;
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));ge_run_list(pc);
    vertices[0].color=vertices[1].color=0x400000ff;
    vertices[1].x=2;
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    uint32_t ghost_mask[]={0x01809000,0x24000001,0xdc404002,0xdd020000,
        0xe9000000,0x23000000,0x21000001,0xdf00003a,0xe0ffffff,
        0x04060002,0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),ghost_mask,sizeof(ghost_mask));ge_run_list(pc);
    gegpu_flush("loadclut");
    if(MEM_R32(g->fbp)!=0x400000ff || MEM_R32(g->fbp+4)!=0x80000000) {
        fprintf(stderr,"Ghost stencil compare/replace: %08x %08x\n",MEM_R32(g->fbp),MEM_R32(g->fbp+4));
        return 36;
    }
    puts("Vulkan: ghost blend and stencil replacement affect only the silhouette: OK");
    vertices[0].color=vertices[1].color=0x40000000;
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    memcpy(SR_HOST(pc),clear_portal,sizeof(clear_portal));ge_run_list(pc);
    vertices[0].color=vertices[1].color=0x400000ff;
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    ghost_mask[4]=0xe90000ff;  /* preserve stencil so the generation stays the same */
    int old_scissor=g->scis_x2;
    g->scis_x2=0;
    memcpy(SR_HOST(pc),ghost_mask,sizeof(ghost_mask));ge_run_list(pc);
    g->scis_x2=1;ge_run_list(pc);
    g->scis_x2=old_scissor;
    gegpu_flush("loadclut");
    if(MEM_R32(g->fbp)!=0x400000ff || MEM_R32(g->fbp+4)!=0x400000ff) {
        fputs("A wider draw read outside the saved stencil region\n",stderr);return 40;
    }
    /* The flashlight reconstructs RGB565 through two complementary writes.
     * The first writes the lower green bits; the second preserves them.
     * Use an offset scissor to exercise a snapshot of only part of the image. */
    g->fbp=0x04000000;g->fbw=1024;g->fbfmt=0;
    g->scis_x1=48;g->scis_y1=198;
    vertices[0]=(typeof(vertices[0])){0xff000000,50,200,0};
    vertices[1]=(typeof(vertices[1])){0xff000000,51,201,0};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    uint32_t split_rgb[]={0x01809000,0x21000000,0x24000000,0xe8000000,0x04060002,0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),split_rgb,sizeof(split_rgb));ge_run_list(pc);
    vertices[0].color=vertices[1].color=0xff1014a8;
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    split_rgb[3]=0xe8ffe307;
    memcpy(SR_HOST(pc),split_rgb,sizeof(split_rgb));ge_run_list(pc);
    vertices[0].color=vertices[1].color=0xffb0a000;
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    split_rgb[3]=0xe8071fff;
    memcpy(SR_HOST(pc),split_rgb,sizeof(split_rgb));ge_run_list(pc);
    g->clut_addr=g->fbp;gegpu_flush("loadclut");
    uint16_t mixed=MEM_R16(g->fbp+(200*1024+50)*2);
    if(mixed!=0xb5b5) { fprintf(stderr,"Split RGB565 write: %04x\n",mixed);return 30; }
    g->scis_x1=g->scis_y1=0;
    puts("Vulkan: split RGB565 lighting writes preserve the individual green bits: OK");
    /* 32-bit palette indices can come straight from a GPU color target.
     * The guest copy must remain untouched even when filtering across indices. */
    const uint32_t indexed_source = 0x04040000;
    const uint32_t ram_before = MEM_R32(indexed_source);
    g->fbp=indexed_source;g->fbw=512;g->fbfmt=3;g->tex_enable=0;
    uint32_t clear_index[]={0x01809000,0xd3000301,0x04060002,0xd3000000,0x0f000000,0x0c000000};
    vertices[0]=(typeof(vertices[0])){0x02000000,0,0,0};
    vertices[1]=(typeof(vertices[1])){0x02000000,1,1,0};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    memcpy(SR_HOST(pc),clear_index,sizeof(clear_index));ge_run_list(pc);
    vertices[0]=(typeof(vertices[0])){0x03000000,1,0,0};
    vertices[1]=(typeof(vertices[1])){0x03000000,2,1,0};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));ge_run_list(pc);
    g->fbp=0x04000000;g->fbw=1024;g->fbfmt=0;g->mask_rgb=0;
    g->tex_enable=1;g->tex_addr=indexed_source;g->tex_fmt=7;g->tex_func=0x103;
    g->tex_bufw=512;g->tex_w=2;g->tex_h=1;g->tex_filter=0;g->tex_wrap=0x101;
    g->clut_addr=0x088f0400;g->clut_fmt=0x0000ff63;
    memcpy(SR_HOST(pc),load_palette,sizeof(load_palette));ge_run_list(pc);
    glyph[0]=(typeof(glyph[0])){0,0.5f,0xffffffff,60,200,0};
    glyph[1]=(typeof(glyph[1])){0,0.5f,0xffffffff,61,201,0};
    memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    memcpy(SR_HOST(pc),sample_surface,sizeof(sample_surface));ge_run_list(pc);
    g->tex_filter=1;
    glyph[0].u=glyph[1].u=1;glyph[0].x++;glyph[1].x++;
    memcpy(SR_HOST(vertex),glyph,sizeof(glyph));ge_run_list(pc);
    g->clut_addr=g->fbp;gegpu_flush("loadclut");
    uint32_t output=g->fbp+(200*1024+60)*2;
    if(MEM_R16(output)!=0x07e0 || MEM_R16(output+2)!=0x7be0 || MEM_R32(indexed_source)!=ram_before) {
        fprintf(stderr,"GPU CLUT32 sample: nearest=%04x linear=%04x RAM=%08x\n",
            MEM_R16(output),MEM_R16(output+2),MEM_R32(indexed_source));return 31;
    }
    puts("Vulkan: GPU CLUT32 applies the palette before filtering without VRAM readback: OK");

    /* A 1024-pixel RGB565 row is also a 512-index CLUT32 row.
     * Shift across the halfword boundary to test both pixels of each pair. */
    g->fbp=indexed_source;g->fbw=1024;g->fbfmt=0;g->tex_enable=0;g->vtype=0x0080019c;
    memcpy(SR_HOST(pc),clear_index,sizeof(clear_index));
    const uint32_t pair_colors[]={0xff100000,0xff000008,0xff200000,0xff000008};
    for (int x=0;x<4;x++) {
        vertices[0]=(typeof(vertices[0])){pair_colors[x],x,0,0};
        vertices[1]=(typeof(vertices[1])){pair_colors[x],x+1,1,0};
        memcpy(SR_HOST(vertex),vertices,sizeof(vertices));ge_run_list(pc);
    }
    const uint32_t pair_ram_before=MEM_R32(indexed_source);
    g->fbp=0x04000000;g->tex_enable=1;g->tex_filter=0;
    g->clut_addr=0x088f0400;g->clut_fmt=0x0000ff33;
    MEM_W32(g->clut_addr+17*4,0xff00ff00);
    MEM_W32(g->clut_addr+18*4,0xff0000ff);
    memcpy(SR_HOST(pc),load_palette,sizeof(load_palette));ge_run_list(pc);
    glyph[0]=(typeof(glyph[0])){0,0.5f,0xffffffff,62,200,0};
    glyph[1]=(typeof(glyph[0])){0,0.5f,0xffffffff,63,201,0};
    memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    memcpy(SR_HOST(pc),sample_surface,sizeof(sample_surface));ge_run_list(pc);
    g->tex_filter=1;
    glyph[0].u=glyph[1].u=1;glyph[0].x++;glyph[1].x++;
    memcpy(SR_HOST(vertex),glyph,sizeof(glyph));ge_run_list(pc);
    g->clut_addr=g->fbp;gegpu_flush("loadclut");
    if(MEM_R16(output+4)!=0x07e0 || MEM_R16(output+6)!=0x03ef ||
       MEM_R32(indexed_source)!=pair_ram_before) {
        fprintf(stderr,"Paired RGB565 CLUT32 sample: nearest=%04x linear=%04x RAM=%08x\n",
            MEM_R16(output+4),MEM_R16(output+6),MEM_R32(indexed_source));
        g->clut_addr=indexed_source;gegpu_flush("loadclut");
        fprintf(stderr,"RGB565 source words: %08x %08x\n",MEM_R32(indexed_source),MEM_R32(indexed_source+4));
        return 32;
    }
    puts("Vulkan: CLUT32 samples packed pairs of RGB565 pixels without VRAM readback: OK");

    /* The old view covers the exact source address but retains a different
     * picture. A CPU edit outside the old view invalidates only the exact one. */
    const uint32_t exact_source=0x0404c000;
    g->fbp=0x04000000;g->fbw=512;g->fbfmt=3;g->tex_enable=0;g->vtype=0x0080019c;
    vertices[0]=(typeof(vertices[0])){0xff0000ff,0,152,0};
    vertices[1]=(typeof(vertices[1])){0xff0000ff,1,153,0};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    memcpy(SR_HOST(pc),clear_index,sizeof(clear_index));ge_run_list(pc);
    g->fbp=exact_source;
    vertices[0]=(typeof(vertices[0])){0xffff0000,0,0,0};
    vertices[1]=(typeof(vertices[1])){0xffff0000,1,1,0};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));ge_run_list(pc);
    cpu.r[4]=0x04101000;cpu.r[5]=4;
    MEM_W32(cpu.r[4],~MEM_R32(cpu.r[4]));
    sr_syscall(&cpu,0x3ee30821);

    g->fbp=0x04170000;g->fbw=512;g->fbfmt=3;g->tex_enable=1;
    g->tex_addr=exact_source;g->tex_fmt=3;g->tex_bufw=512;
    g->tex_w=g->tex_h=1;g->tex_filter=0;g->tex_func=0x103;
    glyph[0]=(typeof(glyph[0])){0,0,0xffffffff,0,0,0};
    glyph[1]=(typeof(glyph[1])){0,0,0xffffffff,1,1,0};
    memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    memcpy(SR_HOST(pc),sample_surface,sizeof(sample_surface));ge_run_list(pc);
    g->clut_addr=g->fbp;gegpu_flush("loadclut");
    if((MEM_R32(g->fbp)&0x00ffffff)!=0x00ff0000) {
        fprintf(stderr,"Invalid exact texture sampled an older alias: %08x\n",MEM_R32(g->fbp));
        return 35;
    }
    puts("Vulkan: invalidated exact texture reads current VRAM instead of a cached alias: OK");

    /* Switch a framebuffer containing one complete row at the end of eDRAM.
     * An odd RGB565 pixel shares a word with an untouched CPU pixel. */
    const uint32_t reformat_source=0x041ff800;
    MEM_W16(reformat_source,0x001f);
    g->fbp=reformat_source;g->fbw=1024;g->fbfmt=0;g->tex_enable=0;g->vtype=0x0080019c;
    vertices[0]=(typeof(vertices[0])){0xff00ff00,1,0,0};
    vertices[1]=(typeof(vertices[1])){0xff00ff00,2,1,0};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    memcpy(SR_HOST(pc),clear_index,sizeof(clear_index));ge_run_list(pc);
    g->fbw=512;g->fbfmt=3;
    vertices[0].color=vertices[1].color=0xf800001f;
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));ge_run_list(pc);
    if(MEM_R32(reformat_source)!=0x07e0001f) {
        fprintf(stderr,"565 to 8888 lost an adjacent pixel: %08x\n",MEM_R32(reformat_source));return 37;
    }
    g->fbw=1024;g->fbfmt=0;
    vertices[0].x=4;vertices[1].x=5;
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));ge_run_list(pc);
    if(MEM_R32(reformat_source+4)!=0xf800001f) {
        fprintf(stderr,"8888 to 565 did not materialize the new word: %08x\n",MEM_R32(reformat_source+4));return 38;
    }
    g->fbp=0x04170000;g->fbw=512;g->fbfmt=3;g->tex_enable=1;
    g->tex_addr=reformat_source;g->tex_fmt=0;g->tex_bufw=1024;g->tex_w=4;
    glyph[0]=(typeof(glyph[0])){3,0,0xffffffff,1,0,0};
    glyph[1]=(typeof(glyph[1])){3,0,0xffffffff,2,1,0};
    memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    memcpy(SR_HOST(pc),sample_surface,sizeof(sample_surface));ge_run_list(pc);
    g->clut_addr=g->fbp;gegpu_flush("loadclut");
    if((MEM_R32(g->fbp+4)&0x00ffffff)!=0x00ff0000 || MEM_R8(0x04200000)!=0x5a) {
        fprintf(stderr,"Reformatted GPU pixels or eDRAM bounds: %08x\n",MEM_R32(g->fbp+4));return 39;
    }
    puts("Vulkan: framebuffer reinterpretation preserves both halfwords and eDRAM bounds: OK");

    /* A CLUT load at the start of a surface must leave its unrelated rows
     * GPU-resident. A load covering a rendered pixel must see the new bytes. */
    g->fbp=0x040d4000;g->fbw=512;g->fbfmt=3;g->tex_enable=0;g->vtype=0x0080019c;
    uint32_t palette_pixel=g->fbp+(64*512+64)*4;
    MEM_W32(palette_pixel,0);
    vertices[0]=(typeof(vertices[0])){0xffdcba98,64,64,0};
    vertices[1]=(typeof(vertices[1])){0xffdcba98,65,65,0};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    memcpy(SR_HOST(pc),clear_index,sizeof(clear_index));ge_run_list(pc);
    const uint32_t one_palette_block[]={0xc4000001,0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),one_palette_block,sizeof(one_palette_block));
    g->clut_addr=g->fbp;ge_run_list(pc);
    if(MEM_R32(palette_pixel)!=0) {
        fputs("Palette load read back unrelated framebuffer rows\n",stderr);return 41;
    }
    g->clut_addr=palette_pixel;ge_run_list(pc);
    uint32_t palette_word;
    memcpy(&palette_word,g->clutram,sizeof(palette_word));
    if(palette_word!=0xffdcba98) {
        fprintf(stderr,"Palette load missed pending GPU pixels: %08x\n",palette_word);return 42;
    }
    puts("Vulkan: palette loads synchronize only overlapping GPU writes: OK");

    /* PSP truncates projected depth texels. A value of 0.75 belongs to
     * palette index zero, even when index one is across the shadow edge. */
    g->fbp=0x041ffc00;g->fbw=512;g->fbfmt=3;g->tex_enable=1;
    g->tex_addr=0x08bb3600;g->tex_fmt=5;g->tex_bufw=16;g->tex_w=256;g->tex_h=1;
    g->tex_filter=0;g->tex_wrap=0x101;g->tex_func=3;g->tex_map_mode=1;
    g->tex_swizzle=0;g->clut_fmt=0x0000ff03;
    g->blend_enable=0;g->stencil_enable=0;g->ztest_enable=0;g->atest_enable=0;
    MEM_W8(g->tex_addr,0);MEM_W8(g->tex_addr+1,1);
    const uint32_t depth_palette[]={0xff0000ff,0xff00ff00};
    memcpy(g->clutram,depth_palette,sizeof(depth_palette));g->clut_gen++;
    glyph[0]=(typeof(glyph[0])){.75f,.5f,0xffffffff,0,0,0};
    glyph[1]=(typeof(glyph[0])){.75f,.5f,0xffffffff,1,1,0};
    memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    memcpy(SR_HOST(pc),sample_surface,sizeof(sample_surface));ge_run_list(pc);
    g->clut_addr=g->fbp;gegpu_flush("loadclut");
    if ((MEM_R32(g->fbp)&0xffffff)!=0x0000ff) {
        fprintf(stderr,"Projected shadow depth sampled the adjacent texel: %08x\n",MEM_R32(g->fbp));return 43;
    }

    /* The character shadow is a 64x64 tile at the right edge of a 1024
     * pixel render target. Neighboring eDRAM pixels must not darken it. */
    g->fbp=0x04020000;g->fbw=1024;g->fbfmt=0;g->tex_enable=0;
    g->vtype=0x0080019c;
    g->scis_x1=0;g->scis_y1=0;g->scis_x2=1023;g->scis_y2=63;
    vertices[0]=(typeof(vertices[0])){0xffc8c8c8,959,0,0};
    vertices[1]=(typeof(vertices[0])){0xffc8c8c8,960,1,0};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    memcpy(SR_HOST(pc),clear_index,sizeof(clear_index));ge_run_list(pc);
    vertices[0]=(typeof(vertices[0])){0xff404040,960,0,0};
    vertices[1]=(typeof(vertices[0])){0xff404040,961,1,0};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));ge_run_list(pc);
    g->fbp=0x041ffc00;g->fbw=512;g->fbfmt=3;
    g->scis_x2=1;g->scis_y2=1;
    vertices[0]=(typeof(vertices[0])){0xffa0a0a0,0,0,0};
    vertices[1]=(typeof(vertices[0])){0xffa0a0a0,2,1,0};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));ge_run_list(pc);
    g->tex_enable=1;g->tex_addr=0x04020780;g->tex_fmt=0;
    g->tex_bufw=1024;g->tex_w=g->tex_h=64;g->tex_func=0x100;
    g->tex_filter=1;g->tex_wrap=0x101;g->tex_map_mode=0;
    g->tex_scale_u=g->tex_scale_v=1;g->tex_off_u=g->tex_off_v=0;
    g->blend_enable=1;g->blend_mode=0x2aa;g->blend_fixa=g->blend_fixb=0xffffff;
    memset(g->world,0,sizeof(g->world));memset(g->view,0,sizeof(g->view));memset(g->proj,0,sizeof(g->proj));
    g->world[0]=g->world[4]=g->world[8]=1;g->view[0]=g->view[4]=g->view[8]=1;
    g->proj[0]=g->proj[5]=g->proj[10]=g->proj[15]=1;
    const float viewport[]={240,136,32767,2048,2048,32768};
    for (unsigned i=0;i<6;i++) {
        uint32_t bits;
        memcpy(&bits,&viewport[i],sizeof(bits));
        g->viewport_raw[i]=bits>>8;
    }
    g->offsetx=(2048-240)*16;g->offsety=(2048-136)*16;g->depth_clip=1;
    g->cull_enable=0;g->fog_enable=0;g->lighting_enable=0;
    const typeof(glyph[0]) shadow_triangle[]={
        {-.75f/64,.5f/64,0xffffffff,-1,-1,0},
        {-.75f/64,.5f/64,0xffffffff, 0,-1,0},
        {-.75f/64,.5f/64,0xffffffff,-1, 0,0},
    };
    const uint32_t draw_shadow[]={0x01809000,0x1200019f,0x04030003,0x0f000000,0x0c000000};
    memcpy(SR_HOST(vertex),shadow_triangle,sizeof(shadow_triangle));
    memcpy(SR_HOST(pc),draw_shadow,sizeof(draw_shadow));ge_run_list(pc);
    g->clut_addr=g->fbp;gegpu_flush("loadclut");
    unsigned shadow_red=MEM_R8(g->fbp);
    if (sh_video_shadows() ? (shadow_red<93 || shadow_red>97) : shadow_red!=160) {
        fprintf(stderr,"Shadow tile bounds or shadow toggle: %u\n",shadow_red);return 44;
    }
    puts("Vulkan: projected depth uses native texels and ground shadows stay inside their tile: OK");

    /* Only the original grain sprite changes with the grain setting. */
    g->tex_addr=0x08bd6100;g->tex_fmt=4;g->tex_bufw=4;g->tex_w=g->tex_h=128;
    g->tex_filter=0;g->tex_func=0x10100;
    g->blend_mode=0xaa;g->blend_fixa=0x202020;g->blend_fixb=0xffffff;
    glyph[0]=(typeof(glyph[0])){0,0,0xffffffff,1,0,0};
    glyph[1]=(typeof(glyph[0])){0,0,0xffffffff,2,1,0};
    memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    memcpy(SR_HOST(pc),sample_surface,sizeof(sample_surface));ge_run_list(pc);
    g->clut_addr=g->fbp;gegpu_flush("loadclut");
    unsigned grain_red=MEM_R8(g->fbp+4);
    if (grain_red!=shadow_red+(sh_video_tape_grain()?32:0)) {
        fprintf(stderr,"Tape grain toggle did not isolate the noise sprite: %u %u\n",grain_red,shadow_red);return 45;
    }
    puts("Vulkan: original tape-grain sprite obeys its independent toggle: OK");

    g->fbp=0x04170000;g->fbw=512;g->fbfmt=3;g->tex_enable=0;
    g->scis_x2=15;g->scis_y2=0;g->vtype=0x0080019c;
    /* The real pass copies its own depth difference into a color-tested
     * stencil write. One step of error must not shadow the surface. */
    memcpy(SR_HOST(pc),clear_portal,sizeof(clear_portal));
    for (unsigned x=0;x<16;x++) {
        uint32_t value=x<8?0x80020202:x==9?0x80010101:x==12||x==13?0:0x80000000;
        vertices[0]=(typeof(vertices[0])){value,x,0,32768};
        vertices[1]=(typeof(vertices[0])){value,x+1,1,32768};
        memcpy(SR_HOST(vertex),vertices,sizeof(vertices));ge_run_list(pc);
    }
    g->tex_enable=1;g->tex_addr=g->fbp;g->tex_fmt=3;
    g->tex_w=g->tex_h=g->tex_bufw=512;g->tex_func=3;g->tex_filter=0;
    g->blend_enable=0;g->mask_rgb=0xffffff;g->mask_alpha=0xfe;
    g->stencil_enable=1;g->stencil_test=0x010101;g->stencil_op=0x020202;
    g->ztest_enable=0;
    glyph[0]=(typeof(glyph[0])){0,0,0xffffffff,0,0,0};
    glyph[1]=(typeof(glyph[0])){16,1,0xffffffff,16,1,0};
    const uint32_t shadow_color_test[]={0x01809000,0x1280019f,0x27000001,
        0xd8000002,0xd9000000,0xdaffffff,0x04060002,0x27000000,0x0f000000,0x0c000000};
    memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
    memcpy(SR_HOST(pc),shadow_color_test,sizeof(shadow_color_test));ge_run_list(pc);
    g->clut_addr=g->fbp;gegpu_flush("loadclut");
    if (MEM_R32(g->fbp+7*4)!=0x80020202 || MEM_R32(g->fbp+8*4)!=0x81000000 ||
        MEM_R32(g->fbp+9*4)!=0x81010101 || MEM_R32(g->fbp+12*4)!=0x01000000) {
        fputs("RGB color test did not separate shadow occlusion from quantization\n",stderr);return 46;
    }
    const uint32_t clear_shadow_color[]={0x01809000,0x1280019c,0xd3000101,
        0x04060002,0xd3000000,0x0f000000,0x0c000000};
    vertices[0]=(typeof(vertices[0])){0,0,0,0};
    vertices[1]=(typeof(vertices[0])){0,16,1,0};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    memcpy(SR_HOST(pc),clear_shadow_color,sizeof(clear_shadow_color));ge_run_list(pc);
    g->tex_enable=1;g->tex_addr=0x08820000;g->tex_fmt=3;
    g->tex_w=g->tex_h=1;g->tex_bufw=4;g->tex_map_mode=1;g->tgen[11]=1;g->tex_func=0x100;
    MEM_W32(g->tex_addr,0xff0000ff);
    g->blend_enable=1;g->blend_mode=0xaa;g->blend_fixa=g->blend_fixb=0xffffff;
    g->mask_rgb=0;g->mask_alpha=0;
    g->stencil_enable=1;g->stencil_test=0x818102;g->stencil_op=0;
    g->ztest_enable=1;g->ztest=2;g->zwrite_disable=1;
    memcpy(SR_HOST(vertex),shadow_triangle,sizeof(shadow_triangle));
    memcpy(SR_HOST(pc),draw_shadow,sizeof(draw_shadow));ge_run_list(pc);
    g->clut_addr=g->fbp;gegpu_flush("loadclut");
    bool shadows=sh_video_shadows();
    bool soft_shadows=shadows && sh_video_soft_shadows();
    const unsigned soft_min[]={0,8,65,155,218,250};
    const unsigned soft_max[]={4,28,101,199,254,255};
    for (unsigned x=0;x<16;x++) {
        unsigned actual=MEM_R8(g->fbp+4*x);
        if (soft_shadows && x>=5 && x<=10) {
            unsigned lo=soft_min[x-5], hi=soft_max[x-5];
            if (actual>=lo && actual<=hi) continue;
            fprintf(stderr,"Cubic flashlight edge at x=%u: expected %u to %u, got %u\n",x,lo,hi,actual);
            return 46;
        }
        unsigned expected=(x<8 && shadows) || x==12 || x==13 ? 0 : 255;
        if (actual!=expected) {
            fprintf(stderr,"Flashlight coverage at x=%u: expected %u, got %u\n",x,expected,actual);
            return 46;
        }
    }
    puts("Vulkan: flashlight shadow options preserve the light volume and filter only the edge: OK");

    /* A translucent texel next to a transparent one may enter the Vulkan
     * bilinear footprint before it enters the PSP's 1/16-texel footprint.
     * The ghost mask must leave the transparent side unmarked. */
    g->tex_enable=0;g->stencil_enable=0;g->blend_enable=0;g->ztest_enable=0;
    vertices[0]=(typeof(vertices[0])){0x80000000,0,0,0};
    vertices[1]=(typeof(vertices[0])){0x80000000,2,1,0};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    memcpy(SR_HOST(pc),clear_portal,sizeof(clear_portal));ge_run_list(pc);
    g->tex_enable=1;g->tex_addr=0x08820000;g->tex_fmt=4;g->tex_w=2;g->tex_h=1;g->tex_bufw=32;
    g->tex_map_mode=0;g->tex_filter=0x101;g->tex_func=0x100;
    MEM_W8(g->tex_addr,0x10);
    const uint32_t ghost_palette[]={0x00000000,0xffffffff};
    memcpy(g->clutram,ghost_palette,sizeof(ghost_palette));g->clut_gen++;
    g->atest_enable=1;g->atest=0xff0406;
    g->stencil_enable=1;g->stencil_test=0x404001;g->stencil_op=0x020000;
    g->mask_rgb=0xffffff;g->mask_alpha=0xbf;
    g->ztest_enable=1;g->ztest=7;g->zwrite_disable=0;
    typeof(glyph[0]) ghost_triangle[3];
    memcpy(ghost_triangle,shadow_triangle,sizeof(ghost_triangle));
    for (unsigned x=0;x<2;x++) {
        g->scis_x1=g->scis_x2=x;
        for (unsigned v=0;v<3;v++) {
            ghost_triangle[v].u=x?0.375f:0.265f;
            ghost_triangle[v].v=0.5f;
        }
        memcpy(SR_HOST(vertex),ghost_triangle,sizeof(ghost_triangle));
        memcpy(SR_HOST(pc),draw_shadow,sizeof(draw_shadow));ge_run_list(pc);
    }
    g->clut_addr=g->fbp;gegpu_flush("loadclut");
    if (MEM_R8(g->fbp+3)!=0x80 || MEM_R8(g->fbp+7)!=0xc0) {
        fprintf(stderr,"Ghost coverage leaked through the filtered alpha edge: %02x %02x\n",
                MEM_R8(g->fbp+3),MEM_R8(g->fbp+7));return 47;
    }
    puts("Vulkan: PSP ghost-mask filtering keeps transparent edges out of the silhouette: OK");

    /* Bryant Overlook clears bit 6 between ghost groups, then draws 2D lines
     * after the 3D scene. Both visible groups must survive that clear. */
    g->fbp=0x0404c000;g->fbw=512;g->fbfmt=3;
    g->scis_x1=g->scis_y1=0;g->scis_x2=18;g->scis_y2=7;
    g->atest_enable=0;g->ztest_enable=0;g->mask_rgb=0;g->mask_alpha=0;
    const typeof(glyph[0]) ghost_fan[]={
        {.5f,.5f,0xffffffff,0,0,0}, {.5f,.5f,0xffffffff,19,0,0},
        {.5f,.5f,0xffffffff,19,8,0}, {.5f,.5f,0xffffffff,0,8,0},
    };
    const uint32_t composite_ghost[]={0x01809000,0x1280019f,0x04050004,0x0f000000,0x0c000000};
    for (unsigned group=0;group<2;group++) {
        g->tex_enable=0;g->stencil_enable=0;
        memcpy(SR_HOST(pc),clear_portal,sizeof(clear_portal));
        vertices[0]=(typeof(vertices[0])){0,0,0,0};
        vertices[1]=(typeof(vertices[0])){0,19,8,0};
        memcpy(SR_HOST(vertex),vertices,sizeof(vertices));ge_run_list(pc);
        unsigned left=2+group*9;
        vertices[0]=(typeof(vertices[0])){0x40000000,left,2,0};
        vertices[1]=(typeof(vertices[0])){0x40000000,left+4,5,0};
        memcpy(SR_HOST(vertex),vertices,sizeof(vertices));ge_run_list(pc);

        g->tex_enable=1;g->tex_w=g->tex_h=64;g->tex_bufw=64;g->tex_filter=0x101;
        MEM_W8(g->tex_addr,0);
        const uint32_t ghost_noise=0xff000000;
        memcpy(g->clutram,&ghost_noise,sizeof(ghost_noise));g->clut_gen++;
        g->stencil_enable=1;g->stencil_test=0x404002;g->stencil_op=0x020000;
        g->blend_enable=1;g->blend_mode=0x3a;g->blend_fixa=0xffffff;
        memcpy(SR_HOST(vertex),ghost_fan,sizeof(ghost_fan));
        memcpy(SR_HOST(pc),composite_ghost,sizeof(composite_ghost));ge_run_list(pc);
    }
    g->stencil_enable=0;g->stencil_test=0xffff01;g->stencil_op=0;
    g->tex_enable=0;g->tex_addr=0x08bd6100;g->tex_func=0x10000;g->blend_mode=0x32;
    struct { uint16_t u,v;uint32_t color;int16_t x,y,z; } streak[]={
        {0,0,0xff0000ff,1,3,0}, {0,0,0xff0000ff,17,3,0},
    };
    const uint32_t echo_line[]={0x01809000,0x1280011e,0x04020002,0x0f000000,0x0c000000};
    memcpy(SR_HOST(vertex),streak,sizeof(streak));
    memcpy(SR_HOST(pc),echo_line,sizeof(echo_line));ge_run_list(pc);
    g->clut_addr=g->fbp;gegpu_flush("loadclut");
    for (unsigned x=1;x<17;x++) {
        unsigned expected=(x>=2 && x<6) || (x>=11 && x<15) ? 255 : 0;
        unsigned actual=MEM_R8(g->fbp+(3*512+x)*4);
        if (actual!=expected) {
            fprintf(stderr,"Echo scanline at x=%u: expected %u, got %u\n",x,expected,actual);return 48;
        }
    }
    g->stencil_test=0xff0001;
    streak[0].y=streak[1].y=6;
    memcpy(SR_HOST(vertex),streak,sizeof(streak));ge_run_list(pc);
    g->clut_addr=g->fbp;gegpu_flush("loadclut");
    if (MEM_R8(g->fbp+(6*512+8)*4)!=255) {
        fputs("Echo clipping altered an unrelated 2D line\n",stderr);return 49;
    }
    if (gegpu_present(g->fbp,3,512)<0) return 50;
    vertices[0]=(typeof(vertices[0])){0,0,0,0};
    vertices[1]=(typeof(vertices[0])){0,19,8,0};
    memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
    memcpy(SR_HOST(pc),clear_portal,sizeof(clear_portal));ge_run_list(pc);
    g->tex_addr=0x08820000;g->tex_enable=1;g->stencil_enable=1;
    g->stencil_test=0x404002;g->stencil_op=0x020000;g->blend_mode=0x3a;
    memcpy(SR_HOST(vertex),ghost_fan,sizeof(ghost_fan));
    memcpy(SR_HOST(pc),composite_ghost,sizeof(composite_ghost));ge_run_list(pc);
    g->tex_enable=0;g->tex_addr=0x08bd6100;g->stencil_enable=0;
    g->stencil_test=0xffff01;g->stencil_op=0;g->blend_mode=0x32;
    streak[0].y=streak[1].y=3;
    memcpy(SR_HOST(vertex),streak,sizeof(streak));
    memcpy(SR_HOST(pc),echo_line,sizeof(echo_line));ge_run_list(pc);
    g->clut_addr=g->fbp;gegpu_flush("loadclut");
    if (MEM_R8(g->fbp+(3*512+3)*4)!=0 || MEM_R8(g->fbp+(3*512+12)*4)!=0) {
        fputs("Echo clipping reused the previous frame's silhouette\n",stderr);return 50;
    }
    puts("Vulkan: echo scanlines respect coverage across ghost groups: OK");
    const char *test_hd=getenv("SH_TEST_HD");
    if (test_hd) {
        bool enabled=!strcmp(test_hd,"on");
        if (sh_video_hd_textures()!=enabled) return 51;
        g->tex_enable=1;g->tex_addr=0x08830000;g->tex_fmt=3;g->tex_swizzle=0;
        g->tex_w=g->tex_h=g->tex_bufw=16;g->tex_map_mode=0;g->tex_func=0x103;g->tex_filter=0;
        g->blend_enable=0;g->atest_enable=1;g->atest=0xffff02;
        g->scis_x2=g->scis_y2=1;
        const uint32_t originals[]={0xffff0000,0xff0000ff,0xff204080,0xff806020};
        memcpy(SR_HOST(vertex),shadow_triangle,sizeof(shadow_triangle));
        memcpy(SR_HOST(pc),draw_shadow,sizeof(draw_shadow));
        for (unsigned i=0;i<sizeof(originals)/sizeof(originals[0]);i++) {
            for (unsigned j=0;j<256;j++) MEM_W32(g->tex_addr+j*4,originals[i]);
            ge_run_list(pc);
            g->clut_addr=g->fbp;gegpu_flush("loadclut");
            uint32_t expected=originals[i]&0xffffff;
            if (enabled && i==0) expected=0x009f40;
            if (enabled && i==2) expected=0x0000ff;
            if (enabled && i==3) expected=0x00ff00;
            uint32_t actual=MEM_R32(g->fbp)&0xffffff;
            if (actual!=expected) {
                fprintf(stderr,"HD texture %u: expected %06x, got %06x\n",i,expected,actual);
                return 51;
            }
        }
        puts("Vulkan: DDS toggle, atlas crop, restored 4x texture, PSP palette and invalid replacement fallback: OK");
        g->scis_x2=2;
        vertices[0]=(typeof(vertices[0])){0,0,0,0};
        vertices[1]=(typeof(vertices[0])){0,3,1,0};
        memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
        memcpy(SR_HOST(pc),clear_portal,sizeof(clear_portal));ge_run_list(pc);
        g->tex_addr=0x08832000;g->tex_h=32;
        for (unsigned y=0;y<32;y++) {
            for (unsigned x=0;x<16;x++) MEM_W32(g->tex_addr+(16*y+x)*4,x<8?0xffff0000:0x00ff0000);
        }
        const float sample_uv[][2]={{2,4},{12,4},{2,24}};
        const uint32_t hd_expected[]={0x0000ff,0,0x00ff00};
        const uint32_t psp_expected[]={0xff0000,0,0xff0000};
        memcpy(SR_HOST(pc),sample_surface,sizeof(sample_surface));
        for (unsigned x=0;x<3;x++) {
            float u=sample_uv[x][0],v=sample_uv[x][1];
            glyph[0]=(typeof(glyph[0])){u,v,0xffffffff,x,0,0};
            glyph[1]=(typeof(glyph[0])){u,v,0xffffffff,x+1,1,0};
            memcpy(SR_HOST(vertex),glyph,sizeof(glyph));ge_run_list(pc);
        }
        g->clut_addr=g->fbp;gegpu_flush("loadclut");
        for (unsigned x=0;x<3;x++) {
            uint32_t expected=enabled?hd_expected[x]:psp_expected[x];
            uint32_t actual=MEM_R32(g->fbp+x*4)&0xffffff;
            if (actual!=expected) {
                fprintf(stderr,"HD sprite %u: expected %06x, got %06x\n",x,expected,actual);
                return 51;
            }
        }
        puts("Vulkan: transformed DDS sprites retain PSP transparency: OK");

        memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
        memcpy(SR_HOST(pc),clear_portal,sizeof(clear_portal));ge_run_list(pc);
        g->tex_addr=0x08836000;g->tex_h=16;
        for (unsigned y=0;y<16;y++) {
            for (unsigned x=0;x<16;x++)
                MEM_W32(g->tex_addr+(16*y+x)*4,x<8?0x008020a0:0xff8020a0);
        }
        const unsigned icon_u[]={2,9,12};
        memcpy(SR_HOST(pc),sample_surface,sizeof(sample_surface));
        for (unsigned x=0;x<3;x++) {
            glyph[0]=(typeof(glyph[0])){icon_u[x],4,0xffffffff,x,0,0};
            glyph[1]=(typeof(glyph[0])){icon_u[x],4,0xffffffff,x+1,1,0};
            memcpy(SR_HOST(vertex),glyph,sizeof(glyph));ge_run_list(pc);
        }
        g->clut_addr=g->fbp;gegpu_flush("loadclut");
        for (unsigned x=0;x<3;x++) {
            uint32_t expected=enabled?(x==2?0x00ff00:0):(x>0?0x8020a0:0);
            uint32_t actual=MEM_R32(g->fbp+x*4)&0xffffff;
            if (actual!=expected) {
                fprintf(stderr,"HD icon %u: expected %06x, got %06x\n",x,expected,actual);
                return 53;
            }
        }
        puts("Vulkan: faithful 4x icons use DDS transparency and revert to PSP when disabled: OK");

        g->tex_addr=0x08834000;g->tex_h=16;g->scis_x2=0;
        for (unsigned y=0;y<16;y++) {
            for (unsigned x=0;x<16;x++)
                MEM_W32(g->tex_addr+(16*y+x)*4,x<8?0xff000000:0xff0000ff);
        }
        glyph[0]=(typeof(glyph[0])){7.75f,4,0xffffffff,0,0,0};
        glyph[1]=(typeof(glyph[0])){7.75f,4,0xffffffff,1,1,0};
        memcpy(SR_HOST(vertex),glyph,sizeof(glyph));ge_run_list(pc);
        g->clut_addr=g->fbp;gegpu_flush("loadclut");
        unsigned reconstructed=MEM_R8(g->fbp);
        if (enabled ? (reconstructed<50 || reconstructed>54) : reconstructed!=255) {
            fprintf(stderr,"PSP reconstruction toggle: expected %u, got %u\n",enabled?52:255,reconstructed);
            return 52;
        }
        puts("Vulkan: HD mode reconstructs unmatched PSP materials and keeps the original when disabled: OK");

        /* A glyph loaded into the runtime font atlas gets coverage between PSP texels,
         * while empty cells stay transparent. This also runs with Texturas HD off. */
        vertices[0]=(typeof(vertices[0])){0,0,0,0};
        vertices[1]=(typeof(vertices[0])){0,2,1,0};
        g->scis_x2=1;
        memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
        memcpy(SR_HOST(pc),clear_portal,sizeof(clear_portal));ge_run_list(pc);
        static const uint32_t font_palette[16]={
            0,0,0x12ffffff,0x24ffffff,0x36ffffff,0x49ffffff,0x5bffffff,0x6dffffff,
            0x80ffffff,0x92ffffff,0xa4ffffff,0xb6ffffff,0xc9ffffff,0xdbffffff,0xedffffff,0xffffffff,
        };
        memcpy(g->clutram,font_palette,sizeof(font_palette));
        g->clut_fmt=0x0000ff03;g->clut_gen++;
        g->tex_addr=0x08840000;g->tex_w=g->tex_h=g->tex_bufw=256;g->tex_fmt=4;
        g->atest_enable=1;g->atest=0xff0006; /* alpha > 0 */
        for (unsigned y=0;y<256;y++) {
            memset(SR_HOST(g->tex_addr+y*128),0,4);
            memset(SR_HOST(g->tex_addr+y*128+4),0xff,124);
        }
        const float text_u[]={2.0f,7.25f};
        memcpy(SR_HOST(pc),sample_surface,sizeof(sample_surface));
        for (unsigned x=0;x<2;x++) {
            glyph[0]=(typeof(glyph[0])){text_u[x],4,0xffffffff,x,0,0};
            glyph[1]=(typeof(glyph[0])){text_u[x],4,0xffffffff,x+1,1,0};
            memcpy(SR_HOST(vertex),glyph,sizeof(glyph));ge_run_list(pc);
        }
        g->clut_addr=g->fbp;gegpu_flush("loadclut");
        if ((MEM_R32(g->fbp)&0xffffff)!=0 || (MEM_R32(g->fbp+4)&0xffffff)!=0xffffff) {
            fputs("HD font atlas lost the transparent cell or subpixel ink coverage\n",stderr);return 58;
        }
        puts("Vulkan: dynamic font coverage keeps transparent cells and smooths glyph edges: OK");
    }
    if (getenv("SH_TEST_HD_MOVIE")) {
        const uint32_t source=0x08a00000,movie_surface=0x0404c000;
        uint8_t header[2048]={'P','S','M','F'};
        ShHdMovie *clip=sh_movie_hd_find(header);
        if (!clip) return 54;
        for (unsigned i=0;i<SH_MOVIE_STRIDE*SH_MOVIE_HEIGHT;i++) MEM_W32(source+i*4,0xff0000ff);
        g->fbp=movie_surface;g->fbw=SH_MOVIE_STRIDE;g->fbfmt=3;
        g->tex_enable=g->blend_enable=g->stencil_enable=g->ztest_enable=g->atest_enable=g->ctest_enable=0;
        g->mask_rgb=g->mask_alpha=0;
        g->scis_x1=g->scis_y1=0;g->scis_x2=479;g->scis_y2=271;
        vertices[0]=(typeof(vertices[0])){0xffffffff,0,0,0};
        vertices[1]=(typeof(vertices[0])){0xffffffff,1,1,0};
        memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
        memcpy(SR_HOST(pc),offscreen,sizeof(offscreen));ge_run_list(pc);
        sh_movie_hd_note(source,1,clip,0);
        uint32_t transfer[]={0xb2a00000,0xb3080200,0xb404c000,0xb5040200,
                             0xeb000000,0xec000000,0xee043ddf,0xea000001,0x0c000000};
        memcpy(SR_HOST(pc),transfer,sizeof(transfer));ge_run_list(pc);
        if (gegpu_present(movie_surface,3,SH_MOVIE_STRIDE)<0) return 55;
        if (MEM_R32(movie_surface)!=0xff0000ff) {
            fputs("HD movie changed the PSP frame in guest memory\n",stderr);return 55;
        }
        g->fbp=0x040e0000;g->tex_enable=1;g->tex_fmt=3;g->tex_swizzle=0;
        g->tex_w=g->tex_h=g->tex_bufw=SH_MOVIE_STRIDE;
        g->tex_addr=movie_surface;g->tex_func=0x103;g->tex_map_mode=0;g->tex_filter=0;
        glyph[0]=(typeof(glyph[0])){20,20,0xffffffff,0,0,0};
        glyph[1]=(typeof(glyph[0])){20,20,0xffffffff,1,1,0};
        memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
        memcpy(SR_HOST(pc),sample_surface,sizeof(sample_surface));ge_run_list(pc);
        g->clut_addr=g->fbp;gegpu_flush("loadclut");
        uint32_t rgb=MEM_R32(g->fbp)&0xffffff;
        if ((rgb&0xff00)<0xfc00 || (rgb&0xff)>3 || (rgb>>16)>3) {
            fprintf(stderr,"HD movie texture did not reach the Vulkan target: %06x\n",rgb);return 56;
        }
        sh_movie_hd_forget(1);
        memcpy(SR_HOST(pc),transfer,sizeof(transfer));ge_run_list(pc);
        g->fbp=movie_surface;g->tex_enable=0;
        memcpy(SR_HOST(vertex),vertices,sizeof(vertices));
        memcpy(SR_HOST(pc),offscreen,sizeof(offscreen));ge_run_list(pc);
        g->fbp=0x040e0000;g->tex_enable=1;
        memcpy(SR_HOST(vertex),glyph,sizeof(glyph));
        memcpy(SR_HOST(pc),sample_surface,sizeof(sample_surface));ge_run_list(pc);
        gegpu_flush("loadclut");
        if ((MEM_R32(g->fbp)&0xffffff)!=0x0000ff) {
            fputs("Unmapped movie reused an older HD frame\n",stderr);return 57;
        }
        puts("Vulkan: HD movie frame reaches the render target while guest VRAM keeps the PSP frame: OK");
    }
    puts(focused ? "Short input tap consumed once: OK" : "Unfocused window ignores input: OK (focused tap requires interactive check)");
    gegpu_shutdown(); sdl3vk_shutdown();
    puts("Vulkan: 1024-pixel stride upload/draw/readback and padding: OK");
    return 0;
}
