#include "../tools/psp-recompilation-project/src/rt/ge.c"
#define CHECK(x) do{if(!(x)){fprintf(stderr,"GE transform failed line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static int near(float a,float b){return fabsf(a-b)<0.00001f;}
static void transform_fixture(uint32_t address, VFmt format, CVtx *out) {
    const GeViewport viewport = prepare_viewport();
    format.viewport = &viewport;
    DrawLighting lighting;
    if (ge.lighting_enable) {
        prepare_draw_lighting(&format, &lighting);
        format.lighting = &lighting;
    }
    transform_vtx_clip(address, &format, out);
}
static Vtx captured[32];
static unsigned captured_count;
static int capture_triangle(const GeVtx *a,const GeVtx *b,const GeVtx *c,int persp) {
    if(captured_count+3<=32) {
        captured[captured_count++]=*a;
        captured[captured_count++]=*b;
        captured[captured_count++]=*c;
        for (unsigned i=captured_count-3; i<captured_count; i++) captured[i].reuse_id=0;
    }
    return 1;
}
int main(void) {
    sr_mem_init();uint32_t pc=0x08800000,address=pc+0x100;
    uint32_t commands[]={0x2c3e8000,0x2d3f4000,0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),commands,sizeof(commands));ge_run_list(pc);
    VFmt vf;decode_vtype(3|(7<<2)|(3<<5)|(3<<7)|(3<<9)|(1<<18),&vf);
    CHECK(vf.morph_count==2 && vf.one_stride==40 && vf.stride==80 && vf.w_n==1);
    struct {float w,u,v;uint32_t color;float nx,ny,nz,x,y,z;} morphs[4]={
        {1,0,1,0xc8142864,1,0,0,0,0,0},
        {99,2,3,0x643c50c8,0,1,0,4,8,12},
        {1,0,0,0xffffffff,0,0,1,20,40,60},
        {1,0,0,0xffffffff,0,0,1,20,40,60}};
    memcpy(SR_HOST(address),morphs,sizeof(morphs));float x,y,z,w[8];int r,g,b,a;
    read_pos(address,&vf,&x,&y,&z);CHECK(near(x,3)&&near(y,6)&&near(z,9));
    read_pos(address+vf.stride,&vf,&x,&y,&z);CHECK(near(x,20)&&near(y,40)&&near(z,60));
    read_tc(address,&vf,&x,&y);CHECK(near(x,1.5f)&&near(y,2.5f));
    read_nrm(address,&vf,&x,&y,&z);CHECK(near(x,.25f)&&near(y,.75f)&&near(z,0));
    read_color(address,&vf,&r,&g,&b,&a);CHECK(r==175&&g==70&&b==50&&a==125);
    read_weights(address,&vf,w);CHECK(w[0]==1);
    decode_vtype(3|(7<<2)|(3<<5)|(3<<7)|(3<<9),&vf);CHECK(vf.stride==40);
    read_pos(address,&vf,&x,&y,&z);CHECK(x==0&&y==0&&z==0);
    puts("GE morphing: interleaved stride, register weights, position, normals, color, UV and skin weights: OK");
    /* q varies across the edge. The midpoint samples (s0+s1)/(q0+q1), not
     * the mean of already-divided UVs. Near-plane clipping must carry q too. */
    const float points[][3]={{0,0,0},{2,0,0},{-2,0,0}};
    memcpy(SR_HOST(address),points,sizeof(points));
    decode_vtype(3<<7,&vf);
    ge.world[0]=ge.world[4]=ge.world[8]=1;
    ge.view[0]=ge.view[4]=ge.view[8]=1;
    ge.proj[0]=ge.proj[5]=ge.proj[10]=ge.proj[15]=1;
    ge.tex_map_mode=1;
    ge.tex_w=ge.tex_h=16;
    ge.tgen[0]=1;ge.tgen[2]=1;ge.tgen[9]=2;ge.tgen[10]=1;ge.tgen[11]=1;
    CVtx ends[2], middle, negative;
    transform_fixture(address,vf,&ends[0]);
    transform_fixture(address+vf.stride,vf,&ends[1]);
    clip_lerp_cvtx(&ends[0],&ends[1],0.5f,&middle);
    Vtx projected;
    const GeViewport uv_viewport = prepare_viewport();
    project_cvtx(&middle, &uv_viewport, &projected);
    CHECK(near(projected.rw,2) && near(projected.u/projected.rw,24) && near(projected.v/projected.rw,8));
    transform_fixture(address+2*vf.stride,vf,&negative);
    project_cvtx(&negative, &uv_viewport, &projected);
    CHECK(near(projected.rw,-1) && near(projected.v/projected.rw,-16));
    puts("GE projective UV: homogeneous clipping and signed divisor: OK");
    /* The game sets diffuse after ambient, and many models omit vertex color. */
    uint32_t ambient_material[]={0x17000001,0x53000007,0x55204060,0x56004080,0x58000080,
        0x5cffffff,0x5d0000ff,0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),ambient_material,sizeof(ambient_material));ge_run_list(pc);
    transform_fixture(address,vf,&middle);
    CHECK(middle.r==96 && middle.g==64 && middle.b==32 && middle.a==128);
    uint32_t diffuse_material[]={0x5c000000,0x18000001,0x5f000000,0x653f8000,
        0x90ffffff,0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),diffuse_material,sizeof(diffuse_material));ge_run_list(pc);
    transform_fixture(address,vf,&middle);
    CHECK(middle.r==128 && middle.g==64 && middle.b==0 && middle.a==128);
    puts("GE lighting: separate ambient and diffuse materials on vertices without color: OK");
    /* A spot cone uses the normalized direction and falls off within its cutoff. */
    uint32_t spotlight[]={0x5f000200,0x71400000,0x7b3f8000,0x87400000,0x8b3f0000,
        0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),spotlight,sizeof(spotlight));ge_run_list(pc);
    const float cone_points[][3]={{0,0,0},{1,0,0},{2,0,0}};
    memcpy(SR_HOST(address),cone_points,sizeof(cone_points));
    transform_fixture(address,vf,&middle);
    CHECK(middle.r==128 && middle.g==64);
    transform_fixture(address+vf.stride,vf,&middle);
    CHECK(middle.r==45 && middle.g==23);
    transform_fixture(address+2*vf.stride,vf,&middle);
    CHECK(middle.r==0 && middle.g==0 && middle.b==0 && middle.a==128);
    uint32_t no_attenuation[]={0x5f000100,0x7b000000,0x0f000000,0x0c000000};
    memcpy(SR_HOST(pc),no_attenuation,sizeof(no_attenuation));ge_run_list(pc);
    transform_fixture(address,vf,&middle);
    CHECK(middle.r==0 && middle.g==0 && middle.b==0);
    puts("GE lighting: normalized spot direction, cone cutoff, falloff and zero attenuation: OK");
    /* The flashlight uses both of these ambient-only passes. Alpha must
     * still be scaled from the vertex when the RGB calculation is bypassed. */
    ge.light_on[0] = 0; ge.amb_color = 0xffffff; ge.amb_alpha = 128; ge.mat_update = 1;
    const struct { uint32_t color; float position[3]; } ambient_vertex = {0x80402010, {0,0,0}};
    memcpy(SR_HOST(address), &ambient_vertex, sizeof(ambient_vertex));
    decode_vtype((7u << 2) | (3u << 7), &vf);
    ge.mat_emissive = 0;
    transform_fixture(address, vf, &middle);
    CHECK(middle.r == 16 && middle.g == 32 && middle.b == 64 && middle.a == 64);
    ge.mat_emissive = 0xffffff;
    transform_fixture(address, vf, &middle);
    CHECK(middle.r == 255 && middle.g == 255 && middle.b == 255 && middle.a == 64);
    puts("GE lighting: ambient-only flashlight passes preserve vertex alpha: OK");
    /* A 16-pixel CLUT4 menu sprite still occupies 16 bytes per swizzled row. */
    uint8_t arrow[32*16]={0};
    for (int y=0;y<32;y++) {
        int width=y<16?y+1:32-y;
        for (int x=0;x<width;x++) arrow[y*16+x/2]|=(uint8_t)(1u<<(4*(x&1)));
    }
    uint32_t indexed=0x08801000;
    memcpy(SR_HOST(indexed),arrow,sizeof(arrow));
    ge.tex_addr=indexed;ge.tex_w=16;ge.tex_h=32;ge.tex_bufw=16;
    ge.tex_fmt=4;ge.tex_swizzle=1;ge.clut_fmt=0xff03;
    memset(ge.clutram,0,sizeof(ge.clutram));
    uint32_t black=0xff000000;
    memcpy(ge.clutram+4,&black,4);
    uint32_t decoded[16*32];ge_decode_tex_rgba(decoded);
    for (int y=0;y<32;y++) {
        int width=y<16?y+1:32-y;
        for (int x=0;x<16;x++) CHECK(decoded[y*16+x]==(x<width?black:0));
    }
    puts("GE texture: narrow swizzled CLUT4 menu arrow keeps all 32 rows: OK");

    /* Compare strips and fans to their equivalent triangle lists, including
     * a reused vertex on the far side of the near plane. */
    const GeGpuHooks hooks={.tri=capture_triangle};
    ge_set_gpu_hooks(&hooks);
    ge.vtype=3<<7; ge.lighting_enable=0; ge.tex_map_mode=0;
    ge.cull_enable=1;ge.cull=1;ge.depth_clip=1;
    const uint32_t viewport[]={0x42c800,0x42c800,0x46fffe,0x434800,0x434800,0x470000};
    memcpy(ge.viewport_raw,viewport,sizeof(viewport));
    ge.offsetx=ge.offsety=0;
    const float mesh[][3]={{0,0,0},{.5f,0,0},{0,.5f,0},{.5f,.5f,-1.5f},{0,1,0}};
    const int lists[2][9]={{0,1,2,2,1,3,2,3,4},{0,1,2,0,2,3,0,3,4}};
    for(int mode=0;mode<2;mode++) {
        memcpy(SR_HOST(address),mesh,sizeof(mesh));
        ge.vaddr=address;captured_count=0;
        draw_prim(((uint32_t)(4+mode)<<16)|5);
        CHECK(captured_count>9);
        Vtx shared[32];
        unsigned count=captured_count;
        memcpy(shared,captured,count*sizeof(*shared));
        float triangles[9][3];
        for(int i=0;i<9;i++)memcpy(triangles[i],mesh[lists[mode][i]],sizeof(triangles[i]));
        memcpy(SR_HOST(address),triangles,sizeof(triangles));
        ge.vaddr=address;captured_count=0;
        draw_prim((3u<<16)|9);
        CHECK(captured_count==count && !memcmp(shared,captured,count*sizeof(*shared)));

        uint16_t indices[9];
        for(int i=0;i<9;i++)indices[i]=(uint16_t)lists[mode][i];
        const uint32_t index_address=address+0x100;
        memcpy(SR_HOST(address),mesh,sizeof(mesh));
        memcpy(SR_HOST(index_address),indices,sizeof(indices));
        ge.vtype=(3u<<7)|(2u<<11);
        ge.vaddr=address;ge.iaddr=index_address;captured_count=0;
        draw_prim((3u<<16)|9);
        CHECK(captured_count==count && !memcmp(shared,captured,count*sizeof(*shared)));
        ge.vtype=3u<<7;
    }
    ge_set_gpu_hooks(NULL);
    puts("GE projection: strips, fans and indexed triangles preserve winding and near-plane clipping: OK");
    return 0;
}
