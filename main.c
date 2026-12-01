#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspctrl.h>
#include <pspaudio.h>
#include <stdio.h>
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
typedef struct { float x, y, z, vx, vy, vz; int active; int team; } Rocket;
typedef struct { float x, y, z; int timer; } Explosion;
typedef struct { float x, y, z; int team; int cd; } Locker;

typedef struct {
    int active;
    int team;
    int class_id;
    int hp;
    int max_hp;
    int ammo;
    int max_ammo;
    int dead_timer;
    int fire_cd;
    int has_intel;
    int wp;
    float x, y, z;
    float yaw, walk;
} Bot;

typedef struct {
    int timer;
    int dmg;
    float x, y, z;
} DmgPopup;

typedef struct {
    short* pcm;
    int total_samples;
    int pos;
    int channel;
    int playing;
} WavMusic;

#define MAX_BOTS 5
#define MAX_POPUPS 12

MapBox* map_boxes = NULL;
int map_count = 0;
PickupBox* ammo_boxes = NULL;
PickupBox* health_boxes = NULL;
Rocket* rockets = NULL;
Explosion* explosions = NULL;
Locker* lockers = NULL;
Bot* bots = NULL;
DmgPopup* popups = NULL;
int current_map = 0;

WavMusic class_bgm = { NULL, 0, 0, -1, 0 };

#define MAX_VBUF_VERTS 65000
Vertex3D* vbuf_base = NULL;
int vbuf_offset = 0;

float spawn_blu_x = -10.5f, spawn_blu_z = -28.0f, spawn_blu_yaw = -1.5708f;
float spawn_red_x = 10.5f, spawn_red_z = 28.0f, spawn_red_yaw = 1.5708f;
float intel_blu_x = 8.0f, intel_blu_y = 1.18f, intel_blu_z = -38.0f;
float intel_red_x = -8.0f, intel_red_y = 1.18f, intel_red_z = 38.0f;

void load_wav_music(const char* filename) {
    FILE* f = fopen(filename, "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (sz <= 44) { fclose(f); return; }
    fseek(f, 44, SEEK_SET);
    int data_bytes = sz - 44;
    class_bgm.pcm = (short*)malloc(data_bytes);
    if (!class_bgm.pcm) { fclose(f); return; }
    fread(class_bgm.pcm, 1, data_bytes, f);
    fclose(f);
    class_bgm.total_samples = data_bytes / 4;
    class_bgm.pos = 0;
}

void update_class_music(int should_play) {
    if (!class_bgm.pcm || class_bgm.total_samples <= 0) return;
    if (should_play && !class_bgm.playing) {
        class_bgm.channel = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, 1024, PSP_AUDIO_FORMAT_STEREO);
        if (class_bgm.channel >= 0) {
            class_bgm.pos = 0;
            class_bgm.playing = 1;
        }
    } else if (!should_play && class_bgm.playing) {
        sceAudioChRelease(class_bgm.channel);
        class_bgm.channel = -1;
        class_bgm.playing = 0;
    }
    if (class_bgm.playing && class_bgm.channel >= 0) {
        if (sceAudioGetChannelRestLen(class_bgm.channel) <= 1024) {
            if (class_bgm.pos + 1024 >= class_bgm.total_samples) class_bgm.pos = 0;
            sceAudioOutput(class_bgm.channel, PSP_AUDIO_VOLUME_MAX, class_bgm.pcm + class_bgm.pos * 2);
            class_bgm.pos += 1024;
        }
    }
}

void spawn_dmg_popup(float x, float y, float z, int dmg) {
    if (!popups) return;
    for (int i = 0; i < MAX_POPUPS; i++) {
        DmgPopup* p = popups + i;
        if (p->timer == 0) {
            p->timer = 45;
            p->dmg = dmg;
            p->x = x;
            p->y = y;
            p->z = z;
            return;
        }
    }
}

void add_box(float x, float y, float z, float sx, float sy, float sz, unsigned int ct, unsigned int cs, int gate_team) {
    if (map_count >= 150 || !map_boxes) return;
    MapBox* b = map_boxes + map_count++;
    b->x = x; b->y = y; b->z = z; b->sx = sx; b->sy = sy; b->sz = sz; b->ct = ct; b->cs = cs; b->gate_team = gate_team;
}

void set_pickup_pair(int i, float ax, float ay, float az, float hx, float hy, float hz) {
    *(ammo_boxes + i) = (PickupBox){ ax, ay, az, 0 };
    *(health_boxes + i) = (PickupBox){ hx, hy, hz, 0 };
}

void set_locker(int i, float x, float y, float z, int team) {
    *(lockers + i) = (Locker){ x, y, z, team, 0 };
}

void build_turbine_map() {
    map_count = 0;
    unsigned int flr = 0xFF686868, w_neu = 0xFF8A8E94, w_blu = 0xFF9A6848, w_red = 0xFF48489A;
    unsigned int ceil_c = 0xFF4A4D52, turb_t = 0xFF50555C, turb_s = 0xFF35383D, met = 0xFF7A828A;
    unsigned int gate_b = 0xCCFF8822, gate_r = 0xCC2233FF;

    spawn_blu_x = -10.5f; spawn_blu_z = -28.0f; spawn_blu_yaw = -1.5708f;
    spawn_red_x = 10.5f;  spawn_red_z = 28.0f;  spawn_red_yaw = 1.5708f;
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
if (!rockets) rockets = (Rocket*)malloc(12 * sizeof(Rocket));
if (!explosions) explosions = (Explosion*)malloc(12 * sizeof(Explosion));
if (!lockers) lockers = (Locker*)malloc(2 * sizeof(Locker));
if (!bots) bots = (Bot*)malloc(MAX_BOTS * sizeof(Bot));
if (!popups) popups = (DmgPopup*)malloc(MAX_POPUPS * sizeof(DmgPopup));
for (int i = 0; i < 12; i++) {
(rockets + i)->active = 0;
(explosions + i)->timer = 0;
}
for (int i = 0; i < MAX_POPUPS; i++) (popups + i)->timer = 0;
if (m == 0) build_turbine_map();
else if (m == 1) build_2fort_map();
else build_doublecross_map();
}
Texture* load_texture(const char* filename) {
int w, h, ch;
unsigned char* img = stbi_load(filename, &w, &h, &ch, 4);
if (!img) return NULL;
if (w > 512 || h > 512) { stbi_image_free(img); return NULL; }
Texture* tex = (Texture*)malloc(sizeof(Texture));
tex->width = w; tex->height = h;
tex->data = (unsigned int*)memalign(16, 512 * 256 * 4);
memset(tex->data, 0, 512 * 256 * 4);
for (int y = 0; y < h; y++) memcpy(tex->data + y * 512, img + y * w * 4, w * 4);
stbi_image_free(img);
sceKernelDcacheWritebackInvalidateAll();
return tex;
}
void draw_fullscreen_texture(Texture* tex) {
if (!tex) return;
sceGuEnable(GU_TEXTURE_2D); sceGuDisable(GU_BLEND); sceGuDisable(GU_DEPTH_TEST);
sceGuTexFlush(); sceGuTexMode(GU_PSM_8888, 0, 0, 0);
sceGuTexImage(0, 512, 256, 512, (void*)((unsigned int)tex->data | 0x40000000));
sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB); sceGuTexFilter(GU_LINEAR, GU_LINEAR);
float mu = (float)tex->width / 512.0f, mv = (float)tex->height / 256.0f;
for (int x = 0; x < SCR_WIDTH; x += 64) {
int w = (x + 64 > SCR_WIDTH) ? (SCR_WIDTH - x) : 64;
TexVertex* v = (TexVertex*)sceGuGetMemory(2 * sizeof(TexVertex));
*(v + 0) = (TexVertex){ ((float)x / SCR_WIDTH) * mu, 0.0f, x, 0, 0 };
*(v + 1) = (TexVertex){ ((float)(x + w) / SCR_WIDTH) * mu, mv, x + w, SCR_HEIGHT, 0 };
sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
}
}
void draw_rect(short x, short y, short w, short h, unsigned int color) {
sceGuDisable(GU_TEXTURE_2D); sceGuDisable(GU_DEPTH_TEST); sceGuEnable(GU_BLEND);
sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
ColorVertex* v = (ColorVertex*)sceGuGetMemory(2 * sizeof(ColorVertex));
*(v + 0) = (ColorVertex){ color, x, y, 0 };
*(v + 1) = (ColorVertex){ color, x + w, y + h, 0 };
sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
}
void draw_3d_box(float cx, float cy, float cz, float sx, float sy, float sz, unsigned int ct, unsigned int cs) {
if (!vbuf_base || vbuf_offset + 36 > MAX_VBUF_VERTS) return;
float hx = sx / 2.0f, hy = sy / 2.0f, hz = sz / 2.0f;
Vertex3D* v = vbuf_base + vbuf_offset;
vbuf_offset += 36;
*(v+0)=(Vertex3D){ct,cx-hx,cy+hy,cz-hz}; *(v+1)=(Vertex3D){ct,cx+hx,cy+hy,cz-hz}; *(v+2)=(Vertex3D){ct,cx+hx,cy+hy,cz+hz};
*(v+3)=(Vertex3D){ct,cx-hx,cy+hy,cz-hz}; *(v+4)=(Vertex3D){ct,cx+hx,cy+hy,cz+hz}; *(v+5)=(Vertex3D){ct,cx-hx,cy+hy,cz+hz};
*(v+6)=(Vertex3D){cs,cx-hx,cy-hy,cz+hz}; *(v+7)=(Vertex3D){cs,cx+hx,cy-hy,cz+hz}; *(v+8)=(Vertex3D){cs,cx+hx,cy-hy,cz-hz};
*(v+9)=(Vertex3D){cs,cx-hx,cy-hy,cz+hz}; *(v+10)=(Vertex3D){cs,cx+hx,cy-hy,cz-hz}; *(v+11)=(Vertex3D){cs,cx-hx,cy-hy,cz-hz};
*(v+12)=(Vertex3D){cs,cx-hx,cy-hy,cz+hz}; *(v+13)=(Vertex3D){cs,cx+hx,cy-hy,cz+hz}; *(v+14)=(Vertex3D){cs,cx+hx,cy+hy,cz+hz};
*(v+15)=(Vertex3D){cs,cx-hx,cy-hy,cz+hz}; *(v+16)=(Vertex3D){cs,cx+hx,cy+hy,cz+hz}; *(v+17)=(Vertex3D){cs,cx-hx,cy+hy,cz+hz};
*(v+18)=(Vertex3D){cs,cx+hx,cy-hy,cz-hz}; *(v+19)=(Vertex3D){cs,cx-hx,cy-hy,cz-hz}; *(v+20)=(Vertex3D){cs,cx-hx,cy+hy,cz-hz};
*(v+21)=(Vertex3D){cs,cx+hx,cy-hy,cz-hz}; *(v+22)=(Vertex3D){cs,cx-hx,cy+hy,cz-hz}; *(v+23)=(Vertex3D){cs,cx+hx,cy+hy,cz-hz};
*(v+24)=(Vertex3D){cs,cx-hx,cy-hy,cz-hz}; *(v+25)=(Vertex3D){cs,cx-hx,cy-hy,cz+hz}; *(v+26)=(Vertex3D){cs,cx-hx,cy+hy,cz+hz};
*(v+27)=(Vertex3D){cs,cx-hx,cy-hy,cz-hz}; *(v+28)=(Vertex3D){cs,cx-hx,cy+hy,cz+hz}; *(v+29)=(Vertex3D){cs,cx-hx,cy+hy,cz-hz};
*(v+30)=(Vertex3D){cs,cx+hx,cy-hy,cz+hz}; *(v+31)=(Vertex3D){cs,cx+hx,cy-hy,cz-hz}; *(v+32)=(Vertex3D){cs,cx+hx,cy+hy,cz-hz};
*(v+33)=(Vertex3D){cs,cx+hx,cy-hy,cz+hz}; *(v+34)=(Vertex3D){cs,cx+hx,cy+hy,cz-hz}; *(v+35)=(Vertex3D){cs,cx+hx,cy+hy,cz+hz};
sceGumDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 36, 0, v);
}
void draw_subdivided_box(float cx, float cy, float cz, float sx, float sy, float sz, unsigned int ct, unsigned int cs) {
int nx = (sx > 3.0f) ? (int)(sx / 2.5f) + 1 : 1;
int ny = (sy > 3.0f) ? (int)(sy / 2.5f) + 1 : 1;
int nz = (sz > 3.0f) ? (int)(sz / 2.5f) + 1 : 1;
if (nx == 1 && ny == 1 && nz == 1) { draw_3d_box(cx, cy, cz, sx, sy, sz, ct, cs); return; }
float dx = sx / nx, dy = sy / ny, dz = sz / nz;
float x0 = cx - sx / 2.0f + dx / 2.0f, y0 = cy - sy / 2.0f + dy / 2.0f, z0 = cz - sz / 2.0f + dz / 2.0f;
for (int ix = 0; ix < nx; ix++)
for (int iy = 0; iy < ny; iy++)
for (int iz = 0; iz < nz; iz++)
draw_3d_box(x0 + ix * dx, y0 + iy * dy, z0 + iz * dz, dx, dy, dz, ct, cs);
}
void draw_skybox(float px, float py, float pz, int map_id) {
    sceGuDisable(GU_DEPTH_TEST);
    sceGumPushMatrix();
    ScePspFVector3 pos = { px, py, pz };
    sceGumTranslate(&pos);
    if (map_id == 1) {
        draw_3d_box(0, 0, 0, 220.0f, 180.0f, 220.0f, 0xFFE5A864, 0xFFF2C88E);
        draw_3d_box(0, -18.0f, 0, 218.0f, 48.0f, 218.0f, 0xFF9AC5E8, 0xFF88B4DC);
        draw_3d_box(55.0f, 48.0f, -68.0f, 14.0f, 14.0f, 4.0f, 0xFFCCFFFF, 0xFFAAEEFF);
        draw_3d_box(-45.0f, 44.0f, -55.0f, 28.0f, 3.0f, 14.0f, 0xFFF5F8FF, 0xFFDCE6F2);
        draw_3d_box(38.0f, 52.0f, 48.0f, 32.0f, 3.0f, 16.0f, 0xFFF5F8FF, 0xFFDCE6F2);
        draw_3d_box(-78.0f, -2.0f, -45.0f, 16.0f, 26.0f, 48.0f, 0xFF5D7696, 0xFF4C6382);
        draw_3d_box(78.0f, -4.0f, 38.0f, 16.0f, 22.0f, 54.0f, 0xFF5D7696, 0xFF4C6382);
        draw_3d_box(0.0f, -5.0f, -86.0f, 68.0f, 20.0f, 14.0f, 0xFF667FA0, 0xFF536B8A);
        draw_3d_box(0.0f, -5.0f, 86.0f, 68.0f, 20.0f, 14.0f, 0xFF667FA0, 0xFF536B8A);
    } else if (map_id == 2) {
        draw_3d_box(0, 0, 0, 220.0f, 180.0f, 220.0f, 0xFF281C14, 0xFF3A281E);
        draw_3d_box(0, -24.0f, 0, 218.0f, 44.0f, 218.0f, 0xFF4E382A, 0xFF3E2C20);
        draw_3d_box(-48.0f, 55.0f, -60.0f, 12.0f, 12.0f, 4.0f, 0xFFDDEEFF, 0xFFBBCCDD);
        draw_3d_box(30.0f, 62.0f, -40.0f, 2.0f, 2.0f, 2.0f, 0xFFFFFFFF, 0xFFFFFFFF);
        draw_3d_box(-20.0f, 66.0f, 45.0f, 2.0f, 2.0f, 2.0f, 0xFFFFFFFF, 0xFFFFFFFF);
        draw_3d_box(55.0f, 52.0f, 35.0f, 2.0f, 2.0f, 2.0f, 0xFFFFFFFF, 0xFFFFFFFF);
        draw_3d_box(-82.0f, -6.0f, 0.0f, 18.0f, 34.0f, 110.0f, 0xFF221A16, 0xFF1A1410);
        draw_3d_box(82.0f, -6.0f, 0.0f, 18.0f, 34.0f, 110.0f, 0xFF221A16, 0xFF1A1410);
    }
    sceGumPopMatrix();
    sceGuEnable(GU_DEPTH_TEST);
}

void draw_intel_briefcase(float x, float y, float z, int team) {
    draw_3d_box(x, y, z, 0.85f, 0.35f, 0.55f, team == 1 ? COL_BLU : COL_RED, team == 1 ? 0xFF884828 : 0xFF282888);
    draw_3d_box(x, y + 0.22f, z, 0.35f, 0.08f, 0.12f, 0xFFCCCCCC, 0xFF888888);
    draw_3d_box(x, y + 0.02f, z, 0.88f, 0.06f, 0.14f, 0xFFEEEEEE, 0xFFAAAAAA);
}

void draw_spinning_ammo(float x, float y, float z, float angle) {
    sceGumPushMatrix();
    ScePspFVector3 pos = { x, y, z };
    sceGumTranslate(&pos); sceGumRotateY(angle);
    draw_3d_box(0, 0, 0, 0.72f, 0.52f, 0.72f, 0xFF33CC55, 0xFF227733);
    draw_3d_box(0, 0.28f, 0, 0.45f, 0.08f, 0.18f, 0xFF33EEFF, 0xFF22AAFF);
    draw_3d_box(0, 0, 0, 0.76f, 0.10f, 0.76f, 0xFF333333, 0xFF222222);
    sceGumPopMatrix();
}

void draw_spinning_health(float x, float y, float z, float angle) {
    sceGumPushMatrix();
    ScePspFVector3 pos = { x, y, z };
    sceGumTranslate(&pos); sceGumRotateY(angle);
    draw_3d_box(0, 0, 0, 0.68f, 0.48f, 0.48f, 0xFFF2F2F2, 0xFFCCCCCC);
    draw_3d_box(0, 0.26f, 0, 0.34f, 0.06f, 0.12f, 0xFF2222EE, 0xFF1111AA);
    draw_3d_box(0, 0.26f, 0, 0.12f, 0.06f, 0.34f, 0xFF2222EE, 0xFF1111AA);
    draw_3d_box(0, 0, 0.25f, 0.28f, 0.10f, 0.04f, 0xFF2222EE, 0xFF1111AA);
    draw_3d_box(0, 0, 0.25f, 0.10f, 0.28f, 0.04f, 0xFF2222EE, 0xFF1111AA);
    sceGumPopMatrix();
}

void draw_resupply_locker(float x, float y, float z, int team) {
    float off = (team == 1) ? 0.29f : -0.29f;
    draw_3d_box(x, y, z, 0.55f, 2.4f, 1.35f, 0xFF8A9098, 0xFF60666E);
    draw_3d_box(x + off, y + 0.15f, z, 0.05f, 0.65f, 0.22f, 0xFF2222EE, 0xFF1111AA);
    draw_3d_box(x + off, y + 0.15f, z, 0.05f, 0.22f, 0.65f, 0xFF2222EE, 0xFF1111AA);
}

void draw_viewmodel(int class_id, int team, float bob_time, float recoil, int flash, float spin_angle, int is_healing) {
    sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
    sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
    float bx = cosf(bob_time) / 65.0f, by = fabsf(sinf(bob_time)) / 65.0f;
    unsigned int sl = (team == 1) ? COL_BLU : COL_RED, sk = 0xFF8CB4E0, wr = 0xFFE5E5E5, wd = 0xFF2B4C7E, mt = 0xFF454545;

    if (class_id == 0) {
        ScePspFVector3 pos = { 0.24f + bx, -0.22f - by + recoil / 25.0f, -0.45f + recoil / 8.0f };
        sceGumTranslate(&pos); sceGumRotateY(0.12f); sceGumRotateX(recoil / 3.0f);
        draw_3d_box(0.06f, -0.06f, 0.22f, 0.08f, 0.08f, 0.18f, sl, sl);
        draw_3d_box(0.05f, -0.05f, 0.08f, 0.06f, 0.06f, 0.14f, sk, sk);
        draw_3d_box(0.04f, -0.04f, 0.00f, 0.065f, 0.065f, 0.07f, wr, wr);
        draw_3d_box(-0.08f, -0.06f, -0.06f, 0.06f, 0.06f, 0.16f, sk, sk);
        draw_3d_box(-0.05f, -0.04f, -0.15f, 0.065f, 0.065f, 0.07f, wr, wr);
        draw_3d_box(0.0f, -0.01f, -0.02f, 0.06f, 0.07f, 0.24f, wd, wd);
        draw_3d_box(0.0f, 0.03f, -0.18f, 0.065f, 0.045f, 0.32f, mt, mt);
        draw_3d_box(0.0f, 0.02f, -0.06f, 0.075f, 0.075f, 0.10f, 0xFF888888, 0xFF888888);
        if (flash > 0) draw_3d_box(0.0f, 0.03f, -0.38f, 0.14f, 0.14f, 0.08f, 0xFF33EEFF, 0xFF1188FF);
    } else if (class_id == 1) {
        ScePspFVector3 pos = { 0.25f + bx, -0.16f - by + recoil / 20.0f, -0.42f + recoil / 6.0f };
        sceGumTranslate(&pos); sceGumRotateY(0.08f); sceGumRotateX(recoil / 4.0f);
        unsigned int olive = 0xFF3A4F3C, dark_m = 0xFF282B2E, glove = 0xFF382C25;
        draw_3d_box(0.0f, 0.02f, -0.10f, 0.13f, 0.13f, 0.68f, olive, olive);
        draw_3d_box(0.0f, 0.02f, -0.45f, 0.155f, 0.155f, 0.09f, dark_m, dark_m);
        draw_3d_box(0.0f, 0.02f, 0.24f, 0.145f, 0.145f, 0.08f, dark_m, dark_m);
        draw_3d_box(-0.08f, 0.08f, -0.22f, 0.04f, 0.05f, 0.08f, dark_m, dark_m);
        draw_3d_box(0.0f, -0.08f, -0.08f, 0.05f, 0.10f, 0.06f, wd, wd);
        draw_3d_box(0.04f, -0.12f, 0.06f, 0.10f, 0.10f, 0.22f, sl, sl);
        draw_3d_box(0.01f, -0.10f, -0.08f, 0.08f, 0.08f, 0.09f, glove, glove);
        if (flash > 0) draw_3d_box(0.0f, 0.02f, -0.54f, 0.22f, 0.22f, 0.12f, 0xFF2299FF, 0xFF1155FF);
    } else if (class_id == 2) {
        ScePspFVector3 pos = { 0.23f + bx, -0.22f - by + recoil / 28.0f, -0.44f + recoil / 12.0f };
        sceGumTranslate(&pos); sceGumRotateY(0.08f);
        unsigned int tank_y = 0xFF2288CC, pipe_m = 0xFF555A62, glove = 0xFF25282C;
        draw_3d_box(0.0f, -0.02f, -0.04f, 0.08f, 0.08f, 0.44f, pipe_m, pipe_m);
        draw_3d_box(0.0f, -0.10f, -0.02f, 0.11f, 0.11f, 0.26f, tank_y, tank_y);
        draw_3d_box(0.0f, 0.01f, -0.28f, 0.095f, 0.095f, 0.08f, mt, mt);
        draw_3d_box(0.06f, -0.08f, 0.14f, 0.09f, 0.09f, 0.20f, sl, sl);
        draw_3d_box(-0.06f, -0.06f, -0.08f, 0.07f, 0.07f, 0.09f, glove, glove);
        if (flash > 0) draw_3d_box(0.0f, 0.01f, -0.40f, 0.16f, 0.16f, 0.14f, 0xFF2299FF, 0xFF1155FF);
    } else if (class_id == 4) {
        ScePspFVector3 pos = { 0.22f + bx, -0.25f - by + recoil / 30.0f, -0.44f + recoil / 14.0f };
        sceGumTranslate(&pos); sceGumRotateY(0.06f);
        unsigned int body_m = 0xFF35383E, barrel_m = 0xFF686E78, drum_c = 0xFF282B30;
        draw_3d_box(0.0f, -0.02f, 0.04f, 0.16f, 0.16f, 0.28f, body_m, body_m);
        draw_3d_box(0.02f, -0.13f, 0.02f, 0.15f, 0.13f, 0.16f, drum_c, drum_c);
        draw_3d_box(-0.04f, 0.09f, -0.04f, 0.12f, 0.03f, 0.04f, mt, mt);
        draw_3d_box(-0.14f, 0.04f, 0.06f, 0.11f, 0.11f, 0.20f, sl, sl);
        draw_3d_box(-0.09f, 0.08f, -0.04f, 0.08f, 0.08f, 0.08f, sk, sk);
        sceGumPushMatrix(); sceGumRotateZ(spin_angle);
        draw_3d_box(0.0f, 0.03f, -0.28f, 0.03f, 0.03f, 0.42f, barrel_m, barrel_m);
        draw_3d_box(0.0f, -0.05f, -0.28f, 0.03f, 0.03f, 0.42f, barrel_m, barrel_m);
        draw_3d_box(0.04f, -0.01f, -0.28f, 0.03f, 0.03f, 0.42f, barrel_m, barrel_m);
        draw_3d_box(-0.04f, -0.01f, -0.28f, 0.03f, 0.03f, 0.42f, barrel_m, barrel_m);
        draw_3d_box(0.0f, -0.01f, -0.44f, 0.11f, 0.11f, 0.04f, body_m, body_m);
        sceGumPopMatrix();
        if (flash > 0) draw_3d_box(0.0f, -0.01f, -0.54f, 0.18f, 0.18f, 0.10f, 0xFF33EEFF, 0xFF1188FF);
    } else if (class_id == 6) {
        // Medic Medi-Gun
        ScePspFVector3 pos = { 0.23f + bx, -0.22f - by, -0.44f };
        sceGumTranslate(&pos); sceGumRotateY(0.08f);
        unsigned int coat = 0xFFEEEEEE, med_m = 0xFF707680, glow = (team == 1) ? 0xFFFFAA33 : 0xFF3355FF;
        draw_3d_box(0.0f, -0.02f, 0.02f, 0.11f, 0.12f, 0.34f, coat, med_m);
        draw_3d_box(0.0f, -0.01f, -0.24f, 0.075f, 0.075f, 0.22f, med_m, med_m);
        draw_3d_box(0.0f, -0.01f, -0.37f, 0.10f, 0.10f, 0.06f, glow, glow);
        draw_3d_box(0.06f, -0.09f, 0.14f, 0.09f, 0.09f, 0.20f, coat, coat);
        draw_3d_box(-0.06f, -0.06f, -0.08f, 0.07f, 0.07f, 0.09f, sk, sk);
        if (is_healing) {
            draw_3d_box(0.0f, -0.01f, -0.46f, 0.14f, 0.14f, 0.12f, glow, glow);
        }
    } else if (class_id == 7) {
        ScePspFVector3 pos = { 0.23f + bx, -0.21f - by + recoil / 22.0f, -0.46f + recoil / 7.0f };
        sceGumTranslate(&pos); sceGumRotateY(0.10f); sceGumRotateX(recoil / 3.0f);
        unsigned int wood_s = 0xFF28487A, scope_m = 0xFF22252A;
        draw_3d_box(0.06f, -0.06f, 0.20f, 0.08f, 0.08f, 0.18f, sl, sl);
        draw_3d_box(0.04f, -0.05f, 0.05f, 0.06f, 0.06f, 0.12f, sk, sk);
        draw_3d_box(-0.07f, -0.06f, -0.08f, 0.06f, 0.06f, 0.16f, sk, sk);
        draw_3d_box(0.0f, -0.02f, 0.02f, 0.055f, 0.075f, 0.30f, wood_s, wood_s);
        draw_3d_box(0.0f, 0.02f, -0.26f, 0.035f, 0.035f, 0.48f, mt, mt);
        draw_3d_box(0.0f, 0.075f, -0.10f, 0.045f, 0.045f, 0.24f, scope_m, scope_m);
        draw_3d_box(0.0f, 0.075f, -0.23f, 0.055f, 0.055f, 0.04f, 0xFF33AAEE, 0xFF2288CC);
        if (flash > 0) draw_3d_box(0.0f, 0.02f, -0.54f, 0.12f, 0.12f, 0.08f, 0xFF33EEFF, 0xFF1188FF);
    }
}

void draw_character_model(int class_id, int team, float walk_phase) {
    unsigned int shirt = (team == 1) ? COL_BLU : COL_RED;
    if (class_id == 6) shirt = (team == 1) ? 0xFFE8ECEF : 0xFFE6E0DC;
    unsigned int pants = (team == 1) ? 0xFF5A3D28 : 0xFF28285A;
    unsigned int skin = 0xFF8CB4E0, dark = 0xFF282B30, metal = 0xFF555A62;
    float leg_swing = sinf(walk_phase) * 0.25f;
    float body_w = (class_id == 4) ? 0.62f : ((class_id == 1) ? 0.48f : 0.42f);
draw_3d_box(-0.12f, 0.42f, leg_swing, 0.16f, 0.68f, 0.18f, pants, pants);
draw_3d_box(0.12f, 0.42f, -leg_swing, 0.16f, 0.68f, 0.18f, pants, pants);
draw_3d_box(-0.12f, 0.08f, leg_swing - 0.04f, 0.17f, 0.16f, 0.24f, dark, dark);
draw_3d_box(0.12f, 0.08f, -leg_swing - 0.04f, 0.17f, 0.16f, 0.24f, dark, dark);
draw_3d_box(0.0f, 1.08f, 0.0f, body_w, 0.68f, (class_id == 4) ? 0.36f : 0.26f, shirt, shirt);
if (class_id == 4) {
draw_3d_box(0.0f, 1.08f, 0.0f, body_w + 0.03f, 0.56f, 0.39f, 0xFF3A3E44, 0xFF2B2E33);
draw_3d_box(-0.16f, 1.12f, -0.20f, 0.10f, 0.52f, 0.04f, 0xFF33BBEE, 0xFF2299CC);
} else if (class_id == 2) {
draw_3d_box(0.0f, 1.12f, 0.20f, 0.22f, 0.46f, 0.16f, 0xFF44AAEE, 0xFF2277BB);
} else if (class_id == 6) {
draw_3d_box(0.0f, 1.12f, 0.18f, 0.24f, 0.44f, 0.14f, (team == 1) ? COL_BLU : COL_RED, dark);
} else if (class_id == 7) {
draw_3d_box(0.0f, 1.08f, -0.02f, 0.44f, 0.58f, 0.28f, 0xFF354555, 0xFF283542);
}
draw_3d_box(-(body_w / 2.0f + 0.09f), 1.08f, -0.08f, 0.14f, 0.56f, 0.15f, shirt, shirt);
draw_3d_box((body_w / 2.0f + 0.09f), 1.08f, -0.12f, 0.14f, 0.56f, 0.15f, shirt, shirt);
unsigned int head_col = (class_id == 2) ? 0xFF25282C : skin;
draw_3d_box(0.0f, 1.58f, 0.0f, 0.26f, 0.28f, 0.26f, head_col, head_col);
if (class_id == 0) {
draw_3d_box(0.0f, 1.73f, -0.04f, 0.28f, 0.08f, 0.34f, shirt, dark);
draw_3d_box(-0.15f, 1.58f, 0.0f, 0.05f, 0.12f, 0.12f, 0xFF22AAEE, dark);
} else if (class_id == 1) {
draw_3d_box(0.0f, 1.68f, 0.0f, 0.32f, 0.18f, 0.32f, 0xFF3C4A3E, 0xFF2B362D);
} else if (class_id == 2) {
draw_3d_box(-0.06f, 1.60f, -0.14f, 0.07f, 0.07f, 0.03f, 0xFFEEEEEE, 0xFFAAAAAA);
draw_3d_box(0.06f, 1.60f, -0.14f, 0.07f, 0.07f, 0.03f, 0xFFEEEEEE, 0xFFAAAAAA);
draw_3d_box(0.0f, 1.50f, -0.17f, 0.10f, 0.10f, 0.10f, dark, dark);
} else if (class_id == 6) {
draw_3d_box(0.0f, 1.74f, 0.0f, 0.28f, 0.07f, 0.28f, 0xFF2A2624, 0xFF1E1A18);
draw_3d_box(0.0f, 1.62f, -0.14f, 0.22f, 0.05f, 0.03f, 0xFFEEEEEE, 0xFFAAAAAA);
} else if (class_id == 7) {
draw_3d_box(0.0f, 1.72f, 0.0f, 0.44f, 0.04f, 0.44f, 0xFF3B4E68, 0xFF2A384C);
draw_3d_box(0.0f, 1.78f, 0.0f, 0.26f, 0.11f, 0.26f, 0xFF3B4E68, 0xFF2A384C);
}
if (class_id == 0) draw_3d_box(0.18f, 1.00f, -0.28f, 0.08f, 0.10f, 0.52f, metal, dark);
else if (class_id == 1) draw_3d_box(0.24f, 1.32f, -0.22f, 0.14f, 0.14f, 0.78f, 0xFF3A4F3C, dark);
else if (class_id == 2) draw_3d_box(0.20f, 0.96f, -0.34f, 0.12f, 0.14f, 0.68f, 0xFF3388CC, dark);
else if (class_id == 4) draw_3d_box(0.24f, 0.90f, -0.36f, 0.20f, 0.20f, 0.76f, metal, dark);
else if (class_id == 6) draw_3d_box(0.20f, 0.96f, -0.32f, 0.12f, 0.14f, 0.64f, 0xFFEEEEEE, metal);
else draw_3d_box(0.18f, 1.02f, -0.36f, 0.07f, 0.10f, 0.78f, 0xFF28487A, metal);
}
void draw_damage_digit(float x, float y, float z, int d, unsigned int col) {
float w = 0.04f, h = 0.14f, hw = 0.08f;
int top = (d != 1 && d != 4);
int mid = (d != 0 && d != 1 && d != 7);
int bot = (d != 1 && d != 4 && d != 7);
int tl  = (d == 0 || d == 4 || d == 5 || d == 6 || d == 8 || d == 9);
int tr  = (d != 5 && d != 6);
int bl  = (d == 0 || d == 2 || d == 6 || d == 8);
int br  = (d != 2);
if (top) draw_3d_box(x, y + h, z, hw * 2.0f, w, w, col, col);
if (mid) draw_3d_box(x, y, z, hw * 2.0f, w, w, col, col);
if (bot) draw_3d_box(x, y - h, z, hw * 2.0f, w, w, col, col);
if (tl)  draw_3d_box(x - hw, y + h / 2.0f, z, w, h, w, col, col);
if (tr)  draw_3d_box(x + hw, y + h / 2.0f, z, w, h, w, col, col);
if (bl)  draw_3d_box(x - hw, y - h / 2.0f, z, w, h, w, col, col);
if (br)  draw_3d_box(x + hw, y - h / 2.0f, z, w, h, w, col, col);
}
void draw_damage_number_3d(float x, float y, float z, int dmg, float cam_yaw) {
if (dmg <= 0) return;
sceGumPushMatrix();
ScePspFVector3 pos = { x, y, z };
sceGumTranslate(&pos);
sceGumRotateY(cam_yaw);
unsigned int red_col = 0xFF2222FF;
draw_3d_box(-0.28f, 0.0f, 0.0f, 0.12f, 0.04f, 0.04f, red_col, red_col);
if (dmg >= 100) {
draw_damage_digit(-0.10f, 0.0f, 0.0f, (dmg / 100) % 10, red_col);
draw_damage_digit(0.10f, 0.0f, 0.0f, (dmg / 10) % 10, red_col);
draw_damage_digit(0.30f, 0.0f, 0.0f, dmg % 10, red_col);
} else if (dmg >= 10) {
draw_damage_digit(-0.06f, 0.0f, 0.0f, (dmg / 10) % 10, red_col);
draw_damage_digit(0.14f, 0.0f, 0.0f, dmg % 10, red_col);
} else {
draw_damage_digit(0.02f, 0.0f, 0.0f, dmg % 10, red_col);
}
sceGumPopMatrix();
}
int check_collision(float x, float y, float z, float h_player, int gates_open, int team) {
    float r = 0.55f;
    for (int i = 0; i < map_count; i++) {
        MapBox* b = map_boxes + i;
        if (b->gate_team != 0) {
            if (b->gate_team == team && gates_open) continue;
        }
        float hx = b->sx / 2.0f, hy = b->sy / 2.0f, hz = b->sz / 2.0f;
        if (x + r > b->x - hx && x - r < b->x + hx && z + r > b->z - hz && z - r < b->z + hz &&
            y > b->y - hy && y - h_player < b->y + hy - 0.05f) return 1;
    }
    if (lockers) {
        for (int l = 0; l < 2; l++) {
            Locker* lk = lockers + l;
            float hx = 0.34f, hy = 1.30f, hz = 0.74f;
            if (x + r > lk->x - hx && x - r < lk->x + hx &&
                z + r > lk->z - hz && z - r < lk->z + hz &&
                y > lk->y - hy && y - h_player < lk->y + hy) return 1;
        }
    }
    return 0;
}

float get_floor_y(float x, float y, float z, float h_player) {
    float r = 0.45f, max_y = -10.0f;
    for (int i = 0; i < map_count; i++) {
        MapBox* b = map_boxes + i;
        if (b->gate_team != 0) continue;
        float hx = b->sx / 2.0f, hz = b->sz / 2.0f, top = b->y + b->sy / 2.0f;
        if (x + r > b->x - hx && x - r < b->x + hx && z + r > b->z - hz && z - r < b->z + hz &&
            y - (h_player - 0.5f) >= top - 0.15f && top > max_y) max_y = top;
    }
    return max_y;
}

int has_line_of_sight(float x1, float y1, float z1, float x2, float y2, float z2, int gates_open, int team) {
    float dx = x2 - x1, dy = y2 - y1, dz = z2 - z1;
    float dist = sqrtf(dx * dx + dy * dy + dz * dz);
    if (dist < 0.5f) return 1;
    int steps = (int)(dist / 0.8f);
    for (int s = 1; s < steps; s++) {
        float t = (float)s / (float)steps;
        if (check_collision(x1 + dx * t, y1 + dy * t, z1 + dz * t, 0.2f, gates_open, team)) return 0;
    }
    return 1;
}

const char* get_class_name(int i) {
    if (i == 0) return "1. SCOUT";
    if (i == 1) return "2. SOLDIER";
    if (i == 2) return "3. PYRO";
    if (i == 3) return "4. DEMOMAN (LOCKED)";
    if (i == 4) return "5. HEAVY";
    if (i == 5) return "6. ENGINEER (LOCKED)";
    if (i == 6) return "7. MEDIC";
    if (i == 7) return "8. SNIPER";
    return "9. SPY (LOCKED)";
}

int pick_random_bot_class() {
    int r = rand() % 6;
    if (r == 0) return 0;
    if (r == 1) return 1;
    if (r == 2) return 2;
    if (r == 3) return 4;
    if (r == 4) return 6;
    return 7;
}

int is_class_unlocked(int c) {
    return (c == 0 || c == 1 || c == 2 || c == 4 || c == 6 || c == 7);
}

int main() {
    unsigned int* list = (unsigned int*)memalign(16, 131072 * sizeof(unsigned int));
    vbuf_base = (Vertex3D*)((unsigned int)memalign(16, MAX_VBUF_VERTS * sizeof(Vertex3D)) | 0x40000000);

    pspDebugScreenInit();
    sceDisplaySetMode(0, SCR_WIDTH, SCR_HEIGHT);
    sceDisplaySetFrameBuf((void*)0x44000000, BUF_WIDTH, PSP_DISPLAY_PIXEL_FORMAT_8888, 1);
    sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, (void*)0, BUF_WIDTH);
    sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, (void*)(BUF_WIDTH * SCR_HEIGHT * 4), BUF_WIDTH);
    sceGuDepthBuffer((void*)(BUF_WIDTH * SCR_HEIGHT * 8), BUF_WIDTH);
    sceGuOffset(2048 - SCR_WIDTH / 2, 2048 - SCR_HEIGHT / 2);
    sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
    sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDepthRange(65535, 0);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuFinish(); sceGuSync(0, 0);
    sceDisplayWaitVblankStart(); sceGuDisplay(GU_TRUE);

    Texture* tex_loading = load_texture("loading.png");
    Texture* tex_menu = load_texture("menu.png");
    load_wav_music("class_music.wav");

    int state = 0, timer = 0, top_btn = 0, modal = 0, exit_choice = 1, map_choice = 0;
    int opt_row = 0, intermission_sec = 30, bot_ai_level = 1; // 0=EASY, 1=NORMAL, 2=HARD
    int door_choice = 0, player_team = 1, class_choice = 0, player_class = 0, jumps_left = 2;
    int hp = 125, max_hp = 125, ammo_clip = 6, max_clip = 6, ammo_res = 32, max_res = 32;
    int fire_cd = 0, reload_cd = 0, flash_timer = 0, hurt_flash = 0, setup_frames = 1800, dead_timer = 0, crouched = 0;
    int blu_intel_stolen = 0, red_intel_stolen = 0, blu_score = 0, red_score = 0;
    int banner_timer = 0, banner_type = 0, win_team = 0, win_choice = 0;
    int scoped = 0, sniper_trace = 0, medic_heal_target = -1, medic_tick = 0;
    float trace_x1 = 0, trace_y1 = 0, trace_z1 = 0, trace_x2 = 0, trace_y2 = 0, trace_z2 = 0;

    float px = 0.0f, py = 1.7f, pz = 0.0f, vx = 0.0f, vy = 0.0f, vz = 0.0f;
    float yaw = 0.0f, pitch = 0.0f, bob = 0.0f, recoil = 0.0f, pickup_spin = 0.0f;
    float minigun_spin = 0.0f, minigun_vel = 0.0f, shake_x = 0.0f, shake_y = 0.0f, preview_rot = 0.35f;
    void* fb = (void*)0;

    SceCtrlData pad, old_pad;
    sceCtrlSetSamplingCycle(0); sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    sceCtrlReadBufferPositive(&old_pad, 1);

    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);
        unsigned int pr = pad.Buttons & ~old_pad.Buttons;
        old_pad = pad;
        update_class_music(state == 4);
        vbuf_offset = 0;
        sceGuStart(GU_DIRECT, list);

        if (state == 0 || state == 2) {
            sceGuClearColor(0xFF000000); sceGuClear(GU_COLOR_BUFFER_BIT);
            draw_fullscreen_texture(tex_loading);
            sceGuFinish(); sceGuSync(0, 0);
            pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
            pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
            pspDebugScreenSetXY(28, 30); pspDebugScreenPrintf("Loading...");
            if (state == 2) {
                pspDebugScreenSetXY(21, 32);
                const char* mname = (current_map == 0) ? "ctf_turbine" : ((current_map == 1) ? "ctf_2fort" : "ctf_doublecross");
                pspDebugScreenPrintf("Map: %s", mname);
            }
            if (++timer > 120) { timer = 0; state = (state == 0) ? 1 : 3; }
        }
        else if (state == 1) {
            sceGuClearColor(0xFF000000); sceGuClear(GU_COLOR_BUFFER_BIT);
            draw_fullscreen_texture(tex_menu);
            draw_rect(0, 0, SCR_WIDTH, 30, COL_PANEL); draw_rect(0, 30, SCR_WIDTH, 2, COL_ORANGE);
            draw_rect(288, 4, 114, 22, (top_btn == 0 && modal == 0) ? COL_ORANGE : COL_DARKBTN);
            draw_rect(408, 4, 64, 22, (top_btn == 2 && modal == 0) ? COL_ORANGE : COL_DARKBTN);
            draw_rect(0, 244, SCR_WIDTH, 28, COL_PANEL); draw_rect(0, 242, SCR_WIDTH, 2, COL_BORDER);
            draw_rect(368, 247, 104, 20, (top_btn == 1 && modal == 0) ? COL_ORANGE : COL_DARKBTN);

            if (modal == 1) {
                draw_rect(226, 36, 248, 200, COL_PANEL); draw_rect(226, 36, 248, 2, COL_ORANGE);
                draw_rect(236, 68, 228, 54, COL_ORANGE);
                draw_rect(236, 130, 228, 36, 0xFF25282E);
            } else if (modal == 4) {
                draw_rect(210, 36, 264, 200, COL_PANEL); draw_rect(210, 36, 264, 2, COL_ORANGE);
                for (int m = 0; m < 3; m++) {
                    draw_rect(222, 68 + m * 42, 240, 34, (map_choice == m) ? COL_ORANGE : COL_DARKBTN);
                }
            } else if (modal == 2) {
                draw_rect(110, 84, 260, 104, COL_PANEL); draw_rect(110, 84, 260, 2, COL_ORANGE);
                draw_rect(136, 144, 90, 24, (exit_choice == 0) ? COL_ORANGE : COL_DARKBTN);
                draw_rect(254, 144, 90, 24, (exit_choice == 1) ? COL_ORANGE : COL_DARKBTN);
            } else if (modal == 3) {
                draw_rect(64, 46, 352, 180, COL_PANEL); draw_rect(64, 46, 352, 2, COL_ORANGE);
                draw_rect(84, 88, 312, 32, (opt_row == 0) ? COL_ORANGE : COL_DARKBTN);
                draw_rect(84, 130, 312, 32, (opt_row == 1) ? COL_ORANGE : COL_DARKBTN);
                draw_rect(185, 184, 110, 24, (opt_row == 2) ? COL_ORANGE : COL_DARKBTN);
            }

            sceGuFinish(); sceGuSync(0, 0);
            pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
            pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
            pspDebugScreenSetXY(2, 1); pspDebugScreenPrintf("TEAM FORTRESS 2");
            pspDebugScreenSetTextColor((top_btn == 0 && modal == 0) ? COL_WHITE : COL_GRAY);
            pspDebugScreenSetXY(44, 1); pspDebugScreenPrintf("FIND A GAME");
            pspDebugScreenSetTextColor((top_btn == 2 && modal == 0) ? COL_WHITE : COL_GRAY);
            pspDebugScreenSetXY(60, 1); pspDebugScreenPrintf("QUIT");
            pspDebugScreenSetTextColor(top_btn == 1 ? COL_WHITE : COL_GRAY);
            pspDebugScreenSetXY(55, 31); pspDebugScreenPrintf("OPTIONS");

            if (modal == 0) {
                if (pr & PSP_CTRL_LEFT) top_btn = (top_btn == 2) ? 0 : 2;
                if (pr & PSP_CTRL_RIGHT) top_btn = (top_btn == 0) ? 2 : 0;
                if (pr & PSP_CTRL_DOWN) top_btn = 1;
                if (pr & PSP_CTRL_UP) top_btn = 0;
                if (pr & PSP_CTRL_CROSS) {
                    if (top_btn == 0) modal = 1;
                    else if (top_btn == 1) { opt_row = 0; modal = 3; }
                    else { exit_choice = 1; modal = 2; }
                }
            } else if (modal == 1) {
                pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(34, 5); pspDebugScreenPrintf("SELECT GAME MODE");
                pspDebugScreenSetXY(34, 9); pspDebugScreenPrintf("CAPTURE THE FLAG");
                pspDebugScreenSetTextColor(COL_CREAM); pspDebugScreenSetXY(34, 11); pspDebugScreenPrintf("Steal enemy intel (3 maps)");
                pspDebugScreenSetTextColor(COL_DARK); pspDebugScreenSetXY(34, 17); pspDebugScreenPrintf("OTHER MODES (LOCKED)");
                pspDebugScreenSetTextColor(COL_GRAY); pspDebugScreenSetXY(33, 27); pspDebugScreenPrintf("(X) SELECT   (O) BACK");

                if (pr & PSP_CTRL_CIRCLE) modal = 0;
                if (pr & PSP_CTRL_CROSS) { map_choice = 0; modal = 4; }
} else if (modal == 4) {
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(32, 5); pspDebugScreenPrintf("CAPTURE THE FLAG: MAPS");
pspDebugScreenSetTextColor(map_choice == 0 ? COL_WHITE : COL_GRAY);
pspDebugScreenSetXY(33, 9); pspDebugScreenPrintf("1. ctf_turbine");
pspDebugScreenSetTextColor(map_choice == 1 ? COL_WHITE : COL_GRAY);
pspDebugScreenSetXY(33, 14); pspDebugScreenPrintf("2. ctf_2fort");
pspDebugScreenSetTextColor(map_choice == 2 ? COL_WHITE : COL_GRAY);
pspDebugScreenSetXY(33, 20); pspDebugScreenPrintf("3. ctf_doublecross");
pspDebugScreenSetTextColor(COL_GRAY); pspDebugScreenSetXY(32, 27); pspDebugScreenPrintf("(X) START    (O) BACK");
if (pr & PSP_CTRL_UP) map_choice = (map_choice + 2) % 3;
if (pr & PSP_CTRL_DOWN) map_choice = (map_choice + 1) % 3;
if (pr & PSP_CTRL_CIRCLE) modal = 1;
if (pr & PSP_CTRL_CROSS) {
current_map = map_choice;
build_selected_map(current_map);
modal = 0; timer = 0; state = 2;
}
} else if (modal == 2) {
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(18, 12); pspDebugScreenPrintf("ARE YOU SURE YOU WANT TO QUIT?");
pspDebugScreenSetTextColor(exit_choice == 0 ? COL_WHITE : COL_GRAY); pspDebugScreenSetXY(24, 19); pspDebugScreenPrintf("YES");
pspDebugScreenSetTextColor(exit_choice == 1 ? COL_WHITE : COL_GRAY); pspDebugScreenSetXY(41, 19); pspDebugScreenPrintf("NO");
if (pr & PSP_CTRL_LEFT) exit_choice = 0;
if (pr & PSP_CTRL_RIGHT) exit_choice = 1;
if (pr & PSP_CTRL_CIRCLE) modal = 0;
if (pr & PSP_CTRL_CROSS) { if (exit_choice == 0) break; else modal = 0; }
} else if (modal == 3) {
const char* ai_name = (bot_ai_level == 0) ? "EASY (CASUAL)" : ((bot_ai_level == 1) ? "NORMAL" : "HARD (PRO)");
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(29, 6); pspDebugScreenPrintf("GAME OPTIONS");
pspDebugScreenSetTextColor(opt_row == 0 ? COL_WHITE : COL_GRAY);
pspDebugScreenSetXY(14, 12); pspDebugScreenPrintf("INTERMISSION TIME: < %d SEC >", intermission_sec);
pspDebugScreenSetTextColor(opt_row == 1 ? COL_WHITE : COL_GRAY);
pspDebugScreenSetXY(14, 17); pspDebugScreenPrintf("BOT AI SKILL: < %s >", ai_name);
pspDebugScreenSetTextColor(opt_row == 2 ? COL_WHITE : COL_GRAY);
pspDebugScreenSetXY(28, 24); pspDebugScreenPrintf("SAVE & BACK");
if (pr & PSP_CTRL_UP) opt_row = (opt_row + 2) % 3;
if (pr & PSP_CTRL_DOWN) opt_row = (opt_row + 1) % 3;
if (opt_row == 0) {
if (pr & PSP_CTRL_LEFT) { intermission_sec -= 15; if (intermission_sec < 0) intermission_sec = 60; }
if (pr & PSP_CTRL_RIGHT) { intermission_sec += 15; if (intermission_sec > 60) intermission_sec = 0; }
} else if (opt_row == 1) {
if (pr & PSP_CTRL_LEFT) bot_ai_level = (bot_ai_level + 2) % 3;
if (pr & PSP_CTRL_RIGHT) bot_ai_level = (bot_ai_level + 1) % 3;
}
if ((pr & PSP_CTRL_CIRCLE) || ((pr & PSP_CTRL_CROSS) && opt_row == 2)) modal = 0;
}
}
else if (state == 3) {
sceGuClearColor(0xFF16181C); sceGuClear(GU_COLOR_BUFFER_BIT);
draw_rect(44 + door_choice * 140, 54, 112, 172, COL_ORANGE);
draw_rect(50, 60, 100, 160, (door_choice == 0) ? 0xFFFFFFFF : 0xFF999999); draw_rect(134, 136, 8, 14, 0xFF333333);
draw_rect(190, 60, 100, 160, (door_choice == 1) ? 0xFFFF8833 : 0xFF995522); draw_rect(274, 136, 8, 14, 0xFF222222);
draw_rect(330, 60, 100, 160, (door_choice == 2) ? 0xFF3333FF : 0xFF222299); draw_rect(414, 136, 8, 14, 0xFF222222);
sceGuFinish(); sceGuSync(0, 0);
pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
pspDebugScreenSetXY(22, 3); pspDebugScreenPrintf("SELECT A TEAM (DOOR)");
pspDebugScreenSetTextColor(door_choice == 0 ? COL_ORANGE : COL_GRAY); pspDebugScreenSetXY(9, 29); pspDebugScreenPrintf("RANDOM");
pspDebugScreenSetTextColor(door_choice == 1 ? COL_ORANGE : COL_GRAY); pspDebugScreenSetXY(32, 29); pspDebugScreenPrintf("BLU");
pspDebugScreenSetTextColor(door_choice == 2 ? COL_ORANGE : COL_GRAY); pspDebugScreenSetXY(52, 29); pspDebugScreenPrintf("RED");
pspDebugScreenSetTextColor(COL_GRAY); pspDebugScreenSetXY(18, 32); pspDebugScreenPrintf("(< / >) SELECT   (X) ENTER");
if (pr & PSP_CTRL_LEFT) door_choice = (door_choice + 2) % 3;
if (pr & PSP_CTRL_RIGHT) door_choice = (door_choice + 1) % 3;
if (pr & PSP_CTRL_CROSS) { player_team = (door_choice == 0) ? ((rand() % 2) + 1) : door_choice; class_choice = 0; state = 4; }
}
else if (state == 4) {
preview_rot += 0.02f;
sceGuClearColor(0xFF2B2825);
sceGuClearDepth(0);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
draw_rect(0, 0, SCR_WIDTH, 48, 0xFF1A1817);
draw_rect(0, 48, SCR_WIDTH, 3, (player_team == 1) ? COL_BLU : COL_RED);
for (int i = 0; i < 9; i++) {
short bx = 18 + i * 50;
int unlocked = is_class_unlocked(i);
draw_rect(bx, 6, 42, 36, (i == class_choice) ? COL_WHITE : (unlocked ? COL_DARKBTN : 0xFF22201E));
if (i == class_choice) draw_rect(bx + 2, 8, 38, 32, unlocked ? COL_ORANGE : 0xFF333333);
}
draw_rect(210, 66, 254, 162, 0xFF6A7078);
draw_rect(216, 72, 242, 146, 0xFF242926);
draw_rect(206, 224, 262, 8, 0xFF8A9098);
draw_rect(230, 221, 24, 3, COL_WHITE);
draw_rect(0, 244, SCR_WIDTH, 28, 0xFF1A1817);
int prev_id = is_class_unlocked(class_choice) ? class_choice : 0;
sceGuDisable(GU_TEXTURE_2D); sceGuDisable(GU_BLEND); sceGuEnable(GU_DEPTH_TEST);
sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
sceGumPerspective(50.0f, 16.0f / 9.0f, 0.1f, 50.0f);
sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
ScePspFVector3 ppos = { -0.95f, -0.98f, -2.85f };
sceGumTranslate(&ppos);
sceGumRotateY(preview_rot);
draw_character_model(prev_id, player_team, 0.0f);
sceGuFinish(); sceGuSync(0, 0);
pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
for (int i = 0; i < 9; i++) {
pspDebugScreenSetTextColor(i == class_choice ? COL_WHITE : COL_GRAY);
pspDebugScreenSetXY(5 + i * 7, 2); pspDebugScreenPrintf("%d", i + 1);
}
pspDebugScreenSetTextColor(COL_WHITE);
pspDebugScreenSetXY(33, 11); pspDebugScreenPrintf("%s", get_class_name(class_choice));
pspDebugScreenSetTextColor(COL_CREAM);
if (class_choice == 0) {
pspDebugScreenSetXY(33, 14); pspDebugScreenPrintf("- Health: 125");
pspDebugScreenSetXY(33, 16); pspDebugScreenPrintf("- Speed: 133%% (Fast)");
pspDebugScreenSetXY(33, 18); pspDebugScreenPrintf("- Double Jump");
pspDebugScreenSetXY(33, 20); pspDebugScreenPrintf("- Scattergun (6/32)");
} else if (class_choice == 1) {
pspDebugScreenSetXY(33, 14); pspDebugScreenPrintf("- Health: 200");
pspDebugScreenSetXY(33, 16); pspDebugScreenPrintf("- Speed: 80%%");
pspDebugScreenSetXY(33, 18); pspDebugScreenPrintf("- Rocket Jump");
pspDebugScreenSetXY(33, 20); pspDebugScreenPrintf("- Rocket Launcher");
} else if (class_choice == 2) {
pspDebugScreenSetXY(33, 14); pspDebugScreenPrintf("- Health: 175");
pspDebugScreenSetXY(33, 16); pspDebugScreenPrintf("- Speed: 100%%");
pspDebugScreenSetXY(33, 18); pspDebugScreenPrintf("- Close-range Fire");
pspDebugScreenSetXY(33, 20); pspDebugScreenPrintf("- Flamethrower (200)");
} else if (class_choice == 4) {
pspDebugScreenSetXY(33, 14); pspDebugScreenPrintf("- Health: 300");
pspDebugScreenSetXY(33, 16); pspDebugScreenPrintf("- Speed: 77%%");
pspDebugScreenSetXY(33, 18); pspDebugScreenPrintf("- (L) Spin Up Barrel");
pspDebugScreenSetXY(33, 20); pspDebugScreenPrintf("- Minigun (200)");
} else if (class_choice == 6) {
pspDebugScreenSetXY(33, 14); pspDebugScreenPrintf("- Health: 150");
pspDebugScreenSetXY(33, 16); pspDebugScreenPrintf("- Speed: 107%%");
pspDebugScreenSetXY(33, 18); pspDebugScreenPrintf("- Medi-Gun Heal Beam");
pspDebugScreenSetXY(33, 20); pspDebugScreenPrintf("- Overheals Allies");
} else if (class_choice == 7) {
pspDebugScreenSetXY(33, 14); pspDebugScreenPrintf("- Health: 125");
pspDebugScreenSetXY(33, 16); pspDebugScreenPrintf("- Speed: 100%%");
pspDebugScreenSetXY(33, 18); pspDebugScreenPrintf("- (L) Zoom Scope");
pspDebugScreenSetXY(33, 20); pspDebugScreenPrintf("- Sniper Rifle (25)");
} else {
pspDebugScreenSetTextColor(COL_GRAY);
pspDebugScreenSetXY(33, 15); pspDebugScreenPrintf("Class locked in");
pspDebugScreenSetXY(33, 17); pspDebugScreenPrintf("current version.");
}
pspDebugScreenSetTextColor(COL_WHITE);
pspDebugScreenSetXY(2, 31); pspDebugScreenPrintf(player_team == 1 ? "TEAM: BLU" : "TEAM: RED");
pspDebugScreenSetXY(38, 31); pspDebugScreenPrintf("(< / >) CLASS   (X) DEPLOY");
if (pr & PSP_CTRL_LEFT) class_choice = (class_choice + 8) % 9;
if (pr & PSP_CTRL_RIGHT) class_choice = (class_choice + 1) % 9;
if ((pr & PSP_CTRL_CROSS) && is_class_unlocked(class_choice)) {
player_class = class_choice;
if (player_class == 0) { max_hp = 125; max_clip = 6; max_res = 32; jumps_left = 2; }
else if (player_class == 1) { max_hp = 200; max_clip = 4; max_res = 20; jumps_left = 1; }
else if (player_class == 2) { max_hp = 175; max_clip = 200; max_res = 0; jumps_left = 1; }
else if (player_class == 4) { max_hp = 300; max_clip = 200; max_res = 0; jumps_left = 1; }
else if (player_class == 6) { max_hp = 150; max_clip = 100; max_res = 0; jumps_left = 1; }
else { max_hp = 125; max_clip = 25; max_res = 0; jumps_left = 1; }
hp = max_hp; ammo_clip = max_clip; ammo_res = max_res;
px = (player_team == 1) ? spawn_blu_x : spawn_red_x;
pz = (player_team == 1) ? spawn_blu_z : spawn_red_z;
py = 1.7f; vx = 0.0f; vy = 0.0f; vz = 0.0f;
yaw = (player_team == 1) ? spawn_blu_yaw : spawn_red_yaw;
pitch = 0.0f; crouched = 0; scoped = 0; sniper_trace = 0;
fire_cd = 0; reload_cd = 0; hurt_flash = 0;
minigun_vel = 0.0f; shake_x = 0.0f; shake_y = 0.0f;
setup_frames = intermission_sec * 60; dead_timer = 0;
blu_intel_stolen = 0; red_intel_stolen = 0; blu_score = 0; red_score = 0;
banner_timer = 0; win_team = 0; medic_heal_target = -1;
// Spawn 5 bots: 2 allies (indices 0,1) + 3 enemies (indices 2,3,4)
int enemy_team = (player_team == 1) ? 2 : 1;
for (int b = 0; b < MAX_BOTS; b++) {
Bot* bt = bots + b;
bt->team = (b < 2) ? player_team : enemy_team;
bt->class_id = pick_random_bot_class();
bt->max_hp = (bt->class_id == 4) ? 300 : ((bt->class_id == 1) ? 200 : ((bt->class_id == 2) ? 175 : ((bt->class_id == 6) ? 150 : 125)));
bt->max_ammo = (bt->class_id == 2 || bt->class_id == 4) ? 200 : 25;
bt->hp = bt->max_hp; bt->ammo = bt->max_ammo;
float z_off = (b % 3 - 1) * 1.4f;
bt->x = (bt->team == 1) ? spawn_blu_x : spawn_red_x;
bt->z = ((bt->team == 1) ? spawn_blu_z : spawn_red_z) + z_off;
bt->y = 0.0f; bt->yaw = (bt->team == 1) ? spawn_blu_yaw : spawn_red_yaw;
bt->walk = 0.0f; bt->dead_timer = 0; bt->fire_cd = 0; bt->has_intel = 0;
bt->wp = 0; bt->strafe_dir = (b % 2 == 0) ? 1.0f : -1.0f; bt->strafe_timer = 40 + b * 15;
bt->dmg_num = 0; bt->dmg_timer = 0; bt->dmg_y = 0.0f;
}
for (int r = 0; r < 8; r++) {
(rockets + r)->active = 0;
(explosions + r)->timer = 0;
}
state = 5;
}
}
else if (state == 5) {
pickup_spin += 0.045f;
if (pickup_spin > 6.28318f) pickup_spin -= 6.28318f;
shake_x = 0.0f; shake_y = 0.0f;
medic_heal_target = -1;
if (win_team == 0) {
if (setup_frames > 0) setup_frames--;
int gates_open = (setup_frames == 0) ? 1 : 0;
if (dead_timer > 0) {
scoped = 0; minigun_vel = 0.0f;
if (--dead_timer == 0) {
hp = max_hp; ammo_clip = max_clip; ammo_res = max_res;
px = (player_team == 1) ? spawn_blu_x : spawn_red_x;
pz = (player_team == 1) ? spawn_blu_z : spawn_red_z;
py = 1.7f; vx = 0.0f; vy = 0.0f; vz = 0.0f;
yaw = (player_team == 1) ? spawn_blu_yaw : spawn_red_yaw;
pitch = 0.0f; crouched = 0; reload_cd = 0; fire_cd = 0;
}
} else {
if (pr & PSP_CTRL_DOWN) {
if (!crouched) { crouched = 1; py -= 0.65f; }
else if (!check_collision(px, py + 0.65f, pz, 1.65f, gates_open, player_team)) { crouched = 0; py += 0.65f; }
}
float eye_h = crouched ? 1.05f : 1.7f;
if (player_class == 7 && (pr & PSP_CTRL_LTRIGGER)) scoped = !scoped;
int heavy_want_spin = (player_class == 4 && ((pad.Buttons & PSP_CTRL_LTRIGGER) || (pad.Buttons & PSP_CTRL_RTRIGGER)));
if (heavy_want_spin) {
minigun_vel += 0.018f;
if (minigun_vel > 0.42f) minigun_vel = 0.42f;
} else {
minigun_vel -= 0.012f;
if (minigun_vel < 0.0f) minigun_vel = 0.0f;
}
minigun_spin += minigun_vel;
int ax = (int)pad.Lx - 128, ay = (int)pad.Ly - 128;
float sens_div = scoped ? 5600.0f : 2200.0f;
float sens_div_y = scoped ? 6800.0f : 2800.0f;
if (abs(ax) > 18) yaw -= (float)ax / sens_div;
if (abs(ay) > 18) pitch -= (float)ay / sens_div_y;
if (pitch > 1.35f) pitch = 1.35f;
if (pitch < -1.35f) pitch = -1.35f;
float sp = (player_class == 0) ? 0.16f : ((player_class == 1) ? 0.11f : ((player_class == 4) ? 0.095f : ((player_class == 6) ? 0.135f : 0.125f)));
if (crouched || scoped || (player_class == 4 && minigun_vel > 0.15f)) sp *= 0.48f;
float fx = -sinf(yaw), fz = -cosf(yaw), rx = cosf(yaw), rz = -sinf(yaw);
float dx = vx, dz = vz;
int mv = 0;
if (pad.Buttons & PSP_CTRL_TRIANGLE) { dx += fx * sp; dz += fz * sp; mv = 1; }
if (pad.Buttons & PSP_CTRL_CROSS)    { dx -= fx * sp; dz -= fz * sp; mv = 1; }
if (pad.Buttons & PSP_CTRL_SQUARE)   { dx -= rx * sp; dz -= rz * sp; mv = 1; }
if (pad.Buttons & PSP_CTRL_CIRCLE)   { dx += rx * sp; dz += rz * sp; mv = 1; }
vx /= 1.08f; vz /= 1.08f;
if (fabsf(vx) < 0.002f) vx = 0.0f;
if (fabsf(vz) < 0.002f) vz = 0.0f;
if (!check_collision(px + dx, py, pz, eye_h, gates_open, player_team)) px += dx;
else if (!check_collision(px + dx, py + 0.55f, pz, eye_h, gates_open, player_team)) { px += dx; py += 0.45f; }
else vx = 0.0f;
if (!check_collision(px, py, pz + dz, eye_h, gates_open, player_team)) pz += dz;
else if (!check_collision(px, py + 0.55f, pz + dz, eye_h, gates_open, player_team)) { pz += dz; py += 0.45f; }
else vz = 0.0f;
int max_j = (player_class == 0) ? 2 : 1;
if ((pr & PSP_CTRL_UP) && jumps_left > 0) { vy = 0.22f; jumps_left--; }
py += vy; vy -= 0.012f;
float fl = get_floor_y(px, py, pz, eye_h);
if (py - eye_h <= fl) {
if (vy < -0.34f) { hp -= (int)((-vy - 0.34f) * 260.0f); hurt_flash = 12; }
py = fl + eye_h; vy = 0.0f; jumps_left = max_j; vx /= 1.4f; vz /= 1.4f;
}
if (py < -8.0f) hp = 0;
if (mv && vy == 0.0f) bob += 0.25f;
if (fire_cd > 0) fire_cd--;
if (flash_timer > 0) flash_timer--;
if (hurt_flash > 0) hurt_flash--;
if (sniper_trace > 0) sniper_trace--;
if (recoil > 0.0f) { recoil -= 0.08f; if (recoil < 0.0f) recoil = 0.0f; }
// MEDIC HEALING RADIUS & BEAM
if (player_class == 6) {
float best_d = 9.5f;
for (int b = 0; b < MAX_BOTS; b++) {
Bot* bt = bots + b;
if (bt->team == player_team && bt->dead_timer == 0) {
float d = sqrtf((bt->x - px) * (bt->x - px) + (bt->z - pz) * (bt->z - pz));
if (d < best_d && has_line_of_sight(px, py, pz, bt->x, bt->y + 1.0f, bt->z, gates_open, player_team)) {
best_d = d; medic_heal_target = b;
}
}
}
if (medic_heal_target >= 0 && (pad.Buttons & PSP_CTRL_RTRIGGER)) {
Bot* ally = bots + medic_heal_target;
if (++medic_tick >= 4) {
medic_tick = 0;
int overheal_cap = (ally->max_hp * 3) / 2;
if (ally->hp < overheal_cap) ally->hp += 2;
}
} else {
medic_heal_target = -1;
}
}
int continuous_fire = (player_class == 2 || (player_class == 4 && minigun_vel >= 0.36f));
int trigger_fire = (player_class == 6) ? 0 : (continuous_fire ? (pad.Buttons & PSP_CTRL_RTRIGGER) : (pr & PSP_CTRL_RTRIGGER));
if (trigger_fire && fire_cd == 0 && reload_cd == 0 && ammo_clip > 0) {
ammo_clip--; flash_timer = 3;
float c = cosf(pitch);
float dx_s = -sinf(yaw) * c, dy_s = sinf(pitch), dz_s = -cosf(yaw) * c;
if (player_class == 0) {
fire_cd = 28; recoil = 1.0f;
for (int b = 0; b < MAX_BOTS; b++) {
Bot* bt = bots + b;
if (bt->team != player_team && bt->dead_timer == 0) {
float bx = bt->x - px, by = (bt->y + 1.0f) - py, bz = bt->z - pz;
float bdist = sqrtf(bx * bx + by * by + bz * bz);
if (bdist < 14.0f && ((bx * dx_s + by * dy_s + bz * dz_s) / bdist) > 0.90f && has_line_of_sight(px, py, pz, bt->x, bt->y + 1.0f, bt->z, gates_open, player_team)) {
int dmg = (bdist < 5.0f) ? 75 : 35;
bt->hp -= dmg; bt->dmg_num = dmg; bt->dmg_timer = 45; bt->dmg_y = bt->y + 2.05f;
break;
}
}
}
} else if (player_class == 2) {
fire_cd = 3; recoil = 0.15f;
for (int e = 0; e < 8; e++) {
Explosion* ex = explosions + e;
if (ex->timer == 0) {
ex = (Explosion){ px + dx_s * 2.4f, py - 0.15f + dy_s * 2.4f, pz + dz_s * 2.4f, 6 };
break;
}
}
for (int b = 0; b < MAX_BOTS; b++) {
Bot bt = bots + b;
if (bt->team != player_team && bt->dead_timer == 0) {
float bx = bt->x - px, by = (bt->y + 1.0f) - py, bz = bt->z - pz;
float bdist = sqrtf(bx * bx + by * by + bz * bz);
if (bdist < 5.5f && ((bx * dx_s + by * dy_s + bz * dz_s) / bdist) > 0.85f) {
bt->hp -= 12; bt->dmg_num = 12; bt->dmg_timer = 30; bt->dmg_y = bt->y + 2.05f;
}
}
}
} else if (player_class == 4) {
fire_cd = 5; recoil = 0.35f;
shake_x = ((float)(rand() % 100) / 50.0f - 1.0f) * 0.014f;
shake_y = ((float)(rand() % 100) / 50.0f - 1.0f) * 0.014f;
for (int b = 0; b < MAX_BOTS; b++) {
Bot* bt = bots + b;
if (bt->team != player_team && bt->dead_timer == 0) {
float bx = bt->x - px, by = (bt->y + 1.0f) - py, bz = bt->z - pz;
float bdist = sqrtf(bx * bx + by * by + bz * bz);
if (bdist < 28.0f && ((bx * dx_s + by * dy_s + bz * dz_s) / bdist) > 0.94f && has_line_of_sight(px, py, pz, bt->x, bt->y + 1.0f, bt->z, gates_open, player_team)) {
bt->hp -= 16; bt->dmg_num = 16; bt->dmg_timer = 35; bt->dmg_y = bt->y + 2.05f;
break;
}
}
}
} else if (player_class == 7) {
fire_cd = 55; recoil = 1.15f;
float dist_hit = 80.0f;
for (float t = 1.8f; t < 80.0f; t += 0.5f) {
if (check_collision(px + dx_s * t, py + dy_s * t, pz + dz_s * t, 0.2f, gates_open, player_team)) {
dist_hit = t; break;
}
}
for (int b = 0; b < MAX_BOTS; b++) {
Bot* bt = bots + b;
if (bt->team != player_team && bt->dead_timer == 0) {
float bx = bt->x - px, by = (bt->y + 1.1f) - py, bz = bt->z - pz;
float bdist = sqrtf(bx * bx + by * by + bz * bz);
if (bdist < dist_hit && ((bx * dx_s + by * dy_s + bz * dz_s) / bdist) > 0.97f && has_line_of_sight(px, py, pz, bt->x, bt->y + 1.0f, bt->z, gates_open, player_team)) {
bt->hp -= 150; bt->dmg_num = 150; bt->dmg_timer = 50; bt->dmg_y = bt->y + 2.05f;
dist_hit = bdist;
break;
}
}
}
trace_x1 = px + dx_s * 1.8f; trace_y1 = py - 0.12f + dy_s * 1.8f; trace_z1 = pz + dz_s * 1.8f;
trace_x2 = px + dx_s * dist_hit; trace_y2 = py - 0.05f + dy_s * dist_hit; trace_z2 = pz + dz_s * dist_hit;
sniper_trace = 8;
} else {
fire_cd = 42; recoil = 1.0f;
for (int r = 0; r < 8; r++) {
Rocket* rk = rockets + r;
if (!rk->active) {
rk->vx = dx_s * 0.65f; rk->vy = dy_s * 0.65f; rk->vz = dz_s * 0.65f;
rk->x = px + rk->vx * 0.8f; rk->y = py - 0.12f + rk->vy * 0.8f; rk->z = pz + rk->vz * 0.8f;
rk->active = 1; break;
}
}
}
if (ammo_clip == 0 && ammo_res > 0) reload_cd = 50;
}
if ((player_class == 0 || player_class == 1) && (pr & PSP_CTRL_LTRIGGER) && ammo_clip < max_clip && ammo_res > 0 && reload_cd == 0) reload_cd = 50;
if (reload_cd > 0 && --reload_cd == 0) {
int need = max_clip - ammo_clip;
if (ammo_res < need) need = ammo_res;
ammo_clip += need; ammo_res -= need;
}
for (int l = 0; l < 2; l++) {
Locker* lk = lockers + l;
if (lk->cd > 0) lk->cd--;
if (lk->team == player_team && lk->cd == 0 && fabsf(px - lk->x) < 1.9f && fabsf(pz - lk->z) < 1.9f) {
if (hp < max_hp || ammo_clip < max_clip || ammo_res < max_res) {
hp = max_hp; ammo_clip = max_clip; ammo_res = max_res; reload_cd = 0; lk->cd = 120;
}
}
}
for (int i = 0; i < 6; i++) {
PickupBox* ab = ammo_boxes + i;
PickupBox* hb = health_boxes + i;
if (ab->timer == 0 && fabsf(px - ab->x) < 1.3f && fabsf(pz - ab->z) < 1.3f && fabsf((py - eye_h + 0.4f) - ab->y) < 1.5f) {
if (ammo_res < max_res || ammo_clip < max_clip) {
if (player_class == 2 || player_class == 4) { ammo_clip += 100; if (ammo_clip > max_clip) ammo_clip = max_clip; }
else if (player_class == 7) { ammo_clip += 12; if (ammo_clip > max_clip) ammo_clip = max_clip; }
else ammo_res = max_res;
ab->timer = 300;
}
}
if (hb->timer == 0 && fabsf(px - hb->x) < 1.3f && fabsf(pz - hb->z) < 1.3f && fabsf((py - eye_h + 0.4f) - hb->y) < 1.5f) {
if (hp < max_hp) { hp += max_hp / 2; if (hp > max_hp) hp = max_hp; hb->timer = 300; }
}
}
if (player_team == 1) {
if (!red_intel_stolen && fabsf(px - intel_red_x) < 2.2f && fabsf(pz - intel_red_z) < 2.2f) { red_intel_stolen = 1; banner_type = 1; banner_timer = 210; }
if (red_intel_stolen && fabsf(px - intel_blu_x) < 2.5f && fabsf(pz - intel_blu_z) < 2.5f) { red_intel_stolen = 0; blu_score++; banner_type = 2; banner_timer = 210; if (blu_score >= 3) { win_team = 1; win_choice = 0; } }
} else {
if (!blu_intel_stolen && fabsf(px - intel_blu_x) < 2.2f && fabsf(pz - intel_blu_z) < 2.2f) { blu_intel_stolen = 1; banner_type = 1; banner_timer = 210; }
if (blu_intel_stolen && fabsf(px - intel_red_x) < 2.5f && fabsf(pz - intel_red_z) < 2.5f) { blu_intel_stolen = 0; red_score++; banner_type = 2; banner_timer = 210; if (red_score >= 3) { win_team = 2; win_choice = 0; } }
}
}
// ALL 5 BOTS AI UPDATE (2 ALLIES + 3 ENEMIES)
int hit_chance = (bot_ai_level == 0) ? 28 : ((bot_ai_level == 1) ? 48 : 72);
for (int b = 0; b < MAX_BOTS; b++) {
Bot* bt = bots + b;
if (bt->dmg_timer > 0) {
bt->dmg_timer--;
bt->dmg_y += 0.012f;
}
if (bt->hp <= 0 && bt->dead_timer == 0) {
bt->hp = 0; bt->dead_timer = 420;
if (bt->has_intel) {
bt->has_intel = 0;
if (bt->team == 1) red_intel_stolen = 0; else blu_intel_stolen = 0;
}
}
if (bt->dead_timer > 0) {
if (--bt->dead_timer == 0) {
bt->class_id = pick_random_bot_class();
bt->max_hp = (bt->class_id == 4) ? 300 : ((bt->class_id == 1) ? 200 : ((bt->class_id == 2) ? 175 : ((bt->class_id == 6) ? 150 : 125)));
bt->max_ammo = (bt->class_id == 2 || bt->class_id == 4) ? 200 : 25;
bt->hp = bt->max_hp; bt->ammo = bt->max_ammo;
float z_off = (b % 3 - 1) * 1.4f;
bt->x = (bt->team == 1) ? spawn_blu_x : spawn_red_x;
bt->z = ((bt->team == 1) ? spawn_blu_z : spawn_red_z) + z_off;
bt->y = 0.0f; bt->wp = 0;
}
continue;
}
if (!gates_open) continue;
if (bt->fire_cd > 0) bt->fire_cd--;
if (--bt->strafe_timer <= 0) {
bt->strafe_timer = 35 + (rand() % 45);
bt->strafe_dir = ((rand() % 3) - 1) * 0.65f;
}
// Waypoint navigation out of spawn doors & across mid
float gx = (bt->team == 1) ? (bt->has_intel ? intel_blu_x : intel_red_x) : (bt->has_intel ? intel_red_x : intel_blu_x);
float gz = (bt->team == 1) ? (bt->has_intel ? intel_blu_z : intel_red_z) : (bt->has_intel ? intel_red_z : intel_blu_z);
                        if (bt->hp < bt->max_hp / 2) {
                            float best_d = 9999.0f;
                            for (int i = 0; i < 6; i++) {
                                PickupBox* hb = health_boxes + i;
                                if (hb->timer == 0) {
                                    float d = fabsf(hb->x - bt->x) + fabsf(hb->z - bt->z);
                                    if (d < best_d) { best_d = d; gx = hb->x; gz = hb->z; }
                                }
                            }
                        } else if (bt->ammo <= 3) {
                            float best_d = 9999.0f;
                            for (int i = 0; i < 6; i++) {
                                PickupBox* ab = ammo_boxes + i;
                                if (ab->timer == 0) {
                                    float d = fabsf(ab->x - bt->x) + fabsf(ab->z - bt->z);
                                    if (d < best_d) { best_d = d; gx = ab->x; gz = ab->z; }
                                }
                            }
                        } else if (bt->class_id == 6 && !bt->has_intel) {
                            // Medic bot follows and heals nearest injured teammate
                            float best_d = 9999.0f;
                            if (bt->team == player_team && dead_timer == 0 && hp < max_hp) {
                                best_d = fabsf(px - bt->x) + fabsf(pz - bt->z);
                                gx = px; gz = pz;
                            }
                            for (int o = 0; o < 5; o++) {
                                if (o == b) continue;
                                Bot* ally = bots + o;
                                if (ally->active && ally->team == bt->team && ally->dead_timer == 0 && ally->hp < ally->max_hp) {
                                    float d = fabsf(ally->x - bt->x) + fabsf(ally->z - bt->z);
                                    if (d < best_d) { best_d = d; gx = ally->x; gz = ally->z; }
                                }
                            }
                        } else {
                            // Waypoint routing so bots exit spawn rooms and cross mid smoothly
                            float spawn_exit_x = (bt->team == 1) ? -2.0f : 2.0f;
                            float spawn_exit_z = (bt->team == 1) ? -28.0f : 28.0f;
                            float mid_entry_z  = (bt->team == 1) ? -14.0f : 14.0f;
                            float mid_exit_z   = (bt->team == 1) ? 14.0f : -14.0f;

                            if (bt->wp == 0) {
                                gx = spawn_exit_x; gz = spawn_exit_z;
                                if (fabsf(bt->x - gx) < 2.2f && fabsf(bt->z - gz) < 2.2f) bt->wp = 1;
                            } else if (bt->wp == 1) {
                                gx = 0.0f; gz = mid_entry_z;
                                if (fabsf(bt->x - gx) < 2.5f && fabsf(bt->z - gz) < 2.5f) bt->wp = 2;
                            } else if (bt->wp == 2) {
                                gx = 0.0f; gz = mid_exit_z;
                                if (fabsf(bt->x - gx) < 2.5f && fabsf(bt->z - gz) < 2.5f) bt->wp = 3;
                            }
                        }

                        // Medic bot healing beam
                        if (bt->class_id == 6) {
                            if (bt->team == player_team && dead_timer == 0) {
                                float d_pl = sqrtf((px - bt->x) * (px - bt->x) + (pz - bt->z) * (pz - bt->z));
                                if (d_pl < 7.5f && has_line_of_sight(bt->x, bt->y + 1.2f, bt->z, px, py, pz, gates_open, bt->team)) {
                                    bt->heal_target = 100;
                                    bt->heal_tx = px; bt->heal_ty = py - 0.35f; bt->heal_tz = pz;
                                    if (hp < max_hp && (setup_frames % 5 == 0)) hp++;
                                }
                            }
                            if (bt->heal_target == -1) {
                                for (int o = 0; o < 5; o++) {
                                    if (o == b) continue;
                                    Bot* ally = bots + o;
                                    if (ally->active && ally->team == bt->team && ally->dead_timer == 0) {
                                        float d_al = sqrtf((ally->x - bt->x) * (ally->x - bt->x) + (ally->z - bt->z) * (ally->z - bt->z));
                                        if (d_al < 7.5f && has_line_of_sight(bt->x, bt->y + 1.2f, bt->z, ally->x, ally->y + 1.1f, ally->z, gates_open, bt->team)) {
                                            bt->heal_target = o;
                                            bt->heal_tx = ally->x; bt->heal_ty = ally->y + 1.05f; bt->heal_tz = ally->z;
                                            if (ally->hp < ally->max_hp && (setup_frames % 5 == 0)) ally->hp++;
                                            break;
                                        }
                                    }
                                }
                            }
                        }

                        // Find closest visible enemy (Player or Enemy Bot)
                        float best_enemy_d = 25.0f;
                        int target_type = 0; // 1 = player, 2 = bot
                        int target_idx = -1;
                        float tx_e = 0, ty_e = 0, tz_e = 0;

                        if (bt->team != player_team && dead_timer == 0) {
                            float d_pl = sqrtf((px - bt->x) * (px - bt->x) + (pz - bt->z) * (pz - bt->z));
                            if (d_pl < best_enemy_d && has_line_of_sight(bt->x, bt->y + 1.2f, bt->z, px, py, pz, gates_open, bt->team)) {
                                best_enemy_d = d_pl; target_type = 1;
                                tx_e = px; ty_e = py - 0.25f; tz_e = pz;
                            }
                        }
                        for (int o = 0; o < 5; o++) {
                            Bot* en = bots + o;
                            if (en->active && en->team != bt->team && en->dead_timer == 0) {
                                float d_en = sqrtf((en->x - bt->x) * (en->x - bt->x) + (en->z - bt->z) * (en->z - bt->z));
                                if (d_en < best_enemy_d && has_line_of_sight(bt->x, bt->y + 1.2f, bt->z, en->x, en->y + 1.1f, en->z, gates_open, bt->team)) {
                                    best_enemy_d = d_en; target_type = 2; target_idx = o;
                                    tx_e = en->x; ty_e = en->y + 1.05f; tz_e = en->z;
                                }
                            }
                        }

                        // Bot combat with human-like inaccuracy based on bot_ai_level
                        if (target_type > 0 && bt->ammo > 0) {
                            float dx_e = tx_e - bt->x, dz_e = tz_e - bt->z;
                            bt->yaw = atan2f(-dx_e, -dz_e);
                            if (bt->fire_cd == 0) {
                                bt->ammo--;
                                int cd_mult = (bot_ai_level == 0) ? 3 : ((bot_ai_level == 1) ? 2 : 1);
                                bt->fire_cd = ((bt->class_id == 4) ? 14 : ((bt->class_id == 2) ? 10 : 48)) * cd_mult;

                                // Human-like aim spread
                                float spread = (bot_ai_level == 0) ? 0.35f : ((bot_ai_level == 1) ? 0.18f : 0.07f);
                                float err_x = ((float)(rand() % 100) / 50.0f - 1.0f) * spread;
                                float err_z = ((float)(rand() % 100) / 50.0f - 1.0f) * spread;

                                if (bt->class_id == 1) {
                                    for (int r = 0; r < 12; r++) {
                                        Rocket* rk = rockets + r;
                                        if (!rk->active) {
                                            float inv = 1.0f / (best_enemy_d > 0.1f ? best_enemy_d : 0.1f);
                                            rk->vx = (dx_e * inv + err_x) * 0.55f;
                                            rk->vy = ((ty_e - (bt->y + 1.1f)) * inv) * 0.55f;
                                            rk->vz = (dz_e * inv + err_z) * 0.55f;
                                            rk->x = bt->x + rk->vx * 1.4f;
                                            rk->y = bt->y + 1.1f;
                                            rk->z = bt->z + rk->vz * 1.4f;
                                            rk->owner_team = bt->team;
                                            rk->active = 1; break;
                                        }
                                    }
                                } else {
                                    float max_rng = (bt->class_id == 2) ? 6.2f : 24.0f;
                                    int hit_chance = (bot_ai_level == 0) ? 30 : ((bot_ai_level == 1) ? 55 : 80);
                                    if (best_enemy_d < max_rng && (rand() % 100) < hit_chance) {
                                        int dmg = (bt->class_id == 7) ? 45 : ((bt->class_id == 4) ? 9 : ((bt->class_id == 6) ? 10 : 16));
                                        if (target_type == 1) {
                                            hp -= dmg; hurt_flash = 8;
                                        } else if (target_idx >= 0) {
                                            (bots + target_idx)->hp -= dmg;
                                        }
                                    }
                                }
                            }
                        }

                        // Bot movement with unstuck timer
                        float tx = gx - bt->x, tz = gz - bt->z;
                        float td = sqrtf(tx * tx + tz * tz);
                        if (td > 0.45f) {
                            if (target_type == 0) bt->yaw = atan2f(-tx, -tz);
float bsp = (bt->class_id == 0) ? 0.12f : ((bt->class_id == 4) ? 0.075f : 0.098f);
float step_x = (tx / td) * bsp, step_z = (tz / td) * bsp;
float old_bx = bt->x, old_bz = bt->z;
if (!check_collision(bt->x + step_x, bt->y + 1.6f, bt->z, 1.55f, gates_open, bt->team)) bt->x += step_x;
else if (!check_collision(bt->x, bt->y + 1.6f, bt->z + bsp, 1.55f, gates_open, bt->team)) bt->z += bsp;
else if (!check_collision(bt->x, bt->y + 1.6f, bt->z - bsp, 1.55f, gates_open, bt->team)) bt->z -= bsp;
if (!check_collision(bt->x, bt->y + 1.6f, bt->z + step_z, 1.55f, gates_open, bt->team)) bt->z += step_z;
else if (!check_collision(bt->x + bsp, bt->y + 1.6f, bt->z, 1.55f, gates_open, bt->team)) bt->x += bsp;
else if (!check_collision(bt->x - bsp, bt->y + 1.6f, bt->z, 1.55f, gates_open, bt->team)) bt->x -= bsp;
if (fabsf(bt->x - old_bx) + fabsf(bt->z - old_bz) < 0.02f) {
bt->stuck_timer++;
if (bt->stuck_timer > 25) {
float side = ((rand() % 2) == 0) ? 0.35f : -0.35f;
if (!check_collision(bt->x + side, bt->y + 1.6f, bt->z, 1.55f, gates_open, bt->team)) bt->x += side;
if (!check_collision(bt->x, bt->y + 1.6f, bt->z + side, 1.55f, gates_open, bt->team)) bt->z += side;
bt->stuck_timer = 0;
}
} else {
bt->stuck_timer = 0;
}
bt->walk += 0.25f;
}
float bfl = get_floor_y(bt->x, bt->y + 1.6f, bt->z, 1.6f);
if (bfl > -9.0f) bt->y = bfl;
// Bot pickups
for (int i = 0; i < 6; i++) {
PickupBox* hb = health_boxes + i;
PickupBox* ab = ammo_boxes + i;
if (hb->timer == 0 && fabsf(bt->x - hb->x) < 1.4f && fabsf(bt->z - hb->z) < 1.4f && bt->hp < bt->max_hp) {
bt->hp += bt->max_hp / 2; if (bt->hp > bt->max_hp) bt->hp = bt->max_hp;
hb->timer = 300;
}
if (ab->timer == 0 && fabsf(bt->x - ab->x) < 1.4f && fabsf(bt->z - ab->z) < 1.4f && bt->ammo < bt->max_ammo) {
bt->ammo = bt->max_ammo; ab->timer = 300;
}
}
// Bot CTF Intel capture
if (bt->team == 1) {
if (!red_intel_stolen && !bt->has_intel && fabsf(bt->x - intel_red_x) < 2.2f && fabsf(bt->z - intel_red_z) < 2.2f) {
red_intel_stolen = 1; bt->has_intel = 1; bt->wp = 2;
}
if (bt->has_intel && fabsf(bt->x - intel_blu_x) < 2.5f && fabsf(bt->z - intel_blu_z) < 2.5f) {
red_intel_stolen = 0; bt->has_intel = 0; bt->wp = 0; blu_score++;
if (blu_score >= 3) { win_team = 1; win_choice = 0; }
}
} else {
if (!blu_intel_stolen && !bt->has_intel && fabsf(bt->x - intel_blu_x) < 2.2f && fabsf(bt->z - intel_blu_z) < 2.2f) {
blu_intel_stolen = 1; bt->has_intel = 1; bt->wp = 2;
}
if (bt->has_intel && fabsf(bt->x - intel_red_x) < 2.5f && fabsf(bt->z - intel_red_z) < 2.5f) {
blu_intel_stolen = 0; bt->has_intel = 0; bt->wp = 0; red_score++;
if (red_score >= 3) { win_team = 2; win_choice = 0; }
}
}
}
}
for (int i = 0; i < 6; i++) {
if ((ammo_boxes + i)->timer > 0) (ammo_boxes + i)->timer--;
if ((health_boxes + i)->timer > 0) (health_boxes + i)->timer--;
}
if (banner_timer > 0) banner_timer--;
for (int r = 0; r < 12; r++) {
Rocket* rk = rockets + r;
if (!rk->active) continue;
rk->x += rk->vx; rk->y += rk->vy; rk->z += rk->vz;
int hit_bot = 0;
for (int b = 0; b < 5; b++) {
Bot* bt = bots + b;
if (bt->active && bt->dead_timer == 0 && bt->team != rk->owner_team &&
fabsf(rk->x - bt->x) < 0.85f && fabsf(rk->z - bt->z) < 0.85f && fabsf(rk->y - (bt->y + 1.0f)) < 1.15f) {
hit_bot = 1; break;
}
}
if (hit_bot || rk->y <= -0.95f || rk->y >= 10.0f || check_collision(rk->x, rk->y + 0.2f, rk->z, 0.4f, gates_open, 0)) {
rk->active = 0;
for (int e = 0; e < 12; e++) {
Explosion* ex = explosions + e;
if (ex->timer == 0) { ex = (Explosion){ rk->x, rk->y, rk->z, 15 }; break; }
}
for (int b = 0; b < 5; b++) {
Bot bt = bots + b;
if (bt->active && bt->dead_timer == 0 && bt->team != rk->owner_team) {
float bdx = bt->x - rk->x, bdz = bt->z - rk->z;
float bdist = sqrtf(bdx * bdx + bdz * bdz);
if (bdist < 3.8f) {
int dmg = (int)(((3.8f - bdist) / 3.8f) * 95.0f);
if (dmg < 15) dmg = 15;
bt->hp -= dmg;
if (rk->owner_team == player_team) spawn_damage_popup(bt->x, bt->y + 2.0f, bt->z, dmg);
}
}
}
if (dead_timer == 0) {
float eye_h = crouched ? 1.05f : 1.7f;
float dx_p = px - rk->x, dy_p = (py - eye_h / 2.0f) - rk->y, dz_p = pz - rk->z;
float dist = sqrtf(dx_p * dx_p + dy_p * dy_p + dz_p * dz_p);
if (dist < 4.5f) {
float force = (4.5f - dist) / 4.5f;
if (dist < 0.1f) dist = 0.1f;
float mult = (vy != 0.0f || crouched) ? 0.44f : 0.30f;
vx += (dx_p / dist) * force * mult; vz += (dz_p / dist) * force * mult;
vy += (0.28f + (dy_p / dist) * 0.18f) * force * (crouched ? 1.25f : 1.0f);
if (rk->owner_team != player_team || dist < 2.2f) {
int dmg = (int)(force * 46.0f);
hp -= (dmg < 15) ? 15 : dmg; hurt_flash = 10;
}
}
}
}
}
for (int e = 0; e < 12; e++) if ((explosions + e)->timer > 0) (explosions + e)->timer--;
if (hp <= 0 && dead_timer == 0) {
hp = 0; dead_timer = 600; scoped = 0;
py = get_floor_y(px, py, pz, 1.05f) + 0.35f;
int any_bot_intel = 0;
for (int b = 0; b < 5; b++) if ((bots + b)->has_intel) any_bot_intel = 1;
if (player_team == 1 && !any_bot_intel) red_intel_stolen = 0;
if (player_team == 2 && !any_bot_intel) blu_intel_stolen = 0;
}
if (pr & PSP_CTRL_SELECT) state = 1;
}
int gates_open = (setup_frames == 0) ? 1 : 0;
sceGuClearColor(current_map == 0 ? 0xFF282B30 : (current_map == 1 ? 0xFFE5A864 : 0xFF281C14));
sceGuClearDepth(0);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuDisable(GU_TEXTURE_2D); sceGuDisable(GU_BLEND); sceGuEnable(GU_DEPTH_TEST);
sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
sceGumPerspective(scoped ? 26.0f : 72.0f, 16.0f / 9.0f, 0.08f, 350.0f);
sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
sceGumRotateX(-(pitch + shake_y)); sceGumRotateY(-(yaw + shake_x));
ScePspFVector3 cp = { -px, -py, -pz };
sceGumTranslate(&cp);
sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
if (current_map >= 1) draw_skybox(px, py, pz, current_map);
for (int i = 0; i < map_count; i++) {
MapBox* b = map_boxes + i;
if (b->gate_team == 0) draw_subdivided_box(b->x, b->y, b->z, b->sx, b->sy, b->sz, b->ct, b->cs);
}
for (int l = 0; l < 2; l++) {
Locker* lk = lockers + l;
draw_resupply_locker(lk->x, lk->y, lk->z, lk->team);
}
if (!blu_intel_stolen) draw_intel_briefcase(intel_blu_x, intel_blu_y, intel_blu_z, 1);
if (!red_intel_stolen) draw_intel_briefcase(intel_red_x, intel_red_y, intel_red_z, 2);
// Render all 5 Bots + Medic Healing Beams
for (int b = 0; b < 5; b++) {
Bot* bt = bots + b;
if (!bt->active || bt->dead_timer > 0) continue;
sceGumPushMatrix();
ScePspFVector3 bpos = { bt->x, bt->y, bt->z };
sceGumTranslate(&bpos);
sceGumRotateY(bt->yaw);
draw_character_model(bt->class_id, bt->team, bt->walk);
if (bt->has_intel) draw_intel_briefcase(0.0f, 1.25f, 0.25f, (bt->team == 1) ? 2 : 1);
sceGumPopMatrix();
if (bt->class_id == 6 && bt->heal_target != -1) {
unsigned int beam_c = (bt->team == 1) ? 0xFFFFAA33 : 0xFF3355FF;
for (int s = 1; s <= 10; s++) {
float t = (float)s / 10.0f;
float bx_l = bt->x + (bt->heal_tx - bt->x) * t;
float by_l = (bt->y + 1.0f) + (bt->heal_ty - (bt->y + 1.0f)) * t + sinf(pickup_spin * 3.0f + t * 6.0f) * 0.08f;
float bz_l = bt->z + (bt->heal_tz - bt->z) * t;
draw_3d_box(bx_l, by_l, bz_l, 0.12f, 0.12f, 0.12f, beam_c, beam_c);
}
}
}
// Player Medic Healing Beam
if (player_class == 6 && player_heal_target >= 0) {
Bot* ally = bots + player_heal_target;
unsigned int beam_c = (player_team == 1) ? 0xFFFFAA33 : 0xFF3355FF;
float sx_b = px - sinf(yaw) * 0.5f, sy_b = py - 0.18f, sz_b = pz - cosf(yaw) * 0.5f;
for (int s = 1; s <= 12; s++) {
float t = (float)s / 12.0f;
float bx_l = sx_b + (ally->x - sx_b) * t;
float by_l = sy_b + ((ally->y + 1.05f) - sy_b) * t + sinf(pickup_spin * 4.0f + t * 6.0f) * 0.09f;
float bz_l = sz_b + (ally->z - sz_b) * t;
draw_3d_box(bx_l, by_l, bz_l, 0.13f, 0.13f, 0.13f, beam_c, beam_c);
}
}
// Floating Red Damage Numbers
for (int d = 0; d < 12; d++) {
DmgPopup* dp = dmg_popups + d;
if (dp->timer > 0) draw_damage_number_3d(dp->x, dp->y, dp->z, dp->dmg, yaw);
}
for (int i = 0; i < 6; i++) {
PickupBox* ab = ammo_boxes + i;
PickupBox* hb = health_boxes + i;
if (ab->timer == 0) draw_spinning_ammo(ab->x, ab->y, ab->z, pickup_spin);
if (hb->timer == 0) draw_spinning_health(hb->x, hb->y, hb->z, pickup_spin);
}
for (int r = 0; r < 12; r++) {
Rocket* rk = rockets + r;
if (rk->active) draw_3d_box(rk->x, rk->y, rk->z, 0.25f, 0.25f, 0.25f, 0xFF33AAFF, 0xFF2244FF);
}
for (int e = 0; e < 12; e++) {
Explosion* ex = explosions + e;
if (ex->timer > 0) {
float sz = (16 - ex->timer) * 0.16f;
draw_3d_box(ex->x, ex->y, ex->z, sz, sz, sz, 0xFF44EEFF, 0xFF1155FF);
}
}
if (sniper_trace > 0) {
for (int s = 1; s <= 14; s++) {
float t = (float)s / 14.0f;
draw_3d_box(trace_x1 + (trace_x2 - trace_x1) * t, trace_y1 + (trace_y2 - trace_y1) * t, trace_z1 + (trace_z2 - trace_z1) * t, 0.05f, 0.05f, 0.05f, 0xFF66FFFF, 0xFF33CCFF);
}
}
sceGuEnable(GU_BLEND); sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
for (int i = 0; i < map_count; i++) {
MapBox* b = map_boxes + i;
if (b->gate_team != 0) {
if (b->gate_team != player_team || !gates_open) {
draw_3d_box(b->x, b->y, b->z, b->sx, b->sy, b->sz, b->ct, b->cs);
}
}
}
sceGuDisable(GU_BLEND);
sceGuClear(GU_DEPTH_BUFFER_BIT);
if (dead_timer == 0 && !scoped) draw_viewmodel(player_class, player_team, bob, recoil, flash_timer, minigun_spin, (player_heal_target >= 0) ? 1 : 0);
if (scoped) {
draw_rect(0, 0, 120, SCR_HEIGHT, 0xEE080A0C);
draw_rect(360, 0, 120, SCR_HEIGHT, 0xEE080A0C);
draw_rect(120, 0, 240, 26, 0xEE080A0C);
draw_rect(120, 246, 240, 26, 0xEE080A0C);
draw_rect(120, 135, 240, 2, 0xAA111111);
draw_rect(239, 26, 2, 220, 0xAA111111);
draw_rect(238, 134, 4, 4, 0xFF2222EE);
}
if (hurt_flash > 0 || dead_timer > 0) { draw_rect(0, 0, SCR_WIDTH, 10, 0x881111EE); draw_rect(0, SCR_HEIGHT - 10, SCR_WIDTH, 10, 0x881111EE); }
if (!gates_open) {
draw_rect(162, 4, 44, 18, COL_BLU);
draw_rect(206, 4, 68, 18, COL_PANEL);
draw_rect(274, 4, 44, 18, COL_RED);
draw_rect(206, 4, 68, 2, COL_ORANGE);
} else {
draw_rect(186, 4, 54, 18, COL_BLU);
draw_rect(240, 4, 54, 18, COL_RED);
}
draw_rect(10, 224, 104, 38, COL_PANEL); draw_rect(10, 224, 104, 3, (player_team == 1) ? COL_BLU : COL_RED);
draw_rect(120, 224, 104, 38, COL_PANEL); draw_rect(120, 224, 104, 3, COL_ORANGE);
if (dead_timer > 0) { draw_rect(110, 106, 260, 46, COL_PANEL); draw_rect(110, 106, 260, 2, 0xFF2222EE); }
if (banner_timer > 0) { draw_rect(70, 194, 340, 22, COL_PANEL); draw_rect(70, 194, 340, 2, COL_ORANGE); }
if (win_team > 0) {
draw_rect(110, 74, 260, 120, COL_PANEL); draw_rect(110, 74, 260, 3, (win_team == 1) ? COL_BLU : COL_RED);
draw_rect(132, 150, 100, 24, (win_choice == 0) ? COL_ORANGE : COL_DARKBTN);
draw_rect(248, 150, 100, 24, (win_choice == 1) ? COL_ORANGE : COL_DARKBTN);
}
sceGuFinish(); sceGuSync(0, 0);
pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
if (!gates_open) {
pspDebugScreenSetXY(24, 1); pspDebugScreenPrintf("BLU:%d", blu_score);
pspDebugScreenSetXY(40, 1); pspDebugScreenPrintf("RED:%d", red_score);
int sec_left = (setup_frames + 59) / 60;
pspDebugScreenSetTextColor(COL_WHITE);
pspDebugScreenSetXY(32, 1); pspDebugScreenPrintf("%02d:%02d", sec_left / 60, sec_left % 60);
} else {
pspDebugScreenSetXY(28, 1); pspDebugScreenPrintf("BLU:%d", blu_score);
pspDebugScreenSetXY(36, 1); pspDebugScreenPrintf("RED:%d", red_score);
}
if (dead_timer == 0 && !scoped) { pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(34, 16); pspDebugScreenPrintf("+"); }
const char* cname = (player_class == 0) ? "SCOUT" : ((player_class == 1) ? "SOLDIER" : ((player_class == 2) ? "PYRO" : ((player_class == 4) ? "HEAVY" : ((player_class == 6) ? "MEDIC" : "SNIPER"))));
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(3, 29); pspDebugScreenPrintf("%s", cname);
pspDebugScreenSetTextColor(hp < 50 ? 0xFF3333FF : COL_WHITE);
pspDebugScreenSetXY(3, 31); pspDebugScreenPrintf("HP: %d", hp);
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(18, 29); pspDebugScreenPrintf("AMMO");
if (player_class == 6) {
pspDebugScreenSetTextColor(player_heal_target >= 0 ? COL_ORANGE : COL_GRAY);
pspDebugScreenSetXY(18, 31); pspDebugScreenPrintf(player_heal_target >= 0 ? "HEALING" : "MEDI-GUN");
} else if (reload_cd > 0) {
pspDebugScreenSetTextColor(COL_ORANGE); pspDebugScreenSetXY(18, 31); pspDebugScreenPrintf("RELOAD...");
} else if (player_class == 2 || player_class == 4 || player_class == 7) {
pspDebugScreenSetXY(18, 31); pspDebugScreenPrintf("%d / %d", ammo_clip, max_clip);
} else {
pspDebugScreenSetXY(18, 31); pspDebugScreenPrintf("%d / %d", ammo_clip, ammo_res);
}
if (crouched && dead_timer == 0) { pspDebugScreenSetTextColor(COL_GRAY); pspDebugScreenSetXY(2, 26); pspDebugScreenPrintf("[CROUCH]"); }
if (dead_timer > 0) {
pspDebugScreenSetTextColor(0xFF3333FF); pspDebugScreenSetXY(28, 14); pspDebugScreenPrintf("YOU ARE DEAD!");
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(22, 16); pspDebugScreenPrintf("RESPAWN IN: %d SEC", (dead_timer + 59) / 60);
}
if (banner_timer > 0) {
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(14, 25);
pspDebugScreenPrintf(banner_type == 1 ? "WE HAVE TAKEN THE ENEMY INTELLIGENCE!" : "INTELLIGENCE CAPTURED! +1 POINT!");
}
if (!gates_open && win_team == 0) { pspDebugScreenSetTextColor(COL_ORANGE); pspDebugScreenSetXY(28, 4); pspDebugScreenPrintf("SPAWN LOCKED"); }
if (win_team > 0) {
pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(24, 11);
pspDebugScreenPrintf(win_team == 1 ? "BLU TEAM VICTORY! (3:0)" : "RED TEAM VICTORY! (3:0)");
pspDebugScreenSetTextColor(COL_GRAY); pspDebugScreenSetXY(26, 13); pspDebugScreenPrintf("MATCH FINISHED!");
pspDebugScreenSetTextColor(win_choice == 0 ? COL_WHITE : COL_GRAY); pspDebugScreenSetXY(20, 20); pspDebugScreenPrintf("PLAY AGAIN");
pspDebugScreenSetTextColor(win_choice == 1 ? COL_WHITE : COL_GRAY); pspDebugScreenSetXY(37, 20); pspDebugScreenPrintf("MAIN MENU");
if (pr & PSP_CTRL_LEFT) win_choice = 0;
if (pr & PSP_CTRL_RIGHT) win_choice = 1;
if (pr & PSP_CTRL_CROSS) {
if (win_choice == 0) {
hp = max_hp; ammo_clip = max_clip; ammo_res = max_res;
px = (player_team == 1) ? spawn_blu_x : spawn_red_x; pz = (player_team == 1) ? spawn_blu_z : spawn_red_z;
py = 1.7f; vx = 0.0f; vy = 0.0f; vz = 0.0f; yaw = (player_team == 1) ? spawn_blu_yaw : spawn_red_yaw;
pitch = 0.0f; crouched = 0; scoped = 0; minigun_vel = 0.0f;
setup_frames = intermission_sec * 60; dead_timer = 0;
blu_intel_stolen = 0; red_intel_stolen = 0; blu_score = 0; red_score = 0; banner_timer = 0; win_team = 0;
init_bots(player_team);
} else state = 1;
}
}
}
sceDisplayWaitVblankStart();
fb = sceGuSwapBuffers();
}
sceGuTerm(); sceKernelExitGame();
return 0;
}
