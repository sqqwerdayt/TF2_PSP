#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspctrl.h>
#include <pspaudio.h>
#include <pspiofilemgr.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>
#include <math.h>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

PSP_MODULE_INFO("TF2_PSP", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define BUF_WIDTH 512
#define SCR_WIDTH 480
#define SCR_HEIGHT 272

#define COL_WHITE 0xFFFFFFFF
#define COL_GRAY 0xFFBBBBBB
#define COL_DARK 0xFF555555
#define COL_ORANGE 0xFF1D6BE8
#define COL_DARKBTN 0xFF3A3E44
#define COL_PANEL 0xEE1B1D21
#define COL_BORDER 0xFF4A4E54
#define COL_BLU 0xFFD07030
#define COL_RED 0xFF3535D0
#define COL_CREAM 0xFFD8E6EE

typedef struct { float u, v; short x, y, z; } TexVertex;
typedef struct { unsigned int color; short x, y, z; } ColorVertex;
typedef struct { unsigned int color; float x, y, z; } Vertex3D;
typedef struct { unsigned int* data; int width; int height; } Texture;
typedef struct { float x, y, z, sx, sy, sz; unsigned int ct, cs; int gate_team; } MapBox;
typedef struct { float x, y, z; int timer; } PickupBox;
typedef struct { float x, y, z, vx, vy, vz; int active, team; } Rocket;
typedef struct { float x, y, z; int timer; } Explosion;
typedef struct { float x, y, z; int team, cd; } Locker;
typedef struct {
    int active, team, cls, hp, max_hp, ammo, max_ammo;
    int dead_timer, fire_cd, has_intel, wp;
    float x, y, z, yaw, walk;
} Bot;

MapBox* map_boxes = NULL;
int map_count = 0;
PickupBox* ammo_boxes = NULL;
PickupBox* health_boxes = NULL;
Rocket* rockets = NULL;
Explosion* explosions = NULL;
Locker* lockers = NULL;
int current_map = 0;

#define MAX_VBUF_VERTS 65000
Vertex3D* vbuf_base = NULL;
int vbuf_offset = 0;

float spawn_blu_x = -10.5f, spawn_blu_z = -28.0f, spawn_blu_yaw = -1.5708f;
float spawn_red_x = 10.5f, spawn_red_z = 28.0f, spawn_red_yaw = 1.5708f;
float gate_blu_x = -5.0f, gate_blu_z = -28.0f;
float gate_red_x = 5.0f, gate_red_z = 28.0f;
float intel_blu_x = 8.0f, intel_blu_y = 1.18f, intel_blu_z = -38.0f;
float intel_red_x = -8.0f, intel_red_y = 1.18f, intel_red_z = 38.0f;

volatile int bgm_play = 0;
volatile int bgm_quit = 0;
short* bgm_pcm = NULL;
int bgm_samples = 0;

void load_class_wav() {
    const char* names[] = { "music.wav", "class.wav", "theme.wav", "sound.wav" };
    SceUID fd = -1;
    for (int i = 0; i < 4; i++) {
        fd = sceIoOpen(names[i], PSP_O_RDONLY, 0777);
        if (fd >= 0) break;
    }
    if (fd < 0) return;
    int size = sceIoLseek32(fd, 0, PSP_SEEK_END);
    sceIoLseek32(fd, 0, PSP_SEEK_SET);
    if (size <= 44 || size > 12 * 1024 * 1024) { sceIoClose(fd); return; }
    unsigned char* raw = (unsigned char*)malloc(size);
    if (!raw) { sceIoClose(fd); return; }
    sceIoRead(fd, raw, size);
    sceIoClose(fd);

    int pos = 12, ch = 2, bits = 16, data_off = 44, data_sz = size - 44;
    while (pos + 8 < size) {
        unsigned int id = *(unsigned int*)(raw + pos);
        unsigned int csz = *(unsigned int*)(raw + pos + 4);
        if (id == 0x20746D66 && pos + 24 <= size) {
            ch = *(short*)(raw + pos + 10);
            bits = *(short*)(raw + pos + 22);
        } else if (id == 0x61746164) {
            data_off = pos + 8;
            data_sz = csz;
            if (data_off + data_sz > size) data_sz = size - data_off;
            break;
        }
        pos += 8 + csz + (csz & 1);
    }
    if (bits != 16 || (ch != 1 && ch != 2) || data_sz <= 0) { free(raw); return; }
    int frames = data_sz / (2 * ch);
    bgm_pcm = (short*)memalign(64, frames * 4);
    if (!bgm_pcm) { free(raw); return; }
    short* src = (short*)(raw + data_off);
    for (int i = 0; i < frames; i++) {
        if (ch == 2) { bgm_pcm[i * 2] = src[i * 2]; bgm_pcm[i * 2 + 1] = src[i * 2 + 1]; }
        else { bgm_pcm[i * 2] = src[i]; bgm_pcm[i * 2 + 1] = src[i]; }
    }
    bgm_samples = frames;
    free(raw);
}

int bgm_thread(SceSize args, void* argp) {
    int ch = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, 1024, PSP_AUDIO_FORMAT_STEREO);
    short* silence = (short*)memalign(64, 1024 * 4);
    memset(silence, 0, 1024 * 4);
    int cur = 0;
    while (!bgm_quit) {
        if (bgm_play && bgm_pcm && bgm_samples > 1024) {
            if (cur + 1024 > bgm_samples) cur = 0;
            sceAudioOutputPannedBlocking(ch, PSP_AUDIO_VOLUME_MAX, PSP_AUDIO_VOLUME_MAX, bgm_pcm + cur * 2);
            cur += 1024;
        } else {
            cur = 0;
            sceAudioOutputPannedBlocking(ch, 0, 0, silence);
        }
    }
    sceAudioChRelease(ch);
    free(silence);
    return 0;
}

void add_box(float x, float y, float z, float sx, float sy, float sz, unsigned int ct, unsigned int cs, int gate_team) {
    if (map_count >= 150 || !map_boxes) return;
    MapBox* b = map_boxes + map_count++;
    b->x = x; b->y = y; b->z = z; b->sx = sx; b->sy = sy; b->sz = sz; b->ct = ct; b->cs = cs; b->gate_team = gate_team;
}

void set_pickup_pair(int i, float ax, float ay, float az, float hx, float hy, float hz) {
    ammo_boxes[i] = (PickupBox){ ax, ay, az, 0 };
    health_boxes[i] = (PickupBox){ hx, hy, hz, 0 };
}

void set_locker(int i, float x, float y, float z, int team) {
    lockers[i] = (Locker){ x, y, z, team, 0 };
}

void build_turbine_map() {
    map_count = 0;
    unsigned int flr = 0xFF686868, w_neu = 0xFF8A8E94, w_blu = 0xFF9A6848, w_red = 0xFF48489A;
    unsigned int ceil_c = 0xFF4A4D52, turb_t = 0xFF50555C, turb_s = 0xFF35383D, met = 0xFF7A828A;
    unsigned int gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;
    spawn_blu_x = -10.5f; spawn_blu_z = -28.0f; spawn_blu_yaw = -1.5708f;
    spawn_red_x = 10.5f;  spawn_red_z = 28.0f;  spawn_red_yaw = 1.5708f;
    gate_blu_x = -5.0f;   gate_blu_z = -28.0f;
    gate_red_x = 5.0f;    gate_red_z = 28.0f;
    intel_blu_x = 8.0f;   intel_blu_y = 1.18f;  intel_blu_z = -38.0f;
    intel_red_x = -8.0f;  intel_red_y = 1.18f;  intel_red_z = 38.0f;

    add_box(0, -0.5f, 0, 28, 1, 32, flr, w_neu, 0);
    add_box(0, 9.5f, 0, 28, 1, 32, ceil_c, ceil_c, 0);
    add_box(-14.5f, 4.5f, 0, 1, 10, 32, w_neu, w_neu, 0);
    add_box(14.5f, 4.5f, 0, 1, 10, 32, w_neu, w_neu, 0);
    add_box(-5.5f, 2.2f, -4.5f, 3.6f, 4.4f, 3.6f, turb_t, turb_s, 0);
    add_box(-5.5f, 2.2f, -4.5f, 4.4f, 4.0f, 2.4f, turb_t, turb_s, 0);
    add_box(-5.5f, 2.2f, -4.5f, 2.4f, 4.0f, 4.4f, turb_t, turb_s, 0);
    add_box(5.5f, 2.2f, 4.5f, 3.6f, 4.4f, 3.6f, turb_t, turb_s, 0);
    add_box(5.5f, 2.2f, 4.5f, 4.4f, 4.0f, 2.4f, turb_t, turb_s, 0);
    add_box(5.5f, 2.2f, 4.5f, 2.4f, 4.0f, 4.4f, turb_t, turb_s, 0);
    add_box(-11.5f, 2.8f, 0, 5, 0.4f, 18, met, w_neu, 0);
    add_box(11.5f, 2.8f, 0, 5, 0.4f, 18, met, w_neu, 0);
    for (int s = 0; s < 7; s++) {
        add_box(-11.5f, 0.2f + s * 0.4f, 9.5f + s * 0.7f, 4.5f, 0.4f, 0.8f, met, w_neu, 0);
        add_box(11.5f, 0.2f + s * 0.4f, -9.5f - s * 0.7f, 4.5f, 0.4f, 0.8f, met, w_neu, 0);
    }
    add_box(-9.0f, 1.1f, 6.0f, 2.6f, 2.2f, 4.5f, COL_RED, 0xFF282888, 0);
    add_box(9.0f, 1.1f, -6.0f, 2.6f, 2.2f, 4.5f, COL_BLU, 0xFF884828, 0);
    add_box(-9.0f, 4.5f, -16.0f, 10, 9, 1, w_blu, w_blu, 0);
    add_box(9.0f, 4.5f, -16.0f, 10, 9, 1, w_blu, w_blu, 0);
    add_box(0.0f, 6.8f, -16.0f, 8, 4.4f, 1, w_blu, w_blu, 0);
    add_box(-9.0f, 4.5f, 16.0f, 10, 9, 1, w_red, w_red, 0);
    add_box(9.0f, 4.5f, 16.0f, 10, 9, 1, w_red, w_red, 0);
    add_box(0.0f, 6.8f, 16.0f, 8, 4.4f, 1, w_red, w_red, 0);

    add_box(0, -0.5f, -29, 28, 1, 26, flr, w_blu, 0);
    add_box(0, 8.5f, -29, 28, 1, 26, ceil_c, ceil_c, 0);
    add_box(-14.5f, 4.0f, -29, 1, 9, 26, w_blu, w_blu, 0);
    add_box(14.5f, 4.0f, -29, 1, 9, 26, w_blu, w_blu, 0);
    add_box(0, 4.0f, -42.5f, 28, 9, 1, w_blu, w_blu, 0);
    add_box(-5.0f, 4.0f, -21.0f, 1, 8, 10, w_blu, w_blu, 0);
    add_box(-5.0f, 6.2f, -28.0f, 1, 3.6f, 4, w_blu, w_blu, 0);
    add_box(-5.0f, 4.0f, -32.0f, 1, 8, 4, w_blu, w_blu, 0);
    add_box(-9.5f, 4.0f, -34.0f, 9, 8, 1, w_blu, w_blu, 0);
    add_box(-5.0f, 2.2f, -28.0f, 0.6f, 4.4f, 4.0f, gate_b, gate_b, 1);
    add_box(8.0f, 4.0f, -31.0f, 12, 8, 1, w_blu, w_blu, 0);
    add_box(8.0f, 0.5f, -38.0f, 3.0f, 1.0f, 1.6f, met, w_neu, 0);
    add_box(8.0f, 0.02f, -38.0f, 5.2f, 0.04f, 3.8f, COL_BLU, COL_DARK, 0);

    add_box(0, -0.5f, 29, 28, 1, 26, flr, w_red, 0);
    add_box(0, 8.5f, 29, 28, 1, 26, ceil_c, ceil_c, 0);
    add_box(-14.5f, 4.0f, 29, 1, 9, 26, w_red, w_red, 0);
    add_box(14.5f, 4.0f, 29, 1, 9, 26, w_red, w_red, 0);
    add_box(0, 4.0f, 42.5f, 28, 9, 1, w_red, w_red, 0);
    add_box(5.0f, 4.0f, 21.0f, 1, 8, 10, w_red, w_red, 0);
    add_box(5.0f, 6.2f, 28.0f, 1, 3.6f, 4, w_red, w_red, 0);
    add_box(5.0f, 4.0f, 32.0f, 1, 8, 4, w_red, w_red, 0);
    add_box(9.5f, 4.0f, 34.0f, 9, 8, 1, w_red, w_red, 0);
    add_box(5.0f, 2.2f, 28.0f, 0.6f, 4.4f, 4.0f, gate_r, gate_r, 2);
    add_box(-8.0f, 4.0f, 31.0f, 12, 8, 1, w_red, w_red, 0);
    add_box(-8.0f, 0.5f, 38.0f, 3.0f, 1.0f, 1.6f, met, w_neu, 0);
    add_box(-8.0f, 0.02f, 38.0f, 5.2f, 0.04f, 3.8f, COL_RED, COL_DARK, 0);

    set_locker(0, -13.4f, 1.2f, -24.0f, 1);
    set_locker(1, 13.4f, 1.2f, 24.0f, 2);
    set_pickup_pair(0, -11.5f, 0.35f, 12.5f, -10.1f, 0.35f, 12.5f);
    set_pickup_pair(1, 11.5f, 0.35f, -12.5f, 10.1f, 0.35f, -12.5f);
    set_pickup_pair(2, 0.0f, 0.35f, -22.0f, 1.4f, 0.35f, -22.0f);
    set_pickup_pair(3, 0.0f, 0.35f, 22.0f, -1.4f, 0.35f, 22.0f);
    set_pickup_pair(4, 5.5f, 0.35f, -38.0f, 5.5f, 0.35f, -36.6f);
    set_pickup_pair(5, -5.5f, 0.35f, 38.0f, -5.5f, 0.35f, 36.6f);
}

void build_2fort_map() {
    map_count = 0;
    unsigned int dirt = 0xFF4A6075, water = 0xFF886530, wood_t = 0xFF3D5E82, wood_s = 0xFF28405C;
    unsigned int blu_w = 0xFF9C6A48, red_w = 0xFF48489C, conc = 0xFF787C82, met = 0xFF60666E;
    unsigned int gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;
    spawn_blu_x = -11.0f; spawn_blu_z = -25.5f; spawn_blu_yaw = -1.5708f;
spawn_red_x = 11.0f;  spawn_red_z = 25.5f;  spawn_red_yaw = 1.5708f;
gate_blu_x = -5.5f;   gate_blu_z = -25.5f;
gate_red_x = 5.5f;    gate_red_z = 25.5f;
intel_blu_x = 8.0f;   intel_blu_y = 1.18f;  intel_blu_z = -38.0f;
intel_red_x = -8.0f;  intel_red_y = 1.18f;  intel_red_z = 38.0f;
add_box(0, -1.5f, 0, 32, 1, 20, water, water, 0);
add_box(-16.5f, 4.0f, 0, 1, 12, 20, dirt, dirt, 0);
add_box(16.5f, 4.0f, 0, 1, 12, 20, dirt, dirt, 0);
for (int s = 0; s < 4; s++) {
add_box(-11.0f, -0.85f + s * 0.25f, -7.0f - s * 0.7f, 4.0f, 0.3f, 0.8f, conc, conc, 0);
add_box(11.0f, -0.85f + s * 0.25f, 7.0f + s * 0.7f, 4.0f, 0.3f, 0.8f, conc, conc, 0);
}
add_box(0, -0.2f, 0, 6.4f, 0.4f, 20.0f, wood_t, wood_s, 0);
add_box(0, 3.2f, 0, 7.0f, 0.4f, 20.0f, wood_t, wood_s, 0);
add_box(-3.0f, 1.5f, -6.0f, 0.4f, 3.0f, 4.0f, wood_s, wood_s, 0);
add_box(-3.0f, 1.5f, 6.0f, 0.4f, 3.0f, 4.0f, wood_s, wood_s, 0);
add_box(3.0f, 1.5f, -6.0f, 0.4f, 3.0f, 4.0f, wood_s, wood_s, 0);
add_box(3.0f, 1.5f, 6.0f, 0.4f, 3.0f, 4.0f, wood_s, wood_s, 0);
add_box(0, -0.5f, -27, 32, 1, 34, conc, blu_w, 0);
add_box(-16.5f, 4.5f, -27, 1, 11, 34, blu_w, blu_w, 0);
add_box(16.5f, 4.5f, -27, 1, 11, 34, blu_w, blu_w, 0);
add_box(0, 4.5f, -44.5f, 32, 11, 1, blu_w, blu_w, 0);
add_box(-9.5f, 2.0f, -10.5f, 13, 4, 1, blu_w, blu_w, 0);
add_box(9.5f, 2.0f, -10.5f, 13, 4, 1, blu_w, blu_w, 0);
add_box(0, 3.2f, -12.5f, 32, 0.4f, 4.5f, wood_t, blu_w, 0);
add_box(-8.0f, 3.9f, -10.3f, 12, 1.1f, 0.4f, wood_s, wood_s, 0);
add_box(8.0f, 3.9f, -10.3f, 12, 1.1f, 0.4f, wood_s, wood_s, 0);
for (int s = 0; s < 8; s++) add_box(12.5f, 0.2f + s * 0.4f, -21.0f + s * 0.7f, 4.0f, 0.4f, 0.8f, wood_t, wood_s, 0);
add_box(-11.0f, 4.0f, -20.0f, 12, 8, 1, blu_w, blu_w, 0);
add_box(-11.0f, 4.0f, -31.0f, 12, 8, 1, blu_w, blu_w, 0);
add_box(-11.0f, 8.2f, -25.5f, 12, 0.6f, 12, wood_t, wood_s, 0);
add_box(-5.5f, 4.0f, -22.0f, 1, 8, 4, blu_w, blu_w, 0);
add_box(-5.5f, 6.2f, -25.5f, 1, 3.6f, 3, blu_w, blu_w, 0);
add_box(-5.5f, 4.0f, -29.0f, 1, 8, 4, blu_w, blu_w, 0);
add_box(-5.5f, 2.2f, -25.5f, 0.6f, 4.4f, 3.0f, gate_b, gate_b, 1);
add_box(7.0f, 4.0f, -31.0f, 14, 8, 1, blu_w, blu_w, 0);
add_box(8.0f, 0.5f, -38.0f, 3.0f, 1.0f, 1.6f, met, conc, 0);
add_box(8.0f, 0.02f, -38.0f, 5.2f, 0.04f, 3.8f, COL_BLU, COL_DARK, 0);
add_box(0, -0.5f, 27, 32, 1, 34, conc, red_w, 0);
add_box(-16.5f, 4.5f, 27, 1, 11, 34, red_w, red_w, 0);
add_box(16.5f, 4.5f, 27, 1, 11, 34, red_w, red_w, 0);
add_box(0, 4.5f, 44.5f, 32, 11, 1, red_w, red_w, 0);
add_box(-9.5f, 2.0f, 10.5f, 13, 4, 1, red_w, red_w, 0);
add_box(9.5f, 2.0f, 10.5f, 13, 4, 1, red_w, red_w, 0);
add_box(0, 3.2f, 12.5f, 32, 0.4f, 4.5f, wood_t, red_w, 0);
add_box(-8.0f, 3.9f, 10.3f, 12, 1.1f, 0.4f, wood_s, wood_s, 0);
add_box(8.0f, 3.9f, 10.3f, 12, 1.1f, 0.4f, wood_s, wood_s, 0);
for (int s = 0; s < 8; s++) add_box(-12.5f, 0.2f + s * 0.4f, 21.0f - s * 0.7f, 4.0f, 0.4f, 0.8f, wood_t, wood_s, 0);
add_box(11.0f, 4.0f, 20.0f, 12, 8, 1, red_w, red_w, 0);
add_box(11.0f, 4.0f, 31.0f, 12, 8, 1, red_w, red_w, 0);
add_box(11.0f, 8.2f, 25.5f, 12, 0.6f, 12, wood_t, wood_s, 0);
add_box(5.5f, 4.0f, 22.0f, 1, 8, 4, red_w, red_w, 0);
add_box(5.5f, 6.2f, 25.5f, 1, 3.6f, 3, red_w, red_w, 0);
add_box(5.5f, 4.0f, 29.0f, 1, 8, 4, red_w, red_w, 0);
add_box(5.5f, 2.2f, 25.5f, 0.6f, 4.4f, 3.0f, gate_r, gate_r, 2);
add_box(-7.0f, 4.0f, 31.0f, 14, 8, 1, red_w, red_w, 0);
add_box(-8.0f, 0.5f, 38.0f, 3.0f, 1.0f, 1.6f, met, conc, 0);
add_box(-8.0f, 0.02f, 38.0f, 5.2f, 0.04f, 3.8f, COL_RED, COL_DARK, 0);
set_locker(0, -15.4f, 1.2f, -25.5f, 1);
set_locker(1, 15.4f, 1.2f, 25.5f, 2);
set_pickup_pair(0, -6.5f, -0.65f, 0.0f, -6.5f, -0.65f, 1.4f);
set_pickup_pair(1, 6.5f, -0.65f, 0.0f, 6.5f, -0.65f, -1.4f);
set_pickup_pair(2, -12.0f, 3.75f, -12.5f, -10.5f, 3.75f, -12.5f);
set_pickup_pair(3, 12.0f, 3.75f, 12.5f, 10.5f, 3.75f, 12.5f);
set_pickup_pair(4, 4.5f, 0.35f, -38.0f, 4.5f, 0.35f, -36.6f);
set_pickup_pair(5, -4.5f, 0.35f, 38.0f, -4.5f, 0.35f, 36.6f);
}
void build_doublecross_map() {
map_count = 0;
unsigned int asph = 0xFF464950, conc = 0xFF72767C, met = 0xFF5A6068, yel = 0xFF33B5E5;
unsigned int blu_w = 0xFF9C6A48, red_w = 0xFF48489C, gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;
spawn_blu_x = -11.0f; spawn_blu_z = -28.0f; spawn_blu_yaw = -1.5708f;
spawn_red_x = 11.0f;  spawn_red_z = 28.0f;  spawn_red_yaw = 1.5708f;
gate_blu_x = -5.5f;   gate_blu_z = -28.0f;
gate_red_x = 5.5f;    gate_red_z = 28.0f;
intel_blu_x = 9.0f;   intel_blu_y = 1.18f;  intel_blu_z = -38.0f;
intel_red_x = -9.0f;  intel_red_y = 1.18f;  intel_red_z = 38.0f;
add_box(0, 2.8f, 0, 8.0f, 0.5f, 24.0f, asph, met, 0);
add_box(0, 3.06f, 0, 0.35f, 0.04f, 22.0f, yel, yel, 0);
add_box(-3.8f, 3.5f, 0, 0.4f, 0.9f, 24.0f, met, met, 0);
add_box(3.8f, 3.5f, 0, 0.4f, 0.9f, 24.0f, met, met, 0);
add_box(0, -0.5f, 0, 4.4f, 0.4f, 24.0f, met, conc, 0);
add_box(0, -0.5f, -28, 32, 1, 32, conc, blu_w, 0);
add_box(-16.5f, 4.5f, -28, 1, 11, 32, blu_w, blu_w, 0);
add_box(16.5f, 4.5f, -28, 1, 11, 32, blu_w, blu_w, 0);
add_box(0, 4.5f, -44.5f, 32, 11, 1, blu_w, blu_w, 0);
add_box(-9.0f, 2.8f, -15.0f, 14, 0.5f, 6.0f, asph, blu_w, 0);
add_box(9.0f, 2.8f, -15.0f, 14, 0.5f, 6.0f, asph, blu_w, 0);
for (int s = 0; s < 8; s++) add_box(12.5f, -0.1f + s * 0.4f, -18.0f - s * 0.7f, 4.0f, 0.4f, 0.8f, met, conc, 0);
add_box(-11.0f, 4.0f, -22.5f, 12, 8, 1, blu_w, blu_w, 0);
add_box(-11.0f, 4.0f, -33.5f, 12, 8, 1, blu_w, blu_w, 0);
add_box(-11.0f, 8.2f, -28.0f, 12, 0.6f, 12, met, conc, 0);
add_box(-5.5f, 4.0f, -24.5f, 1, 8, 4, blu_w, blu_w, 0);
add_box(-5.5f, 6.2f, -28.0f, 1, 3.6f, 3, blu_w, blu_w, 0);
add_box(-5.5f, 4.0f, -31.5f, 1, 8, 4, blu_w, blu_w, 0);
add_box(-5.5f, 2.2f, -28.0f, 0.6f, 4.4f, 3.0f, gate_b, gate_b, 1);
add_box(8.0f, 4.0f, -32.0f, 14, 8, 1, blu_w, blu_w, 0);
add_box(9.0f, 0.5f, -38.0f, 3.0f, 1.0f, 1.6f, met, conc, 0);
add_box(9.0f, 0.02f, -38.0f, 5.2f, 0.04f, 3.8f, COL_BLU, COL_DARK, 0);
add_box(0, -0.5f, 28, 32, 1, 32, conc, red_w, 0);
add_box(-16.5f, 4.5f, 28, 1, 11, 32, red_w, red_w, 0);
add_box(16.5f, 4.5f, 28, 1, 11, 32, red_w, red_w, 0);
add_box(0, 4.5f, 44.5f, 32, 11, 1, red_w, red_w, 0);
add_box(-9.0f, 2.8f, 15.0f, 14, 0.5f, 6.0f, asph, red_w, 0);
add_box(9.0f, 2.8f, 15.0f, 14, 0.5f, 6.0f, asph, red_w, 0);
for (int s = 0; s < 8; s++) add_box(-12.5f, -0.1f + s * 0.4f, 18.0f + s * 0.7f, 4.0f, 0.4f, 0.8f, met, conc, 0);
add_box(11.0f, 4.0f, 22.5f, 12, 8, 1, red_w, red_w, 0);
add_box(11.0f, 4.0f, 33.5f, 12, 8, 1, red_w, red_w, 0);
add_box(11.0f, 8.2f, 28.0f, 12, 0.6f, 12, met, conc, 0);
add_box(5.5f, 4.0f, 24.5f, 1, 8, 4, red_w, red_w, 0);
add_box(5.5f, 6.2f, 28.0f, 1, 3.6f, 3, red_w, red_w, 0);
add_box(5.5f, 4.0f, 31.5f, 1, 8, 4, red_w, red_w, 0);
add_box(5.5f, 2.2f, 28.0f, 0.6f, 4.4f, 3.0f, gate_r, gate_r, 2);
add_box(-8.0f, 4.0f, 32.0f, 14, 8, 1, red_w, red_w, 0);
add_box(-9.0f, 0.5f, 38.0f, 3.0f, 1.0f, 1.6f, met, conc, 0);
add_box(-9.0f, 0.02f, 38.0f, 5.2f, 0.04f, 3.8f, COL_RED, COL_DARK, 0);
set_locker(0, -15.4f, 1.2f, -28.0f, 1);
set_locker(1, 15.4f, 1.2f, 28.0f, 2);
set_pickup_pair(0, -1.2f, 3.35f, 0.0f, 1.2f, 3.35f, 0.0f);
set_pickup_pair(1, -1.0f, 0.05f, 0.0f, 1.0f, 0.05f, 0.0f);
set_pickup_pair(2, -10.0f, 3.35f, -15.0f, -8.5f, 3.35f, -15.0f);
set_pickup_pair(3, 10.0f, 3.35f, 15.0f, 8.5f, 3.35f, 15.0f);
set_pickup_pair(4, 5.5f, 0.35f, -38.0f, 5.5f, 0.35f, -36.6f);
set_pickup_pair(5, -5.5f, 0.35f, 38.0f, -5.5f, 0.35f, 36.6f);
}
void build_selected_map(int m) {
if (!map_boxes) map_boxes = (MapBox*)malloc(150 * sizeof(MapBox));
if (!ammo_boxes) ammo_boxes = (PickupBox*)malloc(6 * sizeof(PickupBox));
if (!health_boxes) health_boxes = (PickupBox*)malloc(6 * sizeof(PickupBox));
if (!rockets) rockets = (Rocket*)malloc(8 * sizeof(Rocket));
if (!explosions) explosions = (Explosion*)malloc(8 * sizeof(Explosion));
if (!lockers) lockers = (Locker*)malloc(2 * sizeof(Locker));
for (int i = 0; i < 8; i++) { rockets[i].active = 0; explosions[i].timer = 0; }
if (m == 0) build_turbine_map();
else if (m == 1) build_2fort_map();
else build_doublecross_map();
}
Texture* load_texture(const char* filename) {
    int w, h, ch;
    unsigned char* img = stbi_load(filename, &w, &h, &ch, 4);
    if (!img) return NULL;
    int tw = 1, th = 1;
    while (tw < w) tw <<= 1;
    while (th < h) th <<= 1;
    Texture* tex = (Texture*)malloc(sizeof(Texture));
    tex->width = tw; tex->height = th;
    tex->data = (unsigned int*)memalign(16, tw * th * 4);
    memset(tex->data, 0, tw * th * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int i = (y * w + x) * 4;
            tex->data[y * tw + x] = (img[i+3] << 24) | (img[i+2] << 16) | (img[i+1] << 8) | img[i];
        }
    stbi_image_free(img);
    sceKernelDcacheWritebackAll();
    return tex;
}

void draw_rect(int x, int y, int w, int h, unsigned int color) {
    ColorVertex* v = (ColorVertex*)sceGuGetMemory(2 * sizeof(ColorVertex));
    v->color = color; v->x = x; v->y = y; v->z = 0;
    (v + 1)->color = color; (v + 1)->x = x + w; (v + 1)->y = y + h; (v + 1)->z = 0;
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
}

void draw_box_outline(int x, int y, int w, int h, unsigned int color) {
    draw_rect(x, y, w, 1, color); draw_rect(x, y + h - 1, w, 1, color);
    draw_rect(x, y, 1, h, color); draw_rect(x + w - 1, y, 1, h, color);
}

void draw_panel(int x, int y, int w, int h) {
    draw_rect(x, y, w, h, COL_PANEL);
    draw_box_outline(x, y, w, h, COL_BORDER);
}

void draw_texture(Texture* tex, int x, int y, int w, int h) {
    if (!tex) { draw_rect(x, y, w, h, 0xFF252830); return; }
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexImage(0, tex->width, tex->height, tex->width, tex->data);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    TexVertex* v = (TexVertex*)sceGuGetMemory(2 * sizeof(TexVertex));
    v->u = 0.0f; v->v = 0.0f; v->x = x; v->y = y; v->z = 0;
    (v + 1)->u = 1.0f; (v + 1)->v = 1.0f; (v + 1)->x = x + w; (v + 1)->y = y + h; (v + 1)->z = 0;
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
    sceGuDisable(GU_TEXTURE_2D);
}

void draw_text_line(int x, int y, const char* text, unsigned int color) {
    pspDebugScreenSetXY(x / 8, y / 8);
    pspDebugScreenSetTextColor(color);
    pspDebugScreenPuts(text);
}

void draw_button(int x, int y, int w, int h, const char* label, int selected) {
    draw_rect(x, y, w, h, selected ? COL_ORANGE : COL_DARKBTN);
    draw_box_outline(x, y, w, h, selected ? COL_WHITE : COL_BORDER);
    draw_text_line(x + (w - (int)strlen(label) * 8) / 2, y + (h - 8) / 2, label, COL_WHITE);
}

void set_v3d(Vertex3D* v, int idx, unsigned int col, float x, float y, float z) {
    Vertex3D* p = v + idx;
    p->color = col; p->x = x; p->y = y; p->z = z;
}

float dist_2d(float dx, float dz) {
    return sqrtf(dx * dx + dz * dz);
}

void draw_3d_box(float cx, float cy, float cz, float sx, float sy, float sz, unsigned int ct, unsigned int cs) {
    if (!vbuf_base || vbuf_offset + 36 > MAX_VBUF_VERTS) return;
    float hx = sx * 0.5f, hy = sy * 0.5f, hz = sz * 0.5f;
    unsigned int cb = (cs & 0xFF000000) | (((cs >> 1) & 0x007F7F7F));
    Vertex3D* v = vbuf_base + vbuf_offset;
    vbuf_offset += 36;
    float x0 = cx - hx, x1 = cx + hx, y0 = cy - hy, y1 = cy + hy, z0 = cz - hz, z1 = cz + hz;
    set_v3d(v, 0, ct, x0, y1, z0); set_v3d(v, 1, ct, x0, y1, z1); set_v3d(v, 2, ct, x1, y1, z1);
    set_v3d(v, 3, ct, x0, y1, z0); set_v3d(v, 4, ct, x1, y1, z1); set_v3d(v, 5, ct, x1, y1, z0);
    set_v3d(v, 6, cb, x0, y0, z0); set_v3d(v, 7, cb, x1, y0, z1); set_v3d(v, 8, cb, x0, y0, z1);
    set_v3d(v, 9, cb, x0, y0, z0); set_v3d(v,10, cb, x1, y0, z0); set_v3d(v,11, cb, x1, y0, z1);
    set_v3d(v,12, cs, x0, y0, z1); set_v3d(v,13, cs, x1, y0, z1); set_v3d(v,14, cs, x1, y1, z1);
    set_v3d(v,15, cs, x0, y0, z1); set_v3d(v,16, cs, x1, y1, z1); set_v3d(v,17, cs, x0, y1, z1);
    set_v3d(v,18, cs, x0, y0, z0); set_v3d(v,19, cs, x1, y1, z0); set_v3d(v,20, cs, x1, y0, z0);
    set_v3d(v,21, cs, x0, y0, z0); set_v3d(v,22, cs, x0, y1, z0); set_v3d(v,23, cs, x1, y1, z0);
    set_v3d(v,24, cs, x0, y0, z0); set_v3d(v,25, cs, x0, y0, z1); set_v3d(v,26, cs, x0, y1, z1);
    set_v3d(v,27, cs, x0, y0, z0); set_v3d(v,28, cs, x0, y1, z1); set_v3d(v,29, cs, x0, y1, z0);
    set_v3d(v,30, cs, x1, y0, z0); set_v3d(v,31, cs, x1, y1, z1); set_v3d(v,32, cs, x1, y0, z1);
    set_v3d(v,33, cs, x1, y0, z0); set_v3d(v,34, cs, x1, y1, z0); set_v3d(v,35, cs, x1, y1, z1);
    sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 36, 0, v);
}

void draw_briefcase(float x, float y, float z, int team, float rot) {
    unsigned int c1 = (team == 1) ? 0xFFFF9933 : 0xFF3344FF;
    unsigned int c2 = (team == 1) ? 0xFFCC6611 : 0xFF1122CC;
    sceGumPushMatrix();
    ScePspFVector3 pos = { x, y, z };
    sceGumTranslate(&pos);
    sceGumRotateY(rot);
    draw_3d_box(0, 0.0f, 0, 0.65f, 0.42f, 0.22f, c1, c2);
    draw_3d_box(0, 0.24f, 0, 0.24f, 0.08f, 0.08f, 0xFFAAAAAA, 0xFF777777);
    draw_3d_box(-0.22f, 0.21f, 0, 0.08f, 0.05f, 0.14f, 0xFFDDDDDD, 0xFF999999);
    draw_3d_box(0.22f, 0.21f, 0, 0.08f, 0.05f, 0.14f, 0xFFDDDDDD, 0xFF999999);
    sceGumPopMatrix();
}

void draw_sentry(float x, float y, float z, int team, float yaw, int fire_flash, int ghost) {
    unsigned int c1 = (team == 1) ? 0xFFFF9933 : 0xFF3344FF;
    unsigned int c2 = (team == 1) ? 0xFFAA5511 : 0xFF1122AA;
    unsigned int met = 0xFF454950, dark = 0xFF22252A;
    if (ghost) { c1 = 0x66FFCC44; c2 = 0x66CC9922; met = 0x55AAAAAA; dark = 0x55777777; }
    sceGumPushMatrix();
    ScePspFVector3 pos = { x, y, z };
    sceGumTranslate(&pos);
    draw_3d_box(0, 0.12f, 0, 0.70f, 0.10f, 0.70f, dark, dark);
    draw_3d_box(0, 0.35f, 0, 0.18f, 0.45f, 0.18f, met, dark);
    sceGumRotateY(yaw);
    draw_3d_box(0, 0.68f, 0, 0.46f, 0.38f, 0.56f, c1, c2);
    draw_3d_box(0, 0.72f, 0.36f, 0.16f, 0.16f, 0.45f, dark, dark);
    draw_3d_box(0.18f, 0.85f, 0.25f, 0.10f, 0.10f, 0.10f, 0xFF2222FF, 0xFF1111AA);
    if (fire_flash > 0 && !ghost) draw_3d_box(0, 0.72f, 0.65f, 0.24f, 0.24f, 0.24f, 0xFF44EEFF, 0xFF1188FF);
    sceGumPopMatrix();
}

void draw_character_model(int cls, int team, int uber, float walk_phase, int third_person) {
    unsigned int suit = (team == 1) ? 0xFFE08030 : 0xFF3535E0;
    unsigned int suit_d = (team == 1) ? 0xFFA05015 : 0xFF1818A0;
    unsigned int pants = (team == 1) ? 0xFF604838 : 0xFF383858;
    unsigned int skin = 0xFF8AA8D8;
    unsigned int vest = 0xFF484440, met = 0xFF45484E, dark = 0xFF22252A, white = 0xFFEEEEEE;
    if (uber > 0) {
        suit = (team == 1) ? 0xFFFFCC66 : 0xFF6666FF;
        suit_d = (team == 1) ? 0xFFFF9922 : 0xFF2222FF;
        skin = (team == 1) ? 0xFFFFDD88 : 0xFF8888FF;
        pants = suit_d; vest = suit;
    }
    float sw = sinf(walk_phase) * 0.38f;
    float bw = (cls == 4) ? 0.68f : ((cls == 1 || cls == 8) ? 0.46f : 0.56f);
    float bh = (cls == 4) ? 0.78f : 0.72f;

    if (third_person) {
        sceGumPushMatrix(); ScePspFVector3 p1 = { -0.15f, 0.68f, 0 }; sceGumTranslate(&p1); sceGumRotateX(sw);
        draw_3d_box(0, -0.32f, 0, 0.19f, 0.56f, 0.21f, pants, pants);
        draw_3d_box(0, -0.62f, 0.04f, 0.20f, 0.14f, 0.28f, dark, dark); sceGumPopMatrix();
        sceGumPushMatrix(); ScePspFVector3 p2 = { 0.15f, 0.68f, 0 }; sceGumTranslate(&p2); sceGumRotateX(-sw);
        draw_3d_box(0, -0.32f, 0, 0.19f, 0.56f, 0.21f, pants, pants);
        draw_3d_box(0, -0.62f, 0.04f, 0.20f, 0.14f, 0.28f, dark, dark); sceGumPopMatrix();

        draw_3d_box(0, 1.04f, 0, bw, bh, 0.34f, suit, suit_d);
        if (cls == 4 || cls == 5) draw_3d_box(0, 1.06f, 0.02f, bw + 0.03f, 0.52f, 0.36f, vest, vest);
        if (cls == 6) draw_3d_box(0, 1.02f, 0.02f, bw + 0.02f, 0.56f, 0.36f, 0xFF355880, 0xFF254060);
        if (cls == 7) draw_3d_box(0, 0.96f, 0, bw + 0.03f, 0.78f, 0.36f, white, 0xFFCCCCCC);
        if (cls == 8) draw_3d_box(0, 1.06f, 0.02f, bw + 0.03f, 0.54f, 0.36f, 0xFF3C4C5C, 0xFF283440);
        if (cls == 9) draw_3d_box(0, 1.18f, 0.17f, 0.16f, 0.24f, 0.04f, white, suit_d);

        draw_3d_box(0, 1.56f, 0, 0.30f, 0.32f, 0.30f, (cls == 2) ? 0xFF28282C : skin, (cls == 2) ? 0xFF1A1A1E : skin);
        if (cls == 0) { draw_3d_box(0, 1.72f, 0.04f, 0.32f, 0.08f, 0.36f, dark, dark); draw_3d_box(0.18f, 1.58f, 0.05f, 0.05f, 0.16f, 0.16f, 0xFF3399FF, 0xFF2266CC); }
        else if (cls == 1) draw_3d_box(0, 1.70f, 0, 0.36f, 0.18f, 0.36f, 0xFF425548, 0xFF2F3E34);
        else if (cls == 2) { draw_3d_box(-0.07f, 1.58f, 0.15f, 0.09f, 0.08f, 0.04f, 0xFF88AAEE, 0xFF4466AA); draw_3d_box(0.07f, 1.58f, 0.15f, 0.09f, 0.08f, 0.04f, 0xFF88AAEE, 0xFF4466AA); }
        else if (cls == 3) draw_3d_box(0, 1.70f, 0, 0.32f, 0.16f, 0.32f, 0xFF2A2A2E, 0xFF18181C);
        else if (cls == 6) draw_3d_box(0, 1.72f, 0, 0.35f, 0.14f, 0.36f, 0xFF22BBEE, 0xFF1188CC);
        else if (cls == 7) { draw_3d_box(-0.07f, 1.58f, 0.16f, 0.09f, 0.06f, 0.03f, white, met); draw_3d_box(0.07f, 1.58f, 0.16f, 0.09f, 0.06f, 0.03f, white, met); }
        else if (cls == 8) draw_3d_box(0, 1.72f, 0.02f, 0.42f, 0.06f, 0.42f, 0xFF445566, 0xFF334455);
        else if (cls == 9) draw_3d_box(0, 1.56f, 0.01f, 0.31f, 0.33f, 0.31f, suit_d, suit_d);

        sceGumPushMatrix(); ScePspFVector3 a1 = { -(bw*0.5f+0.11f), 1.32f, 0 }; sceGumTranslate(&a1); sceGumRotateX(-sw * 0.7f);
        draw_3d_box(0, -0.24f, 0, 0.16f, 0.48f, 0.16f, suit, suit_d); draw_3d_box(0, -0.50f, 0, 0.15f, 0.13f, 0.15f, (cls==2||cls==6||cls==9)?dark:skin, skin); sceGumPopMatrix();
        sceGumPushMatrix(); ScePspFVector3 a2 = { (bw*0.5f+0.11f), 1.32f, 0.08f }; sceGumTranslate(&a2); sceGumRotateX(-0.9f);
        draw_3d_box(0, -0.22f, 0, 0.16f, 0.46f, 0.16f, suit, suit_d); draw_3d_box(0, -0.46f, 0, 0.15f, 0.13f, 0.15f, (cls==2||cls==6||cls==9)?dark:skin, skin); sceGumPopMatrix();
    }
sceGumPushMatrix();
if (third_person) { ScePspFVector3 wp = { bw * 0.5f + 0.12f, 1.08f, 0.42f }; sceGumTranslate(&wp); }
if (cls == 0) { draw_3d_box(0, 0.0f, 0.10f, 0.10f, 0.14f, 0.65f, met, dark); draw_3d_box(0, 0.05f, 0.35f, 0.07f, 0.07f, 0.50f, dark, dark); }
else if (cls == 1) { draw_3d_box(0, 0.10f, 0.15f, 0.18f, 0.18f, 1.05f, 0xFF3E5240, 0xFF28382A); draw_3d_box(0, 0.10f, 0.72f, 0.21f, 0.21f, 0.14f, dark, dark); }
else if (cls == 2) { draw_3d_box(0, 0.0f, 0.15f, 0.14f, 0.16f, 0.85f, met, dark); draw_3d_box(0, 0.02f, 0.62f, 0.07f, 0.07f, 0.32f, 0xFF2288EE, 0xFF1155AA); }
else if (cls == 3) { draw_3d_box(0, 0.0f, 0.10f, 0.16f, 0.18f, 0.58f, dark, met); draw_3d_box(0, 0.02f, 0.25f, 0.22f, 0.22f, 0.26f, met, dark); }
else if (cls == 4) { draw_3d_box(0, 0.0f, 0.20f, 0.24f, 0.24f, 0.85f, dark, met); draw_3d_box(0, 0.0f, 0.72f, 0.16f, 0.16f, 0.55f, met, dark); }
else if (cls == 5) { draw_3d_box(0, -0.02f, 0.05f, 0.09f, 0.12f, 0.45f, 0xFF3A5272, 0xFF263850); draw_3d_box(0, 0.02f, 0.32f, 0.07f, 0.07f, 0.48f, met, dark); }
else if (cls == 6) { draw_3d_box(0, 0.0f, 0.10f, 0.10f, 0.14f, 0.65f, met, dark); draw_3d_box(0, 0.05f, 0.35f, 0.07f, 0.07f, 0.50f, dark, dark); }
else if (cls == 7) { draw_3d_box(0, 0.0f, 0.10f, 0.18f, 0.18f, 0.68f, white, met); draw_3d_box(0, 0.02f, 0.52f, 0.12f, 0.12f, 0.24f, suit, suit_d); }
else if (cls == 8) { draw_3d_box(0, 0.0f, 0.25f, 0.09f, 0.13f, 1.15f, 0xFF3A5272, 0xFF263850); draw_3d_box(0, 0.11f, 0.20f, 0.07f, 0.07f, 0.44f, dark, dark); }
else if (cls == 9) { draw_3d_box(0, 0.0f, 0.12f, 0.05f, 0.07f, 0.24f, dark, met); draw_3d_box(0, 0.01f, 0.34f, 0.02f, 0.04f, 0.24f, white, met); }
sceGumPopMatrix();
}
void draw_viewmodel(int cls, int team, float bob, float recoil, int pda_open, int cloak) {
unsigned int glove = (team == 1) ? 0xFF995522 : 0xFF222299;
if (cls == 2 || cls == 6 || cls == 9) glove = 0xFF25282E;
if (cloak) glove = (glove & 0x00FFFFFF) | 0x55000000;
sceGumMatrixMode(GU_PROJECTION); sceGumPushMatrix(); sceGumLoadIdentity();
sceGumPerspective(60.0f, 480.0f / 272.0f, 0.05f, 10.0f);
sceGumMatrixMode(GU_VIEW); sceGumPushMatrix(); sceGumLoadIdentity();
sceGumMatrixMode(GU_MODEL); sceGumPushMatrix(); sceGumLoadIdentity();
ScePspFVector3 pos = { 0.30f, -0.26f + sinf(bob) * 0.012f, -0.52f + recoil * 0.08f };
sceGumTranslate(&pos);
sceGumRotateX(recoil * 0.28f);
if (cls == 6 && pda_open) {
draw_3d_box(-0.08f, -0.02f, -0.10f, 0.34f, 0.24f, 0.03f, 0xFFFF9933, 0xFFCC5511);
draw_3d_box(-0.08f, -0.02f, -0.08f, 0.28f, 0.18f, 0.01f, 0xFFFFFFFF, 0xFFCCCCCC);
draw_3d_box(0.08f, -0.12f, 0.04f, 0.12f, 0.12f, 0.18f, glove, glove);
} else {
draw_3d_box(0.0f, -0.08f, 0.12f, 0.12f, 0.12f, 0.26f, glove, glove);
draw_character_model(cls, team, 0, 0.0f, 0);
}
sceGumPopMatrix();
sceGumMatrixMode(GU_VIEW); sceGumPopMatrix();
sceGumMatrixMode(GU_PROJECTION); sceGumPopMatrix();
sceGumMatrixMode(GU_MODEL);
}
int check_collision(float x, float y, float z, float r, float h, int team, float* out_ground) {
    float g = -10.0f;
    for (int i = 0; i < map_count; i++) {
        MapBox* b = map_boxes + i;
        if (b->gate_team != 0 && b->gate_team == team) continue;
        float bx0 = b->x - b->sx * 0.5f, bx1 = b->x + b->sx * 0.5f;
        float by0 = b->y - b->sy * 0.5f, by1 = b->y + b->sy * 0.5f;
        float bz0 = b->z - b->sz * 0.5f, bz1 = b->z + b->sz * 0.5f;
        if (x + r > bx0 && x - r < bx1 && z + r > bz0 && z - r < bz1) {
            if (by1 <= y + 0.55f && by1 > g) g = by1;
            if (y + h > by0 && y + 0.56f < by1) return 1;
        }
    }
    if (out_ground) *out_ground = g;
    return 0;
}

int exit_callback(int arg1, int arg2, void* common) { bgm_quit = 1; sceKernelExitGame(); return 0; }
int CallbackThread(SceSize args, void* argp) {
    int cbid = sceKernelCreateCallback("Exit Callback", exit_callback, NULL);
    sceKernelRegisterExitCallback(cbid);
    sceKernelSleepThreadCB();
    return 0;
}

int main(void) {
    SceUID thid = sceKernelCreateThread("update_thread", CallbackThread, 0x11, 0xFA0, 0, 0);
    if (thid >= 0) sceKernelStartThread(thid, 0, 0);

    load_class_wav();
    SceUID bgm_id = sceKernelCreateThread("bgm_thread", bgm_thread, 0x18, 0x2000, 0, 0);
    if (bgm_id >= 0) sceKernelStartThread(bgm_id, 0, 0);

    void* dList = memalign(16, 524288);
    void* fbp0 = (void*)0;
    void* fbp1 = (void*)(BUF_WIDTH * SCR_HEIGHT * 4);
    void* zbp  = (void*)(BUF_WIDTH * SCR_HEIGHT * 8);
    vbuf_base = (Vertex3D*)memalign(16, MAX_VBUF_VERTS * sizeof(Vertex3D));

    sceGuInit();
    sceGuStart(GU_DIRECT, dList);
    sceGuDrawBuffer(GU_PSM_8888, fbp0, BUF_WIDTH);
    sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, fbp1, BUF_WIDTH);
    sceGuDepthBuffer(zbp, BUF_WIDTH);
    sceGuOffset(2048 - (SCR_WIDTH / 2), 2048 - (SCR_HEIGHT / 2));
    sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuFrontFace(GU_CCW);
    sceGuDisable(GU_CULL_FACE);
    sceGuShadeModel(GU_SMOOTH);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);

    pspDebugScreenInitEx((void*)0x44000000, PSP_DISPLAY_PIXEL_FORMAT_8888, 0);
    pspDebugScreenEnableBackColor(0);

    Texture* bg = load_texture("bg.png");
    Texture* logo = load_texture("logo.png");
    Texture* class_tex[10] = {
        NULL, load_texture("scout.png"), load_texture("pyro.png"),
        load_texture("demoman.png"), load_texture("heavy.png"), load_texture("soldier.png"),
        load_texture("engineer.png"), load_texture("medic.png"), load_texture("sniper.png"), load_texture("spy.png")
    };

    const char* class_names[10] = { "OFFENSE", "1. SCOUT", "2. PYRO", "3. DEMOMAN", "4. HEAVY", "5. SOLDIER", "6. ENGINEER", "7. MEDIC", "8. SNIPER", "9. SPY" };
    const char* class_weapons[10] = { "", "Scattergun", "Flame Thrower", "Grenade Launcher", "Minigun", "Rocket Launcher", "Shotgun + PDA", "Medi Gun", "Sniper Rifle", "Butterfly Knife" };
    const int class_hp[10] = { 125, 125, 175, 175, 300, 200, 125, 150, 125, 125 };
    const int class_clip[10] = { 6, 6, 200, 4, 200, 4, 6, 100, 25, 1 };
    const int class_res[10] = { 32, 32, 0, 16, 0, 20, 32, 0, 0, 0 };
    const float class_spd[10] = { 0.14f, 0.185f, 0.14f, 0.13f, 0.105f, 0.115f, 0.14f, 0.15f, 0.14f, 0.15f };

    SceCtrlData pad;
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    int state = 0, modal = 0, menu_sel = 0, sub_sel = 0;
    int team = 0, player_class = 5, char_sel = 5;
    int hp = 200, max_hp = 200, clip = 4, reserve = 20;
    int fire_cd = 0, reload_timer = 0, hit_marker = 0, msg_timer = 0, respawn_timer = 0;
    int blu_caps = 0, red_caps = 0, player_has_intel = 0;
    int metal = 200, pda_open = 0, sentry_active = 0, sentry_cd = 0;
    float sentry_x = 0, sentry_y = 0, sentry_z = 0, sentry_yaw = 0;
    int uber_charge = 0, uber_timer = 0, healing_target = -1;
    int cloak_active = 0, cloak_energy = 100, backstab_ready = 0;
    char hud_msg[64] = "";

    float px = -10.5f, py = 0.0f, pz = -28.0f, vy = 0.0f, yaw = -1.5708f, pitch = 0.0f;
    float walk_bob = 0.0f, recoil = 0.0f, intel_rot = 0.0f;
    int on_ground = 1, paused = 0, pause_sel = 0;
    unsigned int prev_buttons = 0;

    Bot bots[2];
    memset(bots, 0, sizeof(bots));

    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);
        unsigned int pressed = pad.Buttons & ~prev_buttons;
        prev_buttons = pad.Buttons;

        bgm_play = (state == 1) ? 1 : 0;

        if (state == 0) {
            if (modal == 0) {
                if (pressed & PSP_CTRL_DOWN) menu_sel = (menu_sel + 1) % 6;
                if (pressed & PSP_CTRL_UP)   menu_sel = (menu_sel + 5) % 6;
                if (pressed & PSP_CTRL_CROSS) {
                    if (menu_sel == 0) { modal = 4; sub_sel = current_map; }
                    else if (menu_sel == 1) { modal = 1; sub_sel = 0; }
                    else if (menu_sel == 2) { modal = 2; sub_sel = 0; }
                    else if (menu_sel == 3) { modal = 3; }
                    else if (menu_sel == 4) { modal = 5; }
                    else { bgm_quit = 1; sceKernelExitGame(); }
                }
            } else if (modal == 4) {
                if (pressed & PSP_CTRL_DOWN) sub_sel = (sub_sel + 1) % 3;
                if (pressed & PSP_CTRL_UP)   sub_sel = (sub_sel + 2) % 3;
                if (pressed & PSP_CTRL_CROSS) {
                    current_map = sub_sel;
                    build_selected_map(current_map);
                    modal = 0; state = 1; team = 0; sub_sel = 1;
                }
                if (pressed & PSP_CTRL_CIRCLE) modal = 0;
            } else {
                if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_CROSS)) modal = 0;
            }
        } else if (state == 1) {
            if (team == 0) {
                if (pressed & PSP_CTRL_LEFT)  sub_sel = (sub_sel + 2) % 3;
                if (pressed & PSP_CTRL_RIGHT) sub_sel = (sub_sel + 1) % 3;
                if (pressed & PSP_CTRL_CIRCLE) { state = 0; modal = 0; }
                if (pressed & PSP_CTRL_CROSS) {
                    team = (sub_sel == 0) ? ((rand() % 2) + 1) : sub_sel;
                    char_sel = 5;
                }
            } else {
                if (pressed & PSP_CTRL_LEFT)  { char_sel--; if (char_sel < 1) char_sel = 9; }
                if (pressed & PSP_CTRL_RIGHT) { char_sel++; if (char_sel > 9) char_sel = 1; }
                if (pressed & PSP_CTRL_CIRCLE) team = 0;
                if (pressed & PSP_CTRL_CROSS) {
                    player_class = char_sel;
                    max_hp = class_hp[player_class]; hp = max_hp;
                    clip = class_clip[player_class]; reserve = class_res[player_class];
                    metal = 200; pda_open = 0; sentry_active = 0;
                    uber_charge = 0; uber_timer = 0; cloak_active = 0; cloak_energy = 100;
                    blu_caps = 0; red_caps = 0; player_has_intel = 0;
                    px = (team == 1) ? spawn_blu_x : spawn_red_x;
                    pz = (team == 1) ? spawn_blu_z : spawn_red_z;
                    yaw = (team == 1) ? spawn_blu_yaw : spawn_red_yaw;
                    py = 0.0f; vy = 0.0f; pitch = 0.0f; paused = 0;

                    int ally_t = team, enemy_t = (team == 1) ? 2 : 1;
                    bots[0] = (Bot){ 1, ally_t, 5, 200, 200, 4, 4, 0, 0, 0, 0,
                        (ally_t == 1) ? spawn_blu_x : spawn_red_x, 0.0f,
                        (ally_t == 1) ? spawn_blu_z + 1.5f : spawn_red_z - 1.5f,
                        (ally_t == 1) ? spawn_blu_yaw : spawn_red_yaw, 0.0f };
                    bots[1] = (Bot){ 1, enemy_t, 5, 200, 200, 4, 4, 0, 0, 0, 0,
                        (enemy_t == 1) ? spawn_blu_x : spawn_red_x, 0.0f,
                        (enemy_t == 1) ? spawn_blu_z : spawn_red_z,
                        (enemy_t == 1) ? spawn_blu_yaw : spawn_red_yaw, 0.0f };
                    state = 2;
                }
            }
        } else if (state == 2) {
            if (pressed & PSP_CTRL_START) { paused = !paused; pause_sel = 0; }
            if (paused) {
                if (pressed & PSP_CTRL_DOWN) pause_sel = (pause_sel + 1) % 3;
                if (pressed & PSP_CTRL_UP)   pause_sel = (pause_sel + 2) % 3;
                if (pressed & PSP_CTRL_CROSS) {
                    if (pause_sel == 0) paused = 0;
                    else if (pause_sel == 1) { paused = 0; state = 1; }
                    else { paused = 0; state = 0; modal = 0; }
                }
            } else {
                intel_rot += 0.04f;
                if (fire_cd > 0) fire_cd--;
                if (hit_marker > 0) hit_marker--;
                if (msg_timer > 0) msg_timer--;
                if (uber_timer > 0) uber_timer--;
                if (recoil > 0.0f) { recoil -= 0.08f; if (recoil < 0.0f) recoil = 0.0f; }

                if (player_class == 9) {
                    if (cloak_active) {
                        cloak_energy--;
                        if (cloak_energy <= 0) { cloak_energy = 0; cloak_active = 0; strcpy(hud_msg, "CLOAK DEPLETED!"); msg_timer = 60; }
                    } else if (cloak_energy < 100 && (intel_rot - floorf(intel_rot)) < 0.1f) cloak_energy++;
                }

                if (respawn_timer > 0) {
                    respawn_timer--;
                    if (respawn_timer == 0) {
                        hp = max_hp; clip = class_clip[player_class]; reserve = class_res[player_class];
                        metal = 200; pda_open = 0; cloak_active = 0; cloak_energy = 100; uber_timer = 0;
px = (team == 1) ? spawn_blu_x : spawn_red_x;
pz = (team == 1) ? spawn_blu_z : spawn_red_z;
yaw = (team == 1) ? spawn_blu_yaw : spawn_red_yaw;
py = 0.0f; vy = 0.0f;
}
} else {
float look_spd = 0.055f;
if (pad.Buttons & PSP_CTRL_SQUARE)   yaw += look_spd;
if (pad.Buttons & PSP_CTRL_CIRCLE)   yaw -= look_spd;
if (pad.Buttons & PSP_CTRL_TRIANGLE) pitch += look_spd * 0.7f;
if (pad.Buttons & PSP_CTRL_CROSS)    pitch -= look_spd * 0.7f;
if (pitch > 1.1f) pitch = 1.1f;
if (pitch < -1.1f) pitch = -1.1f;
float ax = ((float)pad.Lx - 128.0f) / 128.0f;
float ay = ((float)pad.Ly - 128.0f) / 128.0f;
if (fabsf(ax) < 0.18f) ax = 0.0f;
if (fabsf(ay) < 0.18f) ay = 0.0f;
float fx = -sinf(yaw), fz = -cosf(yaw);
float rx = cosf(yaw),  rz = -sinf(yaw);
float spd = class_spd[player_class] * (player_has_intel ? 0.85f : 1.0f);
float dx = (fx * (-ay) + rx * ax) * spd;
float dz = (fz * (-ay) + rz * ax) * spd;
if (dx != 0.0f || dz != 0.0f) walk_bob += 0.22f;
if (!check_collision(px + dx, py, pz, 0.42f, 1.75f, team, NULL)) px += dx;
if (!check_collision(px, py, pz + dz, 0.42f, 1.75f, team, NULL)) pz += dz;
if ((pressed & PSP_CTRL_UP) && on_ground) { vy = 0.21f; on_ground = 0; }
vy -= 0.011f;
py += vy;
float ground_y = 0.0f;
check_collision(px, py, pz, 0.42f, 1.75f, team, &ground_y);
if (py <= ground_y) { py = ground_y; vy = 0.0f; on_ground = 1; }
if (py < -3.5f) { hp = 0; respawn_timer = 90; strcpy(hud_msg, "FELL OUT OF WORLD"); msg_timer = 90; }
if (pressed & PSP_CTRL_LTRIGGER) {
if (player_class == 6) {
pda_open = !pda_open;
strcpy(hud_msg, pda_open ? "BLUEPRINT READY (R TO BUILD)" : "SHOTGUN EQUIPPED");
msg_timer = 70;
} else if (player_class == 7) {
if (uber_charge >= 100 && uber_timer == 0) {
uber_charge = 0; uber_timer = 540;
strcpy(hud_msg, "UBERCHARGE ACTIVATED (9 SEC)!"); msg_timer = 110;
}
} else if (player_class == 9) {
if (!cloak_active && cloak_energy > 15) {
cloak_active = 1; strcpy(hud_msg, "CLOAK ENGAGED"); msg_timer = 60;
} else if (cloak_active) {
cloak_active = 0; strcpy(hud_msg, "UNCLOAKED"); msg_timer = 60;
}
}
}
if ((pressed & PSP_CTRL_DOWN) && reload_timer == 0 && reserve > 0 && clip < class_clip[player_class]) {
reload_timer = 45;
}
if (reload_timer > 0) {
reload_timer--;
if (reload_timer == 0) {
int need = class_clip[player_class] - clip;
int take = (reserve < need) ? reserve : need;
clip += take; reserve -= take;
}
}
healing_target = -1;
backstab_ready = 0;
if (player_class == 9 && !bots[1].dead_timer) {
float edx = bots[1].x - px, edz = bots[1].z - pz;
float edist = dist_2d(edx, edz);
if (edist < 2.2f) {
float efx = sinf(bots[1].yaw), efz = cosf(bots[1].yaw);
float dot = (edx / (edist + 0.001f)) * efx + (edz / (edist + 0.001f)) * efz;
if (dot > 0.35f) backstab_ready = 1;
}
}
if (player_class == 7 && (pad.Buttons & PSP_CTRL_RTRIGGER) && !bots[0].dead_timer) {
float adist = dist_2d(bots[0].x - px, bots[0].z - pz);
if (adist < 8.0f) {
healing_target = 0;
if (bots[0].hp < bots[0].max_hp && (fire_cd % 6 == 0)) bots[0].hp += 2;
if (uber_timer == 0 && uber_charge < 100 && (fire_cd % 5 == 0)) uber_charge++;
if (fire_cd == 0) fire_cd = 30;
}
}
int trigger = (player_class == 2 || player_class == 4) ? (pad.Buttons & PSP_CTRL_RTRIGGER) : (pressed & PSP_CTRL_RTRIGGER);
if (player_class != 7 && trigger && fire_cd == 0 && reload_timer == 0) {
if (player_class == 6 && pda_open) {
if (metal >= 150) {
float sx = px + fx * 1.8f, sz = pz + fz * 1.8f;
if (!check_collision(sx, py, sz, 0.45f, 1.0f, team, NULL)) {
metal -= 150; sentry_active = 1;
sentry_x = sx; sentry_y = py; sentry_z = sz; sentry_yaw = yaw + 3.14159f;
pda_open = 0; fire_cd = 25;
strcpy(hud_msg, "SENTRY GUN BUILT!"); msg_timer = 80;
} else { strcpy(hud_msg, "CANNOT BUILD HERE!"); msg_timer = 60; }
} else { strcpy(hud_msg, "NEED 150 METAL!"); msg_timer = 60; }
} else if (clip > 0 || player_class == 9) {
if (player_class != 9) clip--;
if (cloak_active) { cloak_active = 0; strcpy(hud_msg, "UNCLOAKED ON ATTACK"); msg_timer = 50; }
recoil = 1.0f;
fire_cd = (player_class == 2) ? 3 : ((player_class == 4) ? 5 : ((player_class == 1 || player_class == 6) ? 24 : 32));
if (player_class == 5 || player_class == 3) {
for (int r = 0; r < 8; r++) if (!rockets[r].active) {
rockets[r] = (Rocket){ px + fx * 0.6f, py + 1.35f, pz + fz * 0.6f, fx * 0.48f, sinf(pitch) * 0.48f, fz * 0.48f, 1, team };
break;
}
} else if (!bots[1].dead_timer) {
float max_r = (player_class == 9) ? 2.2f : ((player_class == 2) ? 7.5f : 42.0f);
float bdx = bots[1].x - px, bdz = bots[1].z - pz;
float dist = dist_2d(bdx, bdz);
if (dist < max_r && dist > 0.1f) {
float dot = (bdx/dist)*fx + (bdz/dist)*fz;
if (dot > ((player_class == 9) ? 0.70f : 0.94f)) {
int dmg = (player_class == 9) ? (backstab_ready ? 999 : 40) : ((player_class == 8) ? 75 : ((player_class == 2 || player_class == 4) ? 12 : 36));
bots[1].hp -= dmg; hit_marker = 12;
if (backstab_ready) { strcpy(hud_msg, "BACKSTAB! INSTANT KILL!"); msg_timer = 80; }
if (bots[1].hp <= 0) { bots[1].dead_timer = 150; bots[1].has_intel = 0; }
}
}
}
if (clip == 0 && reserve > 0 && player_class != 9) reload_timer = 45;
}
}
for (int i = 0; i < 6; i++) {
if (ammo_boxes[i].timer > 0) ammo_boxes[i].timer--;
else if (fabsf(px - ammo_boxes[i].x) < 1.1f && fabsf(pz - ammo_boxes[i].z) < 1.1f) {
if (reserve < class_res[player_class] || clip < class_clip[player_class] || (player_class == 6 && metal < 200)) {
clip = class_clip[player_class]; reserve = class_res[player_class];
if (player_class == 6) { metal += 100; if (metal > 200) metal = 200; }
ammo_boxes[i].timer = 300;
}
}
if (health_boxes[i].timer > 0) health_boxes[i].timer--;
else if (fabsf(px - health_boxes[i].x) < 1.1f && fabsf(pz - health_boxes[i].z) < 1.1f && hp < max_hp) {
hp += max_hp / 2; if (hp > max_hp) hp = max_hp;
health_boxes[i].timer = 300;
}
}
for (int i = 0; i < 2; i++) {
if (lockers[i].cd > 0) lockers[i].cd--;
if (lockers[i].team == team && fabsf(px - lockers[i].x) < 1.6f && fabsf(pz - lockers[i].z) < 1.6f) {
hp = max_hp; clip = class_clip[player_class]; reserve = class_res[player_class]; metal = 200;
}
}
float e_ix = (team == 1) ? intel_red_x : intel_blu_x;
float e_iz = (team == 1) ? intel_red_z : intel_blu_z;
float h_ix = (team == 1) ? intel_blu_x : intel_red_x;
float h_iz = (team == 1) ? intel_blu_z : intel_red_z;
if (!player_has_intel && !bots[0].has_intel && fabsf(px - e_ix) < 1.3f && fabsf(pz - e_iz) < 1.3f) {
player_has_intel = 1; strcpy(hud_msg, "YOU TOOK THE ENEMY INTEL!"); msg_timer = 90;
}
if (player_has_intel && fabsf(px - h_ix) < 1.5f && fabsf(pz - h_iz) < 1.5f) {
player_has_intel = 0;
if (team == 1) blu_caps++; else red_caps++;
strcpy(hud_msg, "INTELLIGENCE CAPTURED!"); msg_timer = 110;
}
}
if (sentry_active) {
if (sentry_cd > 0) sentry_cd--;
if (!bots[1].dead_timer) {
float sdx = bots[1].x - sentry_x, sdz = bots[1].z - sentry_z;
float sdist = dist_2d(sdx, sdz);
if (sdist < 22.0f) {
sentry_yaw = atan2f(sdx, sdz);
if (sentry_cd == 0) {
sentry_cd = 10; bots[1].hp -= 12;
if (bots[1].hp <= 0) { bots[1].dead_timer = 150; bots[1].has_intel = 0; }
}
}
}
}
for (int b = 0; b < 2; b++) {
Bot* bot = bots + b;
if (bot->dead_timer > 0) {
bot->dead_timer--;
if (bot->dead_timer == 0) {
bot->hp = bot->max_hp; bot->wp = 0;
bot->x = (bot->team == 1) ? spawn_blu_x : spawn_red_x;
bot->z = (bot->team == 1) ? spawn_blu_z : spawn_red_z;
bot->y = 0.0f;
}
continue;
}
if (bot->fire_cd > 0) bot->fire_cd--;
float gx = (bot->team == 1) ? gate_blu_x : gate_red_x;
float gz = (bot->team == 1) ? gate_blu_z : gate_red_z;
float tx = 0.0f, tz = 0.0f;
if (bot->wp == 0) {
tx = gx + ((bot->team == 1) ? 2.5f : -2.5f); tz = gz;
if (fabsf(bot->x - tx) < 1.2f && fabsf(bot->z - tz) < 1.2f) bot->wp = 1;
} else if (bot->wp == 1) {
tx = 0.0f; tz = 0.0f;
if (fabsf(bot->x) < 2.5f && fabsf(bot->z) < 2.5f) bot->wp = 2;
} else {
if (bot->has_intel) {
tx = (bot->team == 1) ? intel_blu_x : intel_red_x;
tz = (bot->team == 1) ? intel_blu_z : intel_red_z;
if (fabsf(bot->x - tx) < 1.6f && fabsf(bot->z - tz) < 1.6f) {
bot->has_intel = 0;
if (bot->team == 1) blu_caps++; else red_caps++;
}
} else {
tx = (bot->team == 1) ? intel_red_x : intel_blu_x;
tz = (bot->team == 1) ? intel_red_z : intel_blu_z;
if (fabsf(bot->x - tx) < 1.4f && fabsf(bot->z - tz) < 1.4f) bot->has_intel = 1;
}
}
float bdx = tx - bot->x, bdz = tz - bot->z;
float bdist = dist_2d(bdx, bdz);
if (bdist > 0.2f) {
bot->yaw = atan2f(bdx, bdz);
bot->walk += 0.18f;
float step = 0.09f;
float nx = bot->x + (bdx / bdist) * step;
float nz = bot->z + (bdz / bdist) * step;
if (!check_collision(nx, bot->y, bot->z, 0.42f, 1.75f, bot->team, NULL)) bot->x = nx;
else bot->z += (bot->z < 0 ? 0.08f : -0.08f);
if (!check_collision(bot->x, bot->y, nz, 0.42f, 1.75f, bot->team, NULL)) bot->z = nz;
}
float bg_y = 0.0f;
check_collision(bot->x, bot->y, bot->z, 0.42f, 1.75f, bot->team, &bg_y);
bot->y = bg_y;
if (bot->team != team && respawn_timer == 0 && !cloak_active && uber_timer == 0 && bot->fire_cd == 0) {
if (dist_2d(px - bot->x, pz - bot->z) < 13.5f) {
bot->fire_cd = 65; hp -= 15;
if (hp <= 0) { hp = 0; respawn_timer = 120; player_has_intel = 0; strcpy(hud_msg, "YOU WERE KILLED!"); msg_timer = 100; }
}
}
}
for (int r = 0; r < 8; r++) {
if (!rockets[r].active) continue;
rockets[r].x += rockets[r].vx; rockets[r].y += rockets[r].vy; rockets[r].z += rockets[r].vz;
int hit = check_collision(rockets[r].x, rockets[r].y, rockets[r].z, 0.15f, 0.15f, rockets[r].team, NULL);
if (!bots[1].dead_timer && fabsf(rockets[r].x - bots[1].x) < 0.8f && fabsf(rockets[r].z - bots[1].z) < 0.8f && fabsf(rockets[r].y - (bots[1].y + 1.0f)) < 1.1f) hit = 1;
if (hit || fabsf(rockets[r].x) > 35.0f || fabsf(rockets[r].z) > 55.0f) {
rockets[r].active = 0;
for (int e = 0; e < 8; e++) if (explosions[e].timer == 0) {
explosions[e] = (Explosion){ rockets[r].x, rockets[r].y, rockets[r].z, 12 }; break;
}
if (!bots[1].dead_timer && dist_2d(bots
[1].x - rockets[r].x, bots[1].z - rockets[r].z) < 3.0f) {
bots[1].hp -= 65; hit_marker = 12;
if (bots[1].hp <= 0) { bots[1].dead_timer = 150; bots[1].has_intel = 0; }
}
}
}
for (int e = 0; e < 8; e++) if (explosions[e].timer > 0) explosions[e].timer--;
}
}
sceGuStart(GU_DIRECT, dList);
vbuf_offset = 0;
if (state == 2) {
unsigned int sky = (current_map == 2) ? 0xFF3A2820 : 0xFFA88868;
sceGuClearColor(sky); sceGuClearDepth(0);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuEnable(GU_DEPTH_TEST);
sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
sceGumPerspective(65.0f, 480.0f / 272.0f, 0.2f, 120.0f);
sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
sceGumRotateX(-pitch); sceGumRotateY(-yaw);
ScePspFVector3 cam = { -px, -(py + 1.55f), -pz };
sceGumTranslate(&cam);
sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
for (int i = 0; i < map_count; i++) draw_3d_box(map_boxes[i].x, map_boxes[i].y, map_boxes[i].z, map_boxes[i].sx, map_boxes[i].sy, map_boxes[i].sz, map_boxes[i].ct, map_boxes[i].cs);
for (int i = 0; i < 6; i++) {
if (ammo_boxes[i].timer == 0) draw_3d_box(ammo_boxes[i].x, ammo_boxes[i].y, ammo_boxes[i].z, 0.55f, 0.42f, 0.42f, 0xFF44AA55, 0xFF287735);
if (health_boxes[i].timer == 0) {
draw_3d_box(health_boxes[i].x, health_boxes[i].y, health_boxes[i].z, 0.55f, 0.45f, 0.55f, 0xFFEEEEEE, 0xFFCCCCCC);
draw_3d_box(health_boxes[i].x, health_boxes[i].y + 0.24f, health_boxes[i].z, 0.34f, 0.04f, 0.12f, 0xFF2222DD, 0xFF2222DD);
draw_3d_box(health_boxes[i].x, health_boxes[i].y + 0.24f, health_boxes[i].z, 0.12f, 0.04f, 0.34f, 0xFF2222DD, 0xFF2222DD);
}
}
for (int i = 0; i < 2; i++) draw_3d_box(lockers[i].x, lockers[i].y, lockers[i].z, 0.6f, 2.2f, 1.3f, 0xFF606870, 0xFF404850);
int blu_taken = (team == 2 && player_has_intel) || (bots[0].team == 2 && bots[0].has_intel) || (bots[1].team == 2 && bots[1].has_intel);
int red_taken = (team == 1 && player_has_intel) || (bots[0].team == 1 && bots[0].has_intel) || (bots[1].team == 1 && bots[1].has_intel);
if (!blu_taken) draw_briefcase(intel_blu_x, intel_blu_y, intel_blu_z, 1, intel_rot);
if (!red_taken) draw_briefcase(intel_red_x, intel_red_y, intel_red_z, 2, intel_rot);
if (sentry_active) draw_sentry(sentry_x, sentry_y, sentry_z, team, sentry_yaw, sentry_cd > 6, 0);
if (player_class == 6 && pda_open) {
float gx = px - sinf(yaw) * 1.8f, gz = pz - cosf(yaw) * 1.8f;
draw_sentry(gx, py, gz, team, yaw + 3.14159f, 0, 1);
}
if (healing_target == 0 && !bots[0].dead_timer) {
unsigned int bc = (team == 1) ? 0xCCFFAA33 : 0xCC3344FF;
for (int s = 1; s <= 6; s++) {
float t = s / 7.0f;
draw_3d_box(px + (bots[0].x - px)*t, py + 1.25f + (bots[0].y - py)*t, pz + (bots[0].z - pz)*t, 0.14f, 0.14f, 0.14f, bc, bc);
}
}
for (int b = 0; b < 2; b++) {
if (!bots[b].dead_timer) {
sceGumPushMatrix();
ScePspFVector3 bp = { bots[b].x, bots[b].y, bots[b].z };
sceGumTranslate(&bp);
sceGumRotateY(bots[b].yaw);
int b_uber = (b == 0 && uber_timer > 0) ? 1 : 0;
draw_character_model(bots[b].cls, bots[b].team, b_uber, bots[b].walk, 1);
if (bots[b].has_intel) draw_briefcase(0.0f, 1.15f, -0.28f, (bots[b].team == 1) ? 2 : 1, 0.0f);
sceGumPopMatrix();
}
}
for (int r = 0; r < 8; r++) if (rockets[r].active) draw_3d_box(rockets[r].x, rockets[r].y, rockets[r].z, 0.22f, 0.22f, 0.35f, 0xFF33AAFF, 0xFF2266DD);
for (int e = 0; e < 8; e++) if (explosions[e].timer > 0) {
float s = (13 - explosions[e].timer) * 0.22f;
draw_3d_box(explosions[e].x, explosions[e].y, explosions[e].z, s, s, s, 0xAA3399FF, 0xAA1144EE);
}
sceGuClear(GU_DEPTH_BUFFER_BIT);
if (respawn_timer == 0) draw_viewmodel(player_class, team, walk_bob, recoil, pda_open, cloak_active);
sceGuDisable(GU_DEPTH_TEST);
if (uber_timer > 0) draw_box_outline(2, 2, 476, 268, (team == 1) ? 0xFFFFCC44 : 0xFF4444FF);
if (cloak_active) draw_box_outline(2, 2, 476, 268, 0x88CCCCCC);
draw_rect(238, 132, 4, 8, hit_marker ? 0xFF2222FF : COL_WHITE);
draw_rect(236, 134, 8, 4, hit_marker ? 0xFF2222FF : COL_WHITE);
draw_panel(190, 6, 100, 22);
draw_panel(10, 228, 115, 36);
draw_panel(335, 228, 135, 36);
if (paused) {
draw_panel(160, 75, 160, 120);
draw_button(175, 102, 130, 22, "RESUME", pause_sel == 0);
draw_button(175, 130, 130, 22, "CHANGE CLASS", pause_sel == 1);
draw_button(175, 158, 130, 22, "MAIN MENU", pause_sel == 2);
}
} else {
sceGuClearColor(0xFF141619);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuDisable(GU_DEPTH_TEST);
draw_texture(bg, 0, 0, 480, 272);
if (state == 0) {
draw_texture(logo, 24, 18, 220, 64);
const char* items[6] = { "PLAY", "FIND A SERVER", "OPTIONS", "ACHIEVEMENTS", "QUIT GAME", "EXIT" };
for (int i = 0; i < 6; i++) draw_button(24, 96 + i * 26, 165, 22, items[i], modal == 0 && menu_sel == i);
if (modal == 4) {
draw_panel(210, 72, 245, 145);
draw_button(225, 102, 215, 24, "CTF_TURBINE", sub_sel == 0);
draw_button(225, 132, 215, 24, "CTF_2FORT", sub_sel == 1);
draw_button(225, 162, 215, 24, "CTF_DOUBLECROSS", sub_sel == 2);
} else if (modal != 0) draw_panel(210, 82, 245, 120);
} else if (state == 1) {
if (team == 0) {
draw_panel(50, 52, 380, 168);
draw_button(70, 95, 105, 85, "RANDOM", sub_sel == 0);
draw_button(187, 95, 105, 85, "BLU TEAM", sub_sel == 1);
draw_button(305, 95, 105, 85, "RED TEAM", sub_sel == 2);
} else {
draw_panel(20, 16, 440, 240);
for (int i = 1; i <= 9; i++) {
int bx = 28 + (i - 1) * 47;
draw_rect(bx, 48, 43, 18, (char_sel == i) ? COL_ORANGE : COL_DARKBTN);
draw_box_outline(bx, 48, 43, 18, (char_sel == i) ? COL_WHITE : COL_BORDER);
}
draw_texture(class_tex[char_sel], 40, 78, 120, 145);
draw_panel(175, 78, 270, 145);
}
}
}
sceGuFinish();
sceGuSync(0, 0);
char buf[64];
if (state == 0) {
draw_text_line(24, 256, "D-PAD: Navigate   X: Select   O: Back", COL_GRAY);
if (modal == 4) draw_text_line(225, 82, "SELECT MAP", COL_CREAM);
else if (modal == 1) { draw_text_line(225, 92, "SERVER BROWSER", COL_CREAM); draw_text_line(225, 118, "No LAN servers found.", COL_GRAY); }
else if (modal == 2) { draw_text_line(225, 92, "OPTIONS", COL_CREAM); draw_text_line(225, 118, "Audio: WAV Active | 60 FPS", COL_GRAY); }
else if (modal == 3) { draw_text_line(225, 92, "ACHIEVEMENTS", COL_CREAM); draw_text_line(225, 118, "First Blood, Engineer, Medic", COL_GRAY); }
else if (modal == 5) { draw_text_line(225, 92, "QUIT GAME", COL_CREAM); draw_text_line(225, 118, "Press X on EXIT to close.", COL_GRAY); }
} else if (state == 1) {
if (team == 0) {
draw_text_line(185, 64, "SELECT A TEAM", COL_CREAM);
draw_text_line(130, 198, "LEFT/RIGHT: Choose   X: Confirm", COL_GRAY);
} else {
draw_text_line(175, 24, "SELECT A CLASS", COL_CREAM);
for (int i = 1; i <= 9; i++) {
sprintf(buf, "%d", i);
draw_text_line(46 + (i - 1) * 47, 53, buf, COL_WHITE);
}
draw_text_line(190, 92, class_names[char_sel], COL_ORANGE);
sprintf(buf, "Health: %d", class_hp[char_sel]); draw_text_line(190, 116, buf, COL_WHITE);
sprintf(buf, "Weapon: %s", class_weapons[char_sel]); draw_text_line(190, 134, buf, COL_GRAY);
if (char_sel == 6) draw_text_line(190, 156, "L: Blueprint | R: Build Sentry (150)", COL_CREAM);
else if (char_sel == 7) draw_text_line(190, 156, "R: Heal Ally | L: 9s Ubercharge", COL_CREAM);
else if (char_sel == 9) draw_text_line(190, 156, "L: Cloak | R: Backstab (1-Hit)", COL_CREAM);
else draw_text_line(190, 156, "R: Attack | DOWN: Reload", COL_CREAM);
draw_text_line(190, 196, "Press X to Deploy!", COL_WHITE);
}
} else if (state == 2) {
sprintf(buf, "BLU %d : %d RED", blu_caps, red_caps);
draw_text_line(198, 13, buf, COL_WHITE);
sprintf(buf, "HP: %d", hp);
draw_text_line(20, 236, buf, (hp < 50) ? 0xFF3333FF : COL_WHITE);
draw_text_line(20, 250, class_names[player_class], (team == 1) ? COL_BLU : COL_RED);
if (player_class == 6) {
sprintf(buf, "AMMO %d/%d | MTL %d", clip, reserve, metal);
draw_text_line(342, 236, buf, COL_WHITE);
draw_text_line(342, 250, sentry_active ? "SENTRY: ACTIVE" : "L: BUILD SENTRY", COL_CREAM);
} else if (player_class == 7) {
sprintf(buf, "UBERCHARGE: %d%%", uber_charge);
draw_text_line(342, 236, buf, (uber_charge >= 100 || uber_timer > 0) ? 0xFF44EEFF : COL_WHITE);
draw_text_line(342, 250, uber_timer > 0 ? "INVULNERABLE!" : (healing_target >= 0 ? "HEALING ALLY" : "R: HEAL ALLY"), COL_CREAM);
} else if (player_class == 9) {
sprintf(buf, "CLOAK: %d%%", cloak_energy);
draw_text_line(342, 236, buf, cloak_active ? 0xFF44EEFF : COL_WHITE);
draw_text_line(342, 250, backstab_ready ? "BACKSTAB READY!" : "L: CLOAK | R: STAB", backstab_ready ? 0xFF3333FF : COL_CREAM);
} else {
sprintf(buf, "AMMO: %d / %d", clip, reserve);
draw_text_line(348, 236, buf, COL_WHITE);
draw_text_line(348, 250, reload_timer > 0 ? "RELOADING..." : class_weapons[player_class], COL_GRAY);
}
if (backstab_ready && player_class == 9) draw_text_line(175, 152, "[ BACKSTAB READY ]", 0xFF3333FF);
if (msg_timer > 0) draw_text_line(140, 40, hud_msg, COL_ORANGE);
if (respawn_timer > 0) draw_text_line(165, 110, "RESPAWNING...", 0xFF3333FF);
if (paused) draw_text_line(208, 84, "PAUSED", COL_CREAM);
}
sceDisplayWaitVblankStart();
sceGuSwapBuffers();
}
return 0;
}
