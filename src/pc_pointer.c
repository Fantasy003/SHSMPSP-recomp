#include "scene_effects.h"
#include "pc_controls.h"
#include "video_options.h"
#include "gpu_sdl3vk/sdl3vk.h"

#include <math.h>

/* Object layout for the US PSP build. */
enum {
    HUD = 0x08b47100,
    HUD_CURSOR = 0xec0,
    LOOK_AROUND_ACTIVE = 0x18b,
    SCENE_CAMERA = 0x08bed244,
    PLAYER_INPUT_ENABLED = 0x1319,
    PLAYER_TORCH_ON = 0x1424,
    PLAYER_AIM_TARGET = 0x17a0,
    PLAYER_SCRIPTED_CAMERA = 0x1741,
    PLAYER_SCRIPTED_BEAM = 0x17c6,
    ENGINE_FIXED_DELTA = 0x08b4bfd1,
    TORCH_ON = 0x160,
    TORCH_ACTIVE = 0x164,
};

typedef struct {
    Vec3 x, y, z, offset;
} CameraProjection;

static unsigned active_cinematics;

void sh_pc_cinematic_state(unsigned playing) {
    /* The guest starts and stops each IGC once through its playing flag.
       Some IGCs leave the gameplay camera and player input active. */
    if (playing) ++active_cinematics;
    else if (active_cinematics) --active_cinematics;
}

static uint32_t hand_cursor(void) {
    uint32_t hud = MEM_R32(HUD);
    uint32_t cursor = hud + HUD_CURSOR;
    if (!sh_guest_ram(cursor, 0x90) || !MEM_R32(cursor + 0x10)) return 0;
    uint32_t node = MEM_R32(cursor + 4);
    if (!sh_guest_ram(node, 8)) return 0;
    uint32_t style = MEM_R32(node + 4);
    return style >= 2 && style < 12 ? cursor : 0;
}

static bool gameplay_camera(uint32_t camera) {
    uint32_t player = MEM_R32(SH_SCENE_PLAYER);
    return camera && player && MEM_R32(HUD) && camera == MEM_R32(SCENE_CAMERA) &&
           sh_guest_ram(camera, 0x18) && MEM_R32(camera + 0x14) == 1 &&
           sh_guest_ram(player, PLAYER_SCRIPTED_CAMERA + 1) &&
           MEM_R8(player + PLAYER_INPUT_ENABLED) && !MEM_R8(player + PLAYER_SCRIPTED_CAMERA) &&
           !hand_cursor();
}

bool sh_pc_high_rate(void) {
    /* In-engine cutscenes, scripted cameras and fixed-delta mode use PSP timing. */
    return sh_video_fps_limit() == 120 && !active_cinematics &&
           sdl3vk_world_presented() && !MEM_R8(ENGINE_FIXED_DELTA) &&
           gameplay_camera(MEM_R32(SCENE_CAMERA));
}

void sh_pc_gameplay_delta(CpuState *s) {
    /* The main simulation clamps its measured delta to at least 1/60 s.
       On the 120 FPS path, let shorter intervals reach the same integrator.
       Keep a positive floor because the native timer counts milliseconds. */
    if (s->r[31] == 0x089d7f90u && sched_high_rate_active())
        s->f[14] = 0.001f;
}

void sh_pc_gameplay_fov(CpuState *s) {
    unsigned fov = sh_video_fov();
    if (!fov || !gameplay_camera(s->r[5])) return;
    /* This caller supplies the unmodified view-window tangent every update.
       RenderWare still rebuilds both axes, the frustum and the projection. */
    if (isfinite(s->f[12]) && s->f[12] > 0.0f)
        s->f[12] *= 1.0f + 0.004f * fov;
}

void sh_pc_draw_distance(CpuState *s, void (*set_far)(CpuState *)) {
    static uint32_t previous_camera;
    static float native_far, applied_far;
    unsigned lod = sh_video_lod();
    uint32_t camera = MEM_R32(SCENE_CAMERA);
    if ((!lod && !previous_camera) || !camera || !sh_guest_ram(camera, 0x88)) {
        previous_camera = 0;
        return;
    }

    float current = sh_guest_float(camera + 0x84);
    if (camera != previous_camera || current != applied_far) native_far = current;
    if (!isfinite(native_far) || native_far <= 4.0f || native_far > 500.0f) return;
    if (!gameplay_camera(camera)) lod = SH_LOD_ORIGINAL;
    static const float scale[] = {1.0f, 0.72f, 1.35f};
    float far = native_far * scale[lod];
    if (far != current) {
        CpuState call = *s;
        call.r[4] = camera;
        call.f[12] = far;
        set_far(&call);
    }
    previous_camera = lod ? camera : 0;
    applied_far = far;
}

void sh_pc_reset_scene_projection(void) {
    sdl3vk_set_scene_wide(1.0f);
    sdl3vk_set_gameplay_camera(false);
}

void sh_pc_camera_aspect(CpuState *s) {
    /* Apply after the native setter computes both axes for the camera manager.
       Reflections, copies, and camera initialization use the same RW setter. */
    if (s->r[31] != 0x089cd5d8u || MEM_R32(s->r[29] + 0x18) != 0x08908528u) return;
    float wide = 1.0f;
    bool gameplay = gameplay_camera(s->r[16]) && isfinite(s->f[12]) && s->f[12] > 0.0f;
    if (gameplay) {
        wide = sdl3vk_wide_scale();
        s->f[12] *= wide;
    }
    sdl3vk_set_scene_wide(wide);
    sdl3vk_set_gameplay_camera(gameplay);
}

ShHandMode sh_pc_hand_mode(void) {
    uint32_t cursor = hand_cursor();
    if (!cursor) return SH_HAND_HIDDEN;
    return MEM_R8(cursor + 0x24) ? SH_HAND_PINNED : SH_HAND_POINTING;
}

void sh_pc_pointer_sample(uint32_t pad) {
    float x, y;
    if (!sdl3vk_mouse_pointer(&x, &y, NULL)) return;
    uint32_t cursor = hand_cursor();
    if (!cursor || MEM_R8(cursor + 0x24)) return;

    /* The hand sprite and the puzzle's world-space hit tests consume the
       same native screen coordinates. Cross remains the grab button. */
    const float position[2] = {x * 480.0f, y * 272.0f};
    memcpy(SR_HOST(pad + 0x28), position, sizeof(position));
}

void sh_pc_scene_camera(CpuState *s, uint32_t camera) {
    if (!MEM_R8(camera + LOOK_AROUND_ACTIVE) || sh_pc_hand_mode() != SH_HAND_HIDDEN) return;
    float x, y;
    if (!sdl3vk_scene_look(&x, &y, false)) return;

    /* Replace the direction read by this camera. Its original range, easing
       and scripted transitions still apply. */
    s->f[13] = x;
    s->f[14] = y;
    memcpy(SR_HOST(camera + 0x118), &x, sizeof(x));
    memcpy(SR_HOST(camera + 0x11c), &y, sizeof(y));
}

void sh_pc_pov_look(CpuState *s) {
    if (sh_pc_hand_mode() != SH_HAND_HIDDEN) return;
    float x, y;
    if (!sdl3vk_scene_look(&x, &y, true)) return;

    /* The cinematic POV camera has already chosen its interactive branch.
       Substitute its stick input before the native turn speed and limits. */
    s->f[24] = x * s->f[30];
    s->f[26] = y * s->f[30];
    if (sh_controls()->device == SH_KEYBOARD)
        s->r[2] = 0; /* The PC mouse setting supplies the pitch direction. */
}

void sh_mouse_hand(uint32_t cursor) {
    float x, y;
    if (!sdl3vk_mouse_pointer(&x, &y, NULL)) return;
    uint32_t hud = MEM_R32(HUD);
    if (!hud || cursor != hud + HUD_CURSOR || !sh_guest_ram(cursor, 0x90) ||
        !MEM_R32(cursor + 0x10) || MEM_R8(cursor + 0x24))
        return;

    uint32_t style = MEM_R32(cursor + 4);
    if (!style || !sh_guest_ram(style, 8) || MEM_R32(style + 4) >= 12) return;

    /* Hit testing and the sprite renderer share these coordinates. */
    const float position[2] = {x * 480.0f, y * 272.0f};
    memcpy(SR_HOST(cursor + 0x1c), position, sizeof(position));
}

static Vec3 sub(Vec3 a, Vec3 b) {
    return (Vec3){a.x - b.x, a.y - b.y, a.z - b.z};
}

static Vec3 cross(Vec3 a, Vec3 b) {
    return (Vec3){a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

static float dot(Vec3 a, Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static int normalize(Vec3 *v) {
    float length_sq = dot(*v, *v);
    if (!isfinite(length_sq) || length_sq < 1e-8f) return 0;
    float scale = 1.0f / sqrtf(length_sq);
    *v = (Vec3){v->x * scale, v->y * scale, v->z * scale};
    return 1;
}

static Vec3 unproject(const CameraProjection *view, Vec3 px, Vec3 py, Vec3 pz,
                      float x, float y, float depth, float inv_det) {
    Vec3 p = sub((Vec3){x * depth, y * depth, depth}, view->offset);
    return (Vec3){
        (p.x * px.x + p.y * py.x + p.z * pz.x) * inv_det,
        (p.x * px.y + p.y * py.y + p.z * pz.y) * inv_det,
        (p.x * px.z + p.y * py.z + p.z * pz.z) * inv_det,
    };
}

typedef struct {
    Vec3 target, end, depth_axis;
} MouseAim;

static bool mouse_target(CpuState *s, uint32_t player,
                         void (*trace_segment)(CpuState *), MouseAim *result) {
    static struct {
        uint64_t frame;
        uint32_t camera, world;
        float x, y;
        Vec3 target;
        CameraProjection projection;
        int valid;
    } aim;
    float x, y;
    uint64_t frame;
    if (!sdl3vk_torch_pointer(&x, &y, &frame)) return false;
    uint32_t camera = MEM_R32(SCENE_CAMERA);
    if (!sh_guest_ram(player, PLAYER_SCRIPTED_BEAM + 1) || !sh_guest_ram(camera, 0x88) ||
        !MEM_R8(player + PLAYER_INPUT_ENABLED) ||
        MEM_R8(player + PLAYER_SCRIPTED_CAMERA) || MEM_R8(player + PLAYER_SCRIPTED_BEAM) ||
        MEM_R32(camera + 0x14) != 1)
        return false;

    uint32_t world = sh_scene_collision(player);

    /* RenderWare's view matrix maps world points to (u*z, v*z, z). Inverting
       that transform uses the actual camera viewport, including its offsets. */
    uint32_t view = camera + 0x20;
    CameraProjection projection = {
        {sh_guest_float(view),     sh_guest_float(view + 0x10), sh_guest_float(view + 0x20)},
        {sh_guest_float(view + 4), sh_guest_float(view + 0x14), sh_guest_float(view + 0x24)},
        {sh_guest_float(view + 8), sh_guest_float(view + 0x18), sh_guest_float(view + 0x28)},
        sh_guest_vec(view + 0x30),
    };
    Vec3 px = cross(projection.y, projection.z);
    Vec3 py = cross(projection.z, projection.x);
    Vec3 pz = cross(projection.x, projection.y);
    float det = dot(projection.x, px);
    float near = sh_guest_float(camera + 0x80);
    float far = fminf(sh_guest_float(camera + 0x84), 20.0f);
    if (!isfinite(det) || fabsf(det) < 1e-6f || !(near > 0.0f && near < far)) return false;

    float inv_det = 1.0f / det;
    Vec3 end = unproject(&projection, px, py, pz, x, y, far, inv_det);
    /* The animation, torch and projected shadows can share one trace. */
    if (!aim.valid || aim.frame != frame || aim.camera != camera || aim.world != world ||
        aim.x != x || aim.y != y || memcmp(&aim.projection, &projection, sizeof(projection))) {
        Vec3 start = unproject(&projection, px, py, pz, x, y, near, inv_det);
        aim.target = end;
        sh_scene_trace(s, world, start, end, trace_segment, &aim.target, NULL);
        aim.frame = frame;
        aim.camera = camera;
        aim.world = world;
        aim.x = x;
        aim.y = y;
        aim.projection = projection;
        aim.valid = 1;
    }

    *result = (MouseAim){aim.target, end, projection.z};
    return true;
}

void sh_mouse_torch_pose(CpuState *s, uint32_t player, void (*trace_segment)(CpuState *)) {
    if (!sh_video_torch_pose() || player != MEM_R32(SH_SCENE_PLAYER) ||
        !MEM_R8(player + PLAYER_TORCH_ON))
        return;

    MouseAim aim;
    if (mouse_target(s, player, trace_segment, &aim))
        sh_guest_write_vec(player + PLAYER_AIM_TARGET, aim.target);
}

void sh_mouse_torch(CpuState *s, uint32_t torch, uint32_t matrix,
                    void (*trace_segment)(CpuState *)) {
    if (!MEM_R8(torch + TORCH_ON) || !MEM_R8(torch + TORCH_ACTIVE)) return;

    MouseAim aim;
    if (!mouse_target(s, MEM_R32(SH_SCENE_PLAYER), trace_segment, &aim))
        return;

    Vec3 origin = sh_guest_vec(matrix + 0x30);
    Vec3 forward = sub(aim.target, origin);
    /* A nearby hit can be between the camera and Harry's hand. */
    if (dot(forward, aim.depth_axis) < 0.05f) forward = sub(aim.end, origin);
    if (!normalize(&forward)) return;
    Vec3 right = cross(sh_guest_vec(matrix + 0x10), forward);
    if (!normalize(&right)) return;

    sh_guest_write_vec(matrix, right);
    sh_guest_write_vec(matrix + 0x10, cross(forward, right));
    sh_guest_write_vec(matrix + 0x20, forward);
}
