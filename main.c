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
#include <stdio.h>
#include <math.h>

PSP_MODULE_INFO("TF2_PSP", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define BUF_WIDTH 512
#define SCR_WIDTH 480
#define SCR_HEIGHT 272

#define COL_WHITE   0xFFFFFFFF
#define COL_CREAM   0xFFD8E6EE
#define COL_GRAY    0xFFAAAAAA
#define COL_DARK    0xFF23201E
#define COL_PANEL   0xEE2B2724
#define COL_PANEL2  0xEE1E1B19
#define COL_BORDER  0xFF5A534C
#define COL_ORANGE  0xFF286ED6
#define COL_GREEN   0xFF3E8E46
#define COL_BLU     0xFFD07030
#define COL_RED     0xFF3535D0
#define COL_BOARD   0xFF2D4635

typedef struct { unsigned int color; short x, y, z; } ColorVertex;
typedef struct { unsigned int color; float x, y, z; } Vertex3D;
typedef struct { float x, y, z, sx, sy, sz; unsigned int ct, cs; int gate_team; } MapBox;
typedef struct { float x, y, z; int timer; } PickupBox;
typedef struct { float x, y, z, vx, vy, vz; int active, team; } Rocket;
typedef struct { float x, y, z; int timer; } Explosion;
typedef struct { float x, y, z; int team, cd; } Locker;
typedef struct {
    int active, team, cls, hp, max_hp;
    int dead_timer, fire_cd, has_intel, wp, kills, deaths, score;
    float x, y, z, yaw, walk;
    char name[16];
} Bot;

MapBox map_boxes[150];
int map_count = 0;
PickupBox ammo_boxes[6];
PickupBox health_boxes[6];
Rocket rockets[12];
Explosion explosions[10];
Locker lockers[2];
Bot bots[8];
int current_map = 0;

#define MAX_VBUF_VERTS 32000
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

int bgm_stream_thread(SceSize args, void* argp) {
    int ch = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, 1024, PSP_AUDIO_FORMAT_STEREO);
    short* out_buf = (short*)memalign(64, 1024 * 4);
    short* read_buf = (short*)memalign(64, 1024 * 4);
    memset(out_buf, 0, 1024 * 4);

    const char* names[4] = { "music.wav", "class.wav", "theme.wav", "sound.wav" };
    SceUID fd = -1;
    int wav_ch = 2, data_start = 44, data_size = 0, read_pos = 0;

    for (int i = 0; i < 4; i++) {
        fd = sceIoOpen(names[i], PSP_O_RDONLY, 0777);
        if (fd >= 0) break;
    }
    if (fd >= 0) {
        unsigned char hdr[64];
        int n = sceIoRead(fd, hdr, 64);
        int file_sz = sceIoLseek32(fd, 0, PSP_SEEK_END);
        if (n >= 44) {
            wav_ch = *(short*)(hdr + 22);
            if (wav_ch != 1 && wav_ch != 2) wav_ch = 2;
        }
        data_start = 44;
        data_size = file_sz - 44;
        sceIoLseek32(fd, data_start, PSP_SEEK_SET);
    }

    while (!bgm_quit) {
        if (bgm_play && fd >= 0 && data_size > 4096) {
            int req = 1024 * 2 * wav_ch;
            if (read_pos + req > data_size) {
                sceIoLseek32(fd, data_start, PSP_SEEK_SET);
                read_pos = 0;
            }
            int got = sceIoRead(fd, read_buf, req);
            read_pos += got;
            if (got < req) {
                memset(out_buf, 0, 1024 * 4);
                sceIoLseek32(fd, data_start, PSP_SEEK_SET);
                read_pos = 0;
            } else if (wav_ch == 2) {
                memcpy(out_buf, read_buf, 1024 * 4);
            } else {
                for (int i = 0; i < 1024; i++) {
                    out_buf[i * 2] = read_buf[i];
                    out_buf[i * 2 + 1] = read_buf[i];
                }
            }
            sceAudioOutputPannedBlocking(ch, PSP_AUDIO_VOLUME_MAX, PSP_AUDIO_VOLUME_MAX, out_buf);
        } else {
            memset(out_buf, 0, 1024 * 4);
            sceAudioOutputPannedBlocking(ch, 0, 0, out_buf);
        }
    }
    if (fd >= 0) sceIoClose(fd);
    sceAudioChRelease(ch);
    free(out_buf);
    free(read_buf);
    return 0;
}

void add_box(float x, float y, float z, float sx, float sy, float sz, unsigned int ct, unsigned int cs, int gate_team) {
    if (map_count >= 150) return;
    MapBox* b = &map_boxes[map_count++];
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
for (int i = 0; i < 12; i++) rockets[i].active = 0;
for (int i = 0; i < 10; i++) explosions[i].timer = 0;
if (m == 0) build_turbine_map();
else if (m == 1) build_2fort_map();
else build_doublecross_map();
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

void draw_panel(int x, int y, int w, int h, unsigned int bg) {
    draw_rect(x, y, w, h, bg);
    draw_box_outline(x, y, w, h, COL_BORDER);
}

void draw_text_line(int x, int y, const char* text, unsigned int color) {
    pspDebugScreenSetXY(x / 8, y / 8);
    pspDebugScreenSetTextColor(color);
    pspDebugScreenPuts(text);
}

void draw_tf_button(int x, int y, int w, int h, const char* label, int selected, unsigned int base_col) {
    draw_rect(x, y, w, h, selected ? COL_ORANGE : base_col);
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
        if (cls == 1) { draw_3d_box(0, 1.72f, 0.04f, 0.32f, 0.08f, 0.36f, dark, dark); draw_3d_box(0.18f, 1.58f, 0.05f, 0.05f, 0.16f, 0.16f, 0xFF3399FF, 0xFF2266CC); }
        else if (cls == 2) draw_3d_box(0, 1.70f, 0, 0.36f, 0.18f, 0.36f, 0xFF425548, 0xFF2F3E34);
        else if (cls == 3) { draw_3d_box(-0.07f, 1.58f, 0.15f, 0.09f, 0.08f, 0.04f, 0xFF88AAEE, 0xFF4466AA); draw_3d_box(0.07f, 1.58f, 0.15f, 0.09f, 0.08f, 0.04f, 0xFF88AAEE, 0xFF4466AA); }
        else if (cls == 4) draw_3d_box(0, 1.70f, 0, 0.32f, 0.16f, 0.32f, 0xFF2A2A2E, 0xFF18181C);
        else if (cls == 6) draw_3d_box(0, 1.72f, 0, 0.35f, 0.14f, 0.36f, 0xFF22BBEE, 0xFF1188CC);
        else if (cls == 7) { draw_3d_box(-0.07f, 1.58f, 0.16f, 0.09f, 0.06f, 0.03f, white, met); draw_3d_box(0.07f, 1.58f, 0.16f, 0.09f, 0.06f, 0.03f, white, met); }
        else if (cls == 8) draw_3d_box(0, 1.72f, 0.02f, 0.42f, 0.06f, 0.42f, 0xFF445566, 0xFF334455);
        else if (cls == 9) draw_3d_box(0, 1.56f, 0.01f, 0.31f, 0.33f, 0.31f, suit_d, suit_d);

        sceGumPushMatrix(); ScePspFVector3 a1 = { -(bw*0.5f+0.11f), 1.32f, 0 }; sceGumTranslate(&a1); sceGumRotateX(-sw * 0.7f);
        draw_3d_box(0, -0.24f, 0, 0.16f, 0.48f, 0.16f, suit, suit_d); draw_3d_box(0, -0.50f, 0, 0.15f, 0.13f, 0.15f, (cls==3||cls==6||cls==9)?dark:skin, skin); sceGumPopMatrix();
        sceGumPushMatrix(); ScePspFVector3 a2 = { (bw*0.5f+0.11f), 1.32f, 0.08f }; sceGumTranslate(&a2); sceGumRotateX(-0.9f);
        draw_3d_box(0, -0.22f, 0, 0.16f, 0.46f, 0.16f, suit, suit_d); draw_3d_box(0, -0.46f, 0, 0.15f, 0.13f, 0.15f, (cls==3||cls==6||cls==9)?dark:skin, skin); sceGumPopMatrix();
    }

    sceGumPushMatrix();
    if (third_person) { ScePspFVector3 wp = { bw * 0.5f + 0.12f, 1.08f, 0.42f }; sceGumTranslate(&wp); }
    if (cls == 1) { draw_3d_box(0, 0.0f, 0.10f, 0.10f, 0.14f, 0.65f, met, dark); draw_3d_box(0, 0.05f, 0.35f, 0.07f, 0.07f, 0.50f, dark, dark); }
    else if (cls == 2) { draw_3d_box(0, 0.10f, 0.15f, 0.18f, 0.18f, 1.05f, 0xFF3E5240, 0xFF28382A); draw_3d_box(0, 0.10f, 0.72f, 0.21f, 0.21f, 0.14f, dark, dark); }
    else if (cls == 3) { draw_3d_box(0, 0.0f, 0.15f, 0.14f, 0.16f, 0.85f, met, dark); draw_3d_box(0, 0.02f, 0.62f, 0.07f, 0.07f, 0.32f, 0xFF2288EE, 0xFF1155AA); }
    else if (cls == 4) { draw_3d_box(0, 0.0f, 0.10f, 0.16f, 0.18f, 0.58f, dark, met); draw_3d_box(0, 0.02f, 0.25f, 0.22f, 0.22f, 0.26f, met, dark); }
    else if (cls == 5) { draw_3d_box(0, 0.0f, 0.20f, 0.24f, 0.24f, 0.85f, dark, met); draw_3d_box(0, 0.0f, 0.72f, 0.16f, 0.16f, 0.55f, met, dark); }
    else if (cls == 6) { draw_3d_box(0, 0.0f, 0.10f, 0.10f, 0.14f, 0.65f, met, dark); draw_3d_box(0, 0.05f, 0.35f, 0.07f, 0.07f, 0.50f, dark, dark); }
    else if (cls == 7) { draw_3d_box(0, 0.0f, 0.10f, 0.18f, 0.18f, 0.68f, white, met); draw_3d_box(0, 0.02f, 0.52f, 0.12f, 0.12f, 0.24f, suit, suit_d); }
    else if (cls == 8) { draw_3d_box(0, 0.0f, 0.25f, 0.09f, 0.13f, 1.15f, 0xFF3A5272, 0xFF263850); draw_3d_box(0, 0.11f, 0.20f, 0.07f, 0.07f, 0.44f, dark, dark); }
else if (cls == 9) { draw_3d_box(0, 0.0f, 0.12f, 0.05f, 0.07f, 0.24f, dark, met); draw_3d_box(0, 0.01f, 0.34f, 0.02f, 0.04f, 0.24f, white, met); }
sceGumPopMatrix();
}
void draw_viewmodel(int cls, int team, float bob, float recoil, int pda_open, int cloak) {
unsigned int glove = (team == 1) ? 0xFF995522 : 0xFF222299;
if (cls == 3 || cls == 6 || cls == 9) glove = 0xFF25282E;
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
        MapBox* b = &map_boxes[i];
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

    SceUID bgm_id = sceKernelCreateThread("bgm_thread", bgm_stream_thread, 0x18, 0x2000, 0, 0);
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

    const char* class_names = { "", "1. SCOUT", "2. SOLDIER", "3. PYRO", "4. DEMOMAN", "5. HEAVY", "6. ENGINEER", "7. MEDIC", "8. SNIPER", "9. SPY" };
    const char* class_short = { "", "Scout", "Soldier", "Pyro", "Demoman", "Heavy", "Engineer", "Medic", "Sniper", "Spy" };
    const char* class_tips  = {
        "",
        "Double jump & fast speed to grab Intel!",
        "Fire rockets at enemy feet for splash.",
        "Hold R to burn enemies at close range.",
        "Launch explosives around corners.",
        "Spin up Minigun (300 HP) to hold points.",
        "Press L for Blueprint, R to build Sentry.",
        "Hold R on ally to heal & build 9s Uber.",
        "High-damage long-range precision rifle.",
        "Press L to Cloak, stab backs for 1-hit!"
    };
    const int class_hp   = { 125, 125, 200, 175, 175, 300, 125, 150, 125, 125 };
    const int class_clip = { 6, 6, 4, 200, 4, 200, 6, 100, 25, 1 };
    const int class_res  = { 32, 32, 20, 0, 16, 0, 32, 0, 0, 0 };
    const float class_spd = { 0.14f, 0.185f, 0.115f, 0.14f, 0.13f, 0.105f, 0.14f, 0.15f, 0.14f, 0.15f };
    int class_play_sec = { 0, 675, 811, 522, 437, 484, 621, 525, 420, 910 };

    SceCtrlData pad;
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    // state: 0=MainMenu, 1=LoadingStats, 2=TeamDoors, 3=ClassBoard, 4=Playing
    int state = 0, menu_drawer = 0, menu_sel = 0, quit_confirm = 0;
    int load_timer = 0, door_sel = 0, char_sel = 5;
    int team = 1, player_class = 5;
    int hp = 200, max_hp = 200, clip = 4, reserve = 20;
    int fire_cd = 0, reload_timer = 0, hit_marker = 0, msg_timer = 0, respawn_timer = 0;
    int blu_caps = 0, red_caps = 0, player_has_intel = 0;
    int p_kills = 0, p_deaths = 0, p_score = 0;

    int metal = 200, pda_open = 0, sentry_active = 0, sentry_cd = 0;
    float sentry_x = 0, sentry_y = 0, sentry_z = 0, sentry_yaw = 0;
    int uber_charge = 0, uber_timer = 0, healing_target = -1;
    int cloak_active = 0, cloak_energy = 100, backstab_ready = 0;
    char hud_msg = "";

    float px = -10.5f, py = 0.0f, pz = -28.0f, vy = 0.0f, yaw = -1.5708f, pitch = 0.0f;
    float walk_bob = 0.0f, recoil = 0.0f, intel_rot = 0.0f;
    int on_ground = 1, paused = 0, pause_sel = 0, frame_tick = 0;
    unsigned int prev_buttons = 0;

    const char* bot_names = { "Lemon", "Desnata", "Swamp", "Anomeor_", "Zhishkek", "Trdelko", "ALOPEX" };
    const int bot_classes = { 2, 7, 5, 3, 2, 1, 8 };

    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);
        unsigned int pressed = pad.Buttons & ~prev_buttons;
        prev_buttons = pad.Buttons;
        frame_tick++;

        bgm_play = (state == 2 || state == 3) ? 1 : 0;

        if (state == 0) {
            if (quit_confirm) {
                if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) menu_sel = 1 - menu_sel;
                if (pressed & PSP_CTRL_CROSS) {
                    if (menu_sel == 0) { bgm_quit = 1; sceKernelExitGame(); }
                    else quit_confirm = 0;
                }
                if (pressed & PSP_CTRL_CIRCLE) quit_confirm = 0;
            } else if (menu_drawer == 0) {
                if (pressed & PSP_CTRL_CROSS) { menu_drawer = 1; menu_sel = 0; }
                if (pressed & PSP_CTRL_CIRCLE) { quit_confirm = 1; menu_sel = 1; }
            } else if (menu_drawer == 1) {
                if (pressed & PSP_CTRL_DOWN) menu_sel = (menu_sel + 1) % 4;
                if (pressed & PSP_CTRL_UP)   menu_sel = (menu_sel + 3) % 4;
                if (pressed & PSP_CTRL_CIRCLE) menu_drawer = 0;
                if (pressed & PSP_CTRL_CROSS) { menu_drawer = 2; menu_sel = current_map; }
            } else if (menu_drawer == 2) {
                if (pressed & PSP_CTRL_DOWN) menu_sel = (menu_sel + 1) % 3;
                if (pressed & PSP_CTRL_UP)   menu_sel = (menu_sel + 2) % 3;
                if (pressed & PSP_CTRL_CIRCLE) { menu_drawer = 1; menu_sel = 0; }
                if (pressed & PSP_CTRL_CROSS) {
                    current_map = menu_sel;
                    build_selected_map(current_map);
                    load_timer = 150;
                    state = 1;
                }
            }
        } else if (state == 1) {
            if (load_timer > 0) load_timer--;
            if (load_timer == 0 || (pressed & PSP_CTRL_CROSS)) {
                state = 2;
                door_sel = 0;
            }
        } else if (state == 2) {
            if (pressed & PSP_CTRL_LEFT)  door_sel = (door_sel + 2) % 3;
            if (pressed & PSP_CTRL_RIGHT) door_sel = (door_sel + 1) % 3;
            if (pressed & PSP_CTRL_CIRCLE) { state = 0; menu_drawer = 0; }
            if (pressed & PSP_CTRL_CROSS) {
                team = (door_sel == 0) ? ((rand() % 2) + 1) : door_sel;
                char_sel = 2;
                state = 3;
            }
        } else if (state == 3) {
            if (pressed & PSP_CTRL_LEFT)  { char_sel--; if (char_sel < 1) char_sel = 9; }
            if (pressed & PSP_CTRL_RIGHT) { char_sel++; if (char_sel > 9) char_sel = 1; }
            if (pressed & PSP_CTRL_CIRCLE) state = 2;
            if (pressed & PSP_CTRL_CROSS) {
                player_class = char_sel;
                max_hp = class_hp[player_class]; hp = max_hp;
                clip = class_clip[player_class]; reserve = class_res[player_class];
                metal = 200; pda_open = 0; sentry_active = 0;
                uber_charge = 0; uber_timer = 0; cloak_active = 0; cloak_energy = 100;
                blu_caps = 0; red_caps = 0; player_has_intel = 0;
                p_kills = 0; p_deaths = 0; p_score = 0;
                px = (team == 1) ? spawn_blu_x : spawn_red_x;
                pz = (team == 1) ? spawn_blu_z : spawn_red_z;
                yaw = (team == 1) ? spawn_blu_yaw : spawn_red_yaw;
                py = 0.0f; vy = 0.0f; pitch = 0.0f; paused = 0;

                int ally_t = team, enemy_t = (team == 1) ? 2 : 1;
                for (int b = 0; b < 7; b++) {
                    int bt = (b < 3) ? ally_t : enemy_t;
                    int bc = bot_classes[b];
                    float sx = (bt == 1) ? spawn_blu_x : spawn_red_x;
                    float sz = (bt == 1) ? spawn_blu_z : spawn_red_z;
                    float off = ((b % 4) - 1.5f) * 1.1f;
                    bots[b] = (Bot){ 1, bt, bc, class_hp[bc], class_hp[bc], 0, (b * 15), 0, 0, 0, 0, 0,
                        sx, 0.0f, sz + off, (bt == 1) ? spawn_blu_yaw : spawn_red_yaw, 0.0f, "" };
                    strcpy(bots[b].name, bot_names[b]);
                }
                state = 4;
            }
        } else if (state == 4) {
            if (pressed & PSP_CTRL_START) { paused = !paused; pause_sel = 0; }
            if (paused) {
                if (pressed & PSP_CTRL_DOWN) pause_sel = (pause_sel + 1) % 3;
                if (pressed & PSP_CTRL_UP)   pause_sel = (pause_sel + 2) % 3;
                if (pressed & PSP_CTRL_CROSS) {
                    if (pause_sel == 0) paused = 0;
                    else if (pause_sel == 1) { paused = 0; state = 3; }
                    else { paused = 0; state = 0; menu_drawer = 0; }
                }
            } else {
                if (frame_tick % 60 == 0) class_play_sec[player_class]++;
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
} else if (cloak_energy < 100 && (frame_tick % 3 == 0)) cloak_energy++;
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
if (py < -3.5f) { hp = 0; p_deaths++; respawn_timer = 90; strcpy(hud_msg, "FELL OUT OF WORLD"); msg_timer = 90; }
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
if ((pressed & PSP_CTRL_DOWN) && reload_timer == 0 && reserve > 0 && clip < class_clip[player_class]) reload_timer = 45;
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
if (player_class == 9) {
for (int b = 3; b < 7; b++) if (!bots[b].dead_timer) {
float edx = bots[b].x - px, edz = bots[b].z - pz;
float edist = dist_2d(edx, edz);
if (edist < 2.3f) {
float efx = sinf(bots[b].yaw), efz = cosf(bots[b].yaw);
if ((edx / (edist + 0.001f)) * efx + (edz / (edist + 0.001f)) * efz > 0.30f) backstab_ready = 1;
}
}
}
if (player_class == 7 && (pad.Buttons & PSP_CTRL_RTRIGGER)) {
float best_d = 8.5f;
for (int b = 0; b < 3; b++) if (!bots[b].dead_timer) {
float ad = dist_2d(bots[b].x - px, bots[b].z - pz);
if (ad < best_d) { best_d = ad; healing_target = b; }
}
if (healing_target >= 0) {
Bot* ally = &bots[healing_target];
if (ally->hp < ally->max_hp && (frame_tick % 6 == 0)) ally->hp += 2;
if (uber_timer == 0 && uber_charge < 100 && (frame_tick % 5 == 0)) uber_charge++;
}
}
int trigger = (player_class == 3 || player_class == 5) ? (pad.Buttons & PSP_CTRL_RTRIGGER) : (pressed & PSP_CTRL_RTRIGGER);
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
fire_cd = (player_class == 3) ? 3 : ((player_class == 5) ? 5 : ((player_class == 1 || player_class == 6) ? 24 : 32));
if (player_class == 2 || player_class == 4) {
for (int r = 0; r < 12; r++) if (!rockets[r].active) {
rockets[r] = (Rocket){ px + fx * 0.6f, py + 1.35f, pz + fz * 0.6f, fx * 0.48f, sinf(pitch) * 0.48f, fz * 0.48f, 1, team };
break;
}
} else {
float max_r = (player_class == 9) ? 2.3f : ((player_class == 3) ? 7.5f : 42.0f);
for (int b = 3; b < 7; b++) if (!bots[b].dead_timer) {
float bdx = bots[b].x - px, bdz = bots[b].z - pz;
float dist = dist_2d(bdx, bdz);
if (dist < max_r && dist > 0.1f) {
float dot = (bdx / dist) * fx + (bdz / dist) * fz;
if (dot > ((player_class == 9) ? 0.68f : 0.94f)) {
int dmg = (player_class == 9) ? (backstab_ready ? 999 : 40) : ((player_class == 8) ? 75 : ((player_class == 3 || player_class == 5) ? 12 : 36));
bots[b].hp -= dmg; hit_marker = 12;
if (bots[b].hp <= 0) {
bots[b].dead_timer = 150; bots[b].has_intel = 0; bots[b].deaths++;
p_kills++; p_score += 2;
if (backstab_ready) { strcpy(hud_msg, "BACKSTAB! INSTANT KILL!"); msg_timer = 80; }
}
break;
}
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
if (lockers[i].team == team && fabsf(px - lockers[i].x) < 1.6f && fabsf(pz - lockers[i].z) < 1.6f) {
hp = max_hp; clip = class_clip[player_class]; reserve = class_res[player_class]; metal = 200;
}
}
float e_ix = (team == 1) ? intel_red_x : intel_blu_x;
float e_iz = (team == 1) ? intel_red_z : intel_blu_z;
float h_ix = (team == 1) ? intel_blu_x : intel_red_x;
float h_iz = (team == 1) ? intel_blu_z : intel_red_z;
int team_has_intel = player_has_intel || bots.has_intel || bots.has_intel || bots.has_intel;
if (!team_has_intel && fabsf(px - e_ix) < 1.3f && fabsf(pz - e_iz) < 1.3f) {
player_has_intel = 1; strcpy(hud_msg, "YOU TOOK THE ENEMY INTEL!"); msg_timer = 90;
}
if (player_has_intel && fabsf(px - h_ix) < 1.5f && fabsf(pz - h_iz) < 1.5f) {
player_has_intel = 0; p_score += 10;
if (team == 1) blu_caps++; else red_caps++;
strcpy(hud_msg, "INTELLIGENCE CAPTURED!"); msg_timer = 110;
}
}
if (sentry_active) {
if (sentry_cd > 0) sentry_cd--;
for (int b = 3; b < 7; b++) if (!bots[b].dead_timer) {
float sdx = bots[b].x - sentry_x, sdz = bots[b].z - sentry_z;
if (dist_2d(sdx, sdz) < 22.0f) {
sentry_yaw = atan2f(sdx, sdz);
if (sentry_cd == 0) {
sentry_cd = 10; bots[b].hp -= 12;
if (bots[b].hp <= 0) { bots[b].dead_timer = 150; bots[b].has_intel = 0; bots[b].deaths++; p_kills++; p_score += 2; }
}
break;
}
}
}
for (int b = 0; b < 7; b++) {
Bot* bot = &bots[b];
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
tx = ((b % 3) - 1) * 2.5f; tz = 0.0f;
if (fabsf(bot->x - tx) < 2.5f && fabsf(bot->z) < 2.5f) bot->wp = 2;
} else {
if (bot->has_intel) {
tx = (bot->team == 1) ? intel_blu_x : intel_red_x;
tz = (bot->team == 1) ? intel_blu_z : intel_red_z;
if (fabsf(bot->x - tx) < 1.6f && fabsf(bot->z - tz) < 1.6f) {
bot->has_intel = 0; bot->score += 10;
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
float step = 0.088f;
float nx = bot->x + (bdx / bdist) * step;
float nz = bot->z + (bdz / bdist) * step;
if (!check_collision(nx, bot->y, bot->z, 0.42f, 1.75f, bot->team, NULL)) bot->x = nx;
else bot->z += (bot->z < 0 ? 0.08f : -0.08f);
if (!check_collision(bot->x, bot->y, nz, 0.42f, 1.75f, bot->team, NULL)) bot->z = nz;
}
float bg_y = 0.0f;
check_collision(bot->x, bot->y, bot->z, 0.42f, 1.75f, bot->team, &bg_y);
bot->y = bg_y;
if (bot->fire_cd == 0) {
if (bot->team != team && respawn_timer == 0 && !cloak_active && uber_timer == 0) {
if (dist_2d(px - bot->x, pz - bot->z) < 13.0f) {
bot->fire_cd = 75; hp -= 12;
if (hp <= 0) { hp = 0; p_deaths++; bot->kills++; bot->score += 2; respawn_timer = 120; player_has_intel = 0; strcpy(hud_msg, "YOU WERE KILLED!"); msg_timer = 100; }
}
}
if (bot->fire_cd == 0) {
int s_idx = (bot->team == team) ? 3 : 0;
int e_idx = (bot->team == team) ? 7 : 3;
for (int o = s_idx; o < e_idx; o++) if (!bots[o].dead_timer && dist_2d(bots[o].x - bot->x, bots[o].z - bot->z) < 12.0f) {
bot->fire_cd = 75; bots[o].hp -= 15;
if (bots[o].hp <= 0) { bots[o].dead_timer = 150; bots[o].has_intel = 0; bots[o].deaths++; bot->kills++; bot->score += 2; }
break;
}
}
}
}
for (int r = 0; r < 12; r++) {
if (!rockets[r].active) continue;
rockets[r].x += rockets[r].vx; rockets[r].y += rockets[r].vy; rockets[r].z += rockets[r].vz;
int hit = check_collision(rockets[r].x, rockets[r].y, rockets[r].z, 0.15f, 0.15f, rockets[r].team, NULL);
for (int b = 3; b < 7; b++) if (!bots[b].dead_timer && fabsf(rockets[r].x - bots[b].x) < 0.8f && fabsf(rockets[r].z - bots[b].z) < 0.8f && fabsf(rockets[r].y - (bots[b].y + 1.0f)) < 1.1f) hit = 1;
if (hit || fabsf(rockets[r].x) > 35.0f || fabsf(rockets[r].z) > 55.0f) {
rockets[r].active = 0;
for (int e = 0; e < 10; e++) if (explosions[e].timer == 0) {
explosions[e] = (Explosion){ rockets[r].x, rockets[r].y, rockets[r].z, 12 }; break;
}
for (int b = 3; b < 7; b++) if (!bots[b].dead_timer && dist_2d(bots[b].x - rockets[r].x, bots[b].z - rockets[r].z) < 3.0f) {
bots[b].hp -= 65; hit_marker = 12;
if (bots[b].hp <= 0) { bots[b].dead_timer = 150; bots[b].has_intel = 0; bots[b].deaths++; p_kills++; p_score += 2; }
}
}
}
for (int e = 0; e < 10; e++) if (explosions[e].timer > 0) explosions[e].timer--;
}
}
sceGuStart(GU_DIRECT, dList);
vbuf_offset = 0;
if (state == 4) {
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
int blu_taken = (team == 2 && player_has_intel);
int red_taken = (team == 1 && player_has_intel);
for (int b = 0; b < 7; b++) {
if (bots[b].team == 2 && bots[b].has_intel) blu_taken = 1;
if (bots[b].team == 1 && bots[b].has_intel) red_taken = 1;
}
if (!blu_taken) draw_briefcase(intel_blu_x, intel_blu_y, intel_blu_z, 1, intel_rot);
if (!red_taken) draw_briefcase(intel_red_x, intel_red_y, intel_red_z, 2, intel_rot);
if (sentry_active) draw_sentry(sentry_x, sentry_y, sentry_z, team, sentry_yaw, sentry_cd > 6, 0);
if (player_class == 6 && pda_open) {
float gx = px - sinf(yaw) * 1.8f, gz = pz - cosf(yaw) * 1.8f;
draw_sentry(gx, py, gz, team, yaw + 3.14159f, 0, 1);
}
if (healing_target >= 0 && !bots[healing_target].dead_timer) {
unsigned int bc = (team == 1) ? 0xCCFFAA33 : 0xCC3344FF;
for (int s = 1; s <= 6; s++) {
float t = s / 7.0f;
draw_3d_box(px + (bots[healing_target].x - px)*t, py + 1.25f + (bots[healing_target].y - py)*t, pz + (bots[healing_target].z - pz)*t, 0.14f, 0.14f, 0.14f, bc, bc);
}
}
for (int b = 0; b < 7; b++) if (!bots[b].dead_timer) {
sceGumPushMatrix();
ScePspFVector3 bp = { bots[b].x, bots[b].y, bots[b].z };
sceGumTranslate(&bp);
sceGumRotateY(bots[b].yaw);
int b_uber = (b == healing_target && uber_timer > 0) ? 1 : 0;
draw_character_model(bots[b].cls, bots[b].team, b_uber, bots[b].walk, 1);
if (bots[b].has_intel) draw_briefcase(0.0f, 1.15f, -0.28f, (bots[b].team == 1) ? 2 : 1, 0.0f);
sceGumPopMatrix();
}
for (int r = 0; r < 12; r++) if (rockets[r].active) draw_3d_box(rockets[r].x, rockets[r].y, rockets[r].z, 0.22f, 0.22f, 0.35f, 0xFF33AAFF, 0xFF2266DD);
for (int e = 0; e < 10; e++) if (explosions[e].timer > 0) {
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
// Original TF2 HUD bottom-left cross + team badge
draw_panel(8, 224, 118, 40, (team == 1) ? 0xDD6A4224 : 0xDD24246A);
draw_rect(18, 232, 10, 24, (hp < 50) ? 0xFF2222EE : 0xFFEEEEEE);
draw_rect(11, 239, 24, 10, (hp < 50) ? 0xFF2222EE : 0xFFEEEEEE);
// Bottom-center CTF Intel status
draw_panel(182, 244, 116, 20, COL_PANEL2);
draw_rect(188, 248, 28, 12, COL_BLU);
draw_rect(264, 248, 28, 12, COL_RED);
// Bottom-right Ammo / Metal / Uber
draw_panel(340, 224, 132, 40, (team == 1) ? 0xDD6A4224 : 0xDD24246A);
// Scoreboard overlay on SELECT (Photo 2)
if (pad.Buttons & PSP_CTRL_SELECT) {
draw_panel(24, 18, 432, 232, 0xF01C1917);
draw_rect(32, 24, 204, 22, COL_BLU);
draw_rect(244, 24, 204, 22, COL_RED);
for (int r = 0; r < 4; r++) {
draw_rect(32, 56 + r * 24, 204, 20, (r % 2 == 0) ? 0x44FFFFFF : 0x22FFFFFF);
draw_rect(244, 56 + r * 24, 204, 20, (r % 2 == 0) ? 0x44FFFFFF : 0x22FFFFFF);
}
draw_panel(32, 178, 416, 64, COL_PANEL2);
} else if (paused) {
draw_panel(160, 75, 160, 120, COL_PANEL);
draw_tf_button(175, 102, 130, 22, "RESUME", pause_sel == 0, COL_DARK);
draw_tf_button(175, 130, 130, 22, "CHANGE CLASS", pause_sel == 1, COL_DARK);
draw_tf_button(175, 158, 130, 22, "MAIN MENU", pause_sel == 2, COL_DARK);
}
} else if (state == 0) {
// Original TF2 Main Menu (Photos 1, 6, 7, 8)
sceGuClearColor(0xFF28221E);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuDisable(GU_DEPTH_TEST);
// Warm 3D-like room backdrop
draw_rect(0, 0, 480, 175, 0xFF3E342C);
draw_rect(0, 175, 480, 97, 0xFF2B231D);
draw_rect(350, 35, 95, 140, 0xFF303088); // Pyro silhouette on right
draw_rect(372, 14, 50, 24, 0xFF2A2A77);
// Top-right green FIND A GAME button
draw_tf_button(336, 8, 134, 22, "FIND A GAME", menu_drawer == 0, COL_GREEN);
// Left Profile & News panels
draw_panel(14, 44, 210, 46, COL_PANEL);
draw_rect(22, 51, 32, 32, COL_BLU);
draw_rect(60, 76, 154, 6, COL_GREEN);
draw_panel(14, 96, 210, 74, COL_PANEL);
draw_panel(14, 176, 210, 66, COL_PANEL);
if (menu_drawer == 1) {
draw_panel(236, 36, 234, 212, COL_PANEL2);
const char* modes = { "CASUAL (4v4)", "COMPETITIVE", "MANN VS MACHINE", "SERVER BROWSER" };
for (int i = 0; i < 4; i++) draw_tf_button(248, 62 + i * 38, 210, 30, modes[i], menu_sel == i, COL_DARK);
} else if (menu_drawer == 2) {
draw_panel(236, 36, 234, 212, COL_PANEL2);
const char* maps = { "CTF_TURBINE", "CTF_2FORT", "CTF_DOUBLECROSS" };
for (int i = 0; i < 3; i++) draw_tf_button(248, 72 + i * 38, 210, 30, maps[i], menu_sel == i, COL_DARK);
draw_tf_button(248, 204, 210, 28, "START SEARCH", 1, COL_GREEN);
}
if (quit_confirm) {
draw_panel(115, 82, 250, 108, 0xF5252220);
draw_tf_button(135, 150, 95, 24, "YES", menu_sel == 0, COL_DARK);
draw_tf_button(250, 150, 95, 24, "NO",  menu_sel == 1, COL_DARK);
}
} else if (state == 1) {
// Original TF2 Loading Screen with Class Playtime Chart (Photo 5)
sceGuClearColor(0xFF221E1B);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuDisable(GU_DEPTH_TEST);
draw_panel(14, 12, 230, 62, COL_PANEL);
draw_panel(254, 12, 212, 62, 0xEE354532);
// Left panel: Class Playtime Bars
draw_panel(14, 82, 256, 178, COL_PANEL);
int max_s = 1;
for (int i = 1; i <= 9; i++) if (class_play_sec[i] > max_s) max_s = class_play_sec[i];
for (int i = 1; i <= 9; i++) {
int bw = (class_play_sec[i] * 145) / max_s;
if (bw < 8) bw = 8;
draw_rect(24, 104 + (i - 1) * 16, bw, 11, (i % 2 == 1) ? 0xFF4C8CE0 : 0xFF66A4F0);
}
// Right panel: Records & Loading progress bar
draw_panel(278, 82, 188, 178, COL_PANEL);
int prog = ((150 - load_timer) * 168) / 150;
draw_rect(288, 236, 168, 10, COL_DARK);
draw_rect(288, 236, prog, 10, COL_GREEN);
} else if (state == 2) {
// Original TF2 Three Team Doors (Random / BLU / RED)
sceGuClearColor(0xFF282420);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuDisable(GU_DEPTH_TEST);
draw_panel(22, 14, 436, 244, COL_PANEL2);
unsigned int door_cols = { 0xFF45423E, 0xFF9C5E2E, 0xFF32329C };
for (int d = 0; d < 3; d++) {
int dx = 46 + d * 134;
int sel = (door_sel == d);
draw_rect(dx, 50, 118, 178, door_cols[d]);
draw_rect(dx + 14, 66, 90, 56, 0x55181818); // Door window
draw_rect(dx + 96, 140, 10, 16, 0xFFBBBBBB); // Handle
draw_box_outline(dx - 2, 48, 122, 182, sel ? COL_ORANGE : COL_BORDER);
if (sel) draw_box_outline(dx - 3, 47, 124, 184, COL_WHITE);
}
} else if (state == 3) {
// Original TF2 Class Selection with Blackboard (Photo 4)
sceGuClearColor(0xFF282420);
sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
sceGuDisable(GU_DEPTH_TEST);
draw_panel(12, 8, 456, 256, COL_PANEL2);
for (int i = 1; i <= 9; i++) {
int bx = 20 + (i - 1) * 49;
draw_rect(bx, 28, 44, 24, (char_sel == i) ? COL_ORANGE : COL_DARK);
draw_box_outline(bx, 28, 44, 24, (char_sel == i) ? COL_WHITE : COL_BORDER);
}
// Green Blackboard on the right
draw_panel(210, 74, 244, 134, COL_BOARD);
draw_box_outline(210, 74, 244, 134, 0xFF7A6A58);
draw_tf_button(318, 224, 136, 26, "DEPLOY (X)", 1, COL_GREEN);
// Live 3D Character Preview on the left!
sceGuEnable(GU_DEPTH_TEST);
sceGuClear(GU_DEPTH_BUFFER_BIT);
sceGumMatrixMode(GU_PROJECTION); sceGumLoadIdentity();
sceGumPerspective(50.0f, 480.0f / 272.0f, 0.2f, 20.0f);
sceGumMatrixMode(GU_VIEW); sceGumLoadIdentity();
sceGumMatrixMode(GU_MODEL); sceGumLoadIdentity();
ScePspFVector3 cp = { -0.95f, -0.95f, -3.1f };
sceGumTranslate(&cp);
sceGumRotateY(intel_rot * 0.5f);
intel_rot += 0.03f;
draw_character_model(char_sel, team, 0, 0.0f, 1);
sceGuDisable(GU_DEPTH_TEST);
}
sceGuFinish();
sceGuSync(0, 0);
char buf;
if (state == 0) {
draw_text_line(18, 16, "TEAM FORTRESS 2", COL_CREAM);
draw_text_line(60, 52, "ALECSEY STOLEGNICK", COL_WHITE);
draw_text_line(60, 64, "LVL 47  |  4v4 READY", COL_GRAY);
draw_text_line(22, 104, "LATEST UPDATE", COL_CREAM);
draw_text_line(22, 122, "- Streaming WAV Audio (8KB RAM)", COL_GRAY);
draw_text_line(22, 136, "- Medic Uber, Spy Cloak, Sentry", COL_GRAY);
draw_text_line(22, 150, "- 4v4 Bots & Classic TF2 UI", COL_GRAY);
draw_text_line(22, 184, "FRIENDS (ONLINE: 7)", COL_CREAM);
draw_text_line(22, 202, "Lemon, Desnata, Anomeor_, ALOPEX", COL_GRAY);
if (menu_drawer == 1) draw_text_line(248, 44, "SELECT GAME MODE", COL_CREAM);
else if (menu_drawer == 2) draw_text_line(248, 44, "SELECT MAP", COL_CREAM);
if (quit_confirm) draw_text_line(156, 104, "QUIT TEAM FORTRESS 2?", COL_CREAM);
draw_text_line(14, 254, "X: Select   O: Quit/Back", COL_GRAY);
} else if (state == 1) {
const char* mnames = { "CTF_TURBINE", "CTF_2FORT", "CTF_DOUBLECROSS" };
draw_text_line(24, 24, "JOINING 4v4 MATCH...", COL_GRAY);
draw_text_line(24, 42, mnames[current_map], COL_CREAM);
draw_text_line(266, 24, "CAPTURE THE FLAG", COL_WHITE);
draw_text_line(266, 42, "FIRST TO 3 CAPTURES", COL_CREAM);
draw_text_line(24, 88, "CLASS PLAYTIME", COL_CREAM);
for (int i = 1; i <= 9; i++) {
int m = class_play_sec[i] / 60, s = class_play_sec[i] % 60;
sprintf(buf, "%02d:%02d  %s", m, s, class_short[i]);
draw_text_line(28, 106 + (i - 1) * 16, buf, COL_WHITE);
}
draw_text_line(288, 88, "CAREER RECORDS", COL_CREAM);
draw_text_line(288, 110, "Max Points:   13 (Spy)", COL_GRAY);
draw_text_line(288, 126, "Max Kills:    10 (Heavy)", COL_GRAY);
draw_text_line(288, 142, "Max Healing:  4906 (Medic)", COL_GRAY);
draw_text_line(288, 158, "Sentry Kills: 11 (Engie)", COL_GRAY);
draw_text_line(288, 174, "Backstabs:    5 (Spy)", COL_GRAY);
draw_text_line(288, 222, "LOADING MAP...", COL_CREAM);
} else if (state == 2) {
draw_text_line(175, 24, "CHOOSE A TEAM", COL_CREAM);
draw_text_line(72, 88, "RANDOM", COL_WHITE);
draw_text_line(212, 88, "BLU", COL_WHITE);
draw_text_line(346, 88, "RED", COL_WHITE);
draw_text_line(86, 130, "?", COL_CREAM);
draw_text_line(212, 130, "4v4", COL_CREAM);
draw_text_line(346, 130, "4v4", COL_CREAM);
draw_text_line(130, 240, "LEFT/RIGHT: Door   X: Enter", COL_GRAY);
} else if (state == 3) {
draw_text_line(36, 14, "OFFENSE", COL_GRAY);
draw_text_line(184, 14, "DEFENSE", COL_GRAY);
draw_text_line(332, 14, "SUPPORT", COL_GRAY);
for (int i = 1; i <= 9; i++) {
sprintf(buf, "%d", i);
draw_text_line(38 + (i - 1) * 49, 36, buf, COL_WHITE);
}
draw_text_line(222, 86, class_names[char_sel], COL_ORANGE);
sprintf(buf, "HP: %d", class_hp[char_sel]);
draw_text_line(222, 108, buf, COL_WHITE);
draw_text_line(222, 132, class_tips[char_sel], COL_CREAM);
draw_text_line(222, 166, "Analog: Move | [] O /\ X: Look", COL_GRAY);
draw_text_line(222, 182, "R: Fire/Heal | L: Ability", COL_GRAY);
} else if (state == 4) {
sprintf(buf, "%d", blu_caps); draw_text_line(198, 250, buf, COL_WHITE);
sprintf(buf, "%d", red_caps); draw_text_line(274, 250, buf, COL_WHITE);
draw_text_line(224, 250, "CTF", COL_CREAM);
sprintf(buf, "%d", hp);
draw_text_line(46, 232, buf, (hp < 50) ? 0xFF3333FF : COL_WHITE);
draw_text_line(46, 248, class_short[player_class], COL_CREAM);
if (player_class == 6) {
sprintf(buf, "%d/%d  MTL:%d", clip, reserve, metal);
draw_text_line(348, 232, buf, COL_WHITE);
draw_text_line(348, 248, sentry_active ? "SENTRY: READY" : "L: BLUEPRINT", COL_CREAM);
} else if (player_class == 7) {
sprintf(buf, "UBER: %d%%", uber_charge);
draw_text_line(348, 232, buf, (uber_charge >= 100 || uber_timer > 0) ? 0xFF44EEFF : COL_WHITE);
draw_text_line(348, 248, uber_timer > 0 ? "INVULNERABLE!" : (healing_target >= 0 ? "HEALING ALLY" : "R: HEAL ALLY"), COL_CREAM);
} else if (player_class == 9) {
sprintf(buf, "CLOAK: %d%%", cloak_energy);
draw_text_line(348, 232, buf, cloak_active ? 0xFF44EEFF : COL_WHITE);
draw_text_line(348, 248, backstab_ready ? "BACKSTAB!" : "L: CLOAK | R: STAB", backstab_ready ? 0xFF3333FF : COL_CREAM);
} else {
sprintf(buf, "%d / %d", clip, reserve);
draw_text_line(354, 232, buf, COL_WHITE);
draw_text_line(354, 248, reload_timer > 0 ? "RELOADING..." : "SELECT: SCORE", COL_GRAY);
}
if (pad.Buttons & PSP_CTRL_SELECT) {
draw_text_line(40, 31, "BLU TEAM (4)", COL_WHITE);
draw_text_line(252, 31, "RED TEAM (4)", COL_WHITE);
// Player row
int py_row = 62;
int px_col = (team == 1) ? 38 : 250;
sprintf(buf, "YOU (%s)   %d", class_short[player_class], p_score);
draw_text_line(px_col, py_row, buf, COL_ORANGE);
int b_row = 1, r_row = 0;
if (team == 2) { b_row = 0; r_row = 1; }
for (int b = 0; b < 7; b++) {
if (bots[b].team == 1) {
sprintf(buf, "%-10s %d", bots[b].name, bots[b].score);
draw_text_line(38, 62 + b_row * 24, buf, COL_WHITE);
b_row++;
} else {
sprintf(buf, "%-10s %d", bots[b].name, bots[b].score);
draw_text_line(250, 62 + r_row * 24, buf, COL_WHITE);
r_row++;
}
}
sprintf(buf, "Kills: %d   Deaths: %d   Captures: %d/%d", p_kills, p_deaths, blu_caps, red_caps);
draw_text_line(42, 190, buf, COL_CREAM);
draw_text_line(42, 210, "Server: TF2 PSP Local 4v4 Match", COL_GRAY);
} else {
if (backstab_ready && player_class == 9) draw_text_line(175, 152, "[ BACKSTAB READY ]", 0xFF3333FF);
if (msg_timer > 0) draw_text_line(140, 20, hud_msg, COL_ORANGE);
if (respawn_timer > 0) draw_text_line(165, 110, "RESPAWNING...", 0xFF3333FF);
if (paused) draw_text_line(208, 84, "PAUSED", COL_CREAM);
}
}
sceDisplayWaitVblankStart();
sceGuSwapBuffers();
}
return 0;
}
