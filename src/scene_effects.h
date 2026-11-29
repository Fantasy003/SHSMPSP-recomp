#ifndef SH_SCENE_EFFECTS_H
#define SH_SCENE_EFFECTS_H

#include "recomp.h"
#include <stdbool.h>

typedef struct {
    float x, y, z;
} Vec3;

enum { SH_SCENE_PLAYER = 0x08bed24c };

static inline bool sh_guest_ram(uint32_t address, unsigned size) {
    return SR_PHYS(address) - SR_RAM_BASE <= 0x04000000u - size;
}

static inline float sh_guest_float(uint32_t address) {
    uint32_t bits = MEM_R32(address);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static inline Vec3 sh_guest_vec(uint32_t address) {
    return (Vec3){sh_guest_float(address), sh_guest_float(address + 4), sh_guest_float(address + 8)};
}

static inline void sh_guest_write_vec(uint32_t address, Vec3 value) {
    memcpy(SR_HOST(address), &value, sizeof(value));
}

uint32_t sh_scene_collision(uint32_t player);
bool sh_scene_trace(CpuState *s, uint32_t world, Vec3 start, Vec3 end,
                    void (*trace_segment)(CpuState *), Vec3 *hit, Vec3 *normal);

#endif
