#include "scene_effects.h"
#include "video_options.h"

#include <SDL3/SDL.h>

extern uint32_t sh_guest_pc;

uint32_t sh_scene_collision(uint32_t player) {
    if (!sh_guest_ram(player, 0xc)) return 0;
    uint32_t scene = MEM_R32(player + 8);
    return sh_guest_ram(scene, 0xe4) ? MEM_R32(scene + 0xe0) : 0;
}

bool sh_scene_trace(CpuState *s, uint32_t world, Vec3 start, Vec3 end,
                    void (*trace_segment)(CpuState *), Vec3 *hit, Vec3 *normal) {
    enum { TREE_HEADER = 0x40, START = 0x40, END = 0x50, HIT = 0x60, SCRATCH = 0x90 };
    uint32_t stack = s->r[29] - SCRATCH;
    if (!sh_guest_ram(world, TREE_HEADER) || !sh_guest_ram(stack, SCRATCH)) return false;

    /* The query writes to the tree header. Share its geometry with a private
       header and result on the current guest stack. */
    memcpy(SR_HOST(stack), SR_HOST(world), TREE_HEADER);
    sh_guest_write_vec(stack + START, start);
    sh_guest_write_vec(stack + END, end);
    const CpuState saved = *s;
    uint32_t saved_pc = sh_guest_pc;
    s->r[29] = stack;
    s->r[4] = stack;
    s->r[5] = stack + START;
    s->r[6] = stack + END;
    s->r[7] = stack + HIT;
    s->r[8] = 0;
    s->r[9] = 10;
    trace_segment(s);
    bool found = s->r[2] != 0;
    if (found) {
        *hit = sh_guest_vec(stack + HIT);
        if (normal) *normal = sh_guest_vec(stack + HIT + 0x10);
    }
    *s = saved;
    sh_guest_pc = saved_pc;
    return found;
}

enum {
    SNOW_PARTICLES = 0x34,
    SNOW_PARTICLE_COUNT = 0x38,
    SNOW_PARTICLE_SIZE = 0xa8,
    SNOW_OBJECT_SIZE = 0x14c,
    SNOW_PARTICLE_STRIDE = 0x10,
    GROUND_FLAKES = 48,
};
static const uint64_t flake_lifetime = 3000000000u;

typedef struct {
    Vec3 position;
    uint64_t born;
} GroundFlake;

static struct {
    uint32_t owner, world, random;
    uint64_t last_draw, next_spawn;
    GroundFlake flakes[GROUND_FLAKES];
} snow;

static float snow_offset(void) {
    snow.random = snow.random * 1664525u + 1013904223u;
    return (float)(snow.random >> 16) * (10.0f / 65536.0f) - 5.0f;
}

static void spawn_ground_flake(CpuState *s, uint32_t player, uint32_t world, uint64_t now,
                               void (*trace_segment)(CpuState *)) {
    if (now < snow.next_spawn) return;
    snow.next_spawn = now + 65000000u;
    GroundFlake *slot = NULL;
    for (unsigned i = 0; i < GROUND_FLAKES; i++) {
        if (!snow.flakes[i].born || now - snow.flakes[i].born >= flake_lifetime) {
            slot = &snow.flakes[i];
            break;
        }
    }
    uint32_t frame = MEM_R32(player + 0x2c);
    if (!slot || !sh_guest_ram(frame, 0x50)) return;

    Vec3 start = sh_guest_vec(frame + 0x40);
    start.x += snow_offset();
    start.z += snow_offset();
    start.y += 1.25f;
    Vec3 end = start;
    end.y -= 4.0f;
    Vec3 hit, normal;
    if (!sh_scene_trace(s, world, start, end, trace_segment, &hit, &normal) ||
        !(normal.y >= 0.6f))
        return;

    hit.y += 0.018f;
    *slot = (GroundFlake){hit, now};
}

void sh_ground_snow(CpuState *s, uint32_t emitter,
                    void (*trace_segment)(CpuState *), void (*draw_flakes)(CpuState *)) {
    if (!sh_video_ground_snow()) {
        snow.world = 0;
        return;
    }

    uint32_t player = MEM_R32(SH_SCENE_PLAYER);
    uint32_t world = sh_scene_collision(player);
    uint64_t now = SDL_GetTicksNS();
    if (!world) return;
    if (snow.world != world || now - snow.last_draw > flake_lifetime) {
        memset(&snow, 0, sizeof(snow));
        snow.world = world;
        snow.random = (uint32_t)now;
    }
    /* Overlapping native weather volumes only need one ground effect. */
    if (snow.owner != emitter && now - snow.last_draw < 250000000u && snow.owner) return;
    snow.owner = emitter;
    snow.last_draw = now;

    enum { PARTICLE_LIST = 0x150, SCRATCH = PARTICLE_LIST + GROUND_FLAKES * SNOW_PARTICLE_STRIDE };
    uint32_t stack = s->r[29] - SCRATCH;
    if (!sh_guest_ram(stack, SCRATCH) || !sh_guest_ram(emitter, SNOW_OBJECT_SIZE)) return;

    /* Complete the collision query before placing draw data on the guest stack. */
    spawn_ground_flake(s, player, world, now, trace_segment);

    unsigned count = 0;
    for (unsigned i = 0; i < GROUND_FLAKES; i++) {
        uint64_t age = now - snow.flakes[i].born;
        if (!snow.flakes[i].born || age >= flake_lifetime) continue;
        uint32_t particle = stack + PARTICLE_LIST + count * SNOW_PARTICLE_STRIDE;
        sh_guest_write_vec(particle, snow.flakes[i].position);
        /* The snow renderer uses the upper bits of this counter as fade. */
        MEM_W32(particle + 12, (uint32_t)(256 + age * 704 / flake_lifetime) << 16);
        count++;
    }
    if (!count) return;

    /* Draw a small extra list with the original snow texture, clipping and
       depth test. The native falling flakes keep their own positions. */
    memcpy(SR_HOST(stack), SR_HOST(emitter), SNOW_OBJECT_SIZE);
    MEM_W32(stack + SNOW_PARTICLES, stack + PARTICLE_LIST);
    MEM_W32(stack + SNOW_PARTICLE_COUNT, count);
    float radius = 0.016f;
    memcpy(SR_HOST(stack + SNOW_PARTICLE_SIZE), &radius, sizeof(radius));

    const CpuState saved = *s;
    uint32_t saved_pc = sh_guest_pc;
    s->r[29] = stack;
    s->r[4] = stack;
    s->r[5] = 0;
    s->f[12] = 0.25f;
    s->f[13] = 10.0f;
    draw_flakes(s);
    *s = saved;
    sh_guest_pc = saved_pc;
}
