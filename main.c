#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspctrl.h>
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

typedef struct { float u, v; short x, y, z; } TexVertex;
typedef struct { unsigned int color; short x, y, z; } ColorVertex;
typedef struct { unsigned int color; float x, y, z; } Vertex3D;
typedef struct { unsigned int* data; int width; int height; } Texture;
typedef struct { float x, y, z, sx, sy, sz; unsigned int ct, cs; int is_gate; } MapBox;
typedef struct { float x, y, z; int timer; } PickupBox;
typedef struct { float x, y, z, vx, vy, vz; int active; } Rocket;
typedef struct { float x, y, z; int timer; } Explosion;
typedef struct { float x, y, z; int team; int cd; } Locker;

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
float intel_blu_x = 8.0f, intel_blu_y = 1.18f, intel_blu_z = -38.0f;
float intel_red_x = -8.0f, intel_red_y = 1.18f, intel_red_z = 38.0f;

void add_box(float x, float y, float z, float sx, float sy, float sz, unsigned int ct, unsigned int cs, int gate) {
    if (map_count >= 140 || !map_boxes) return;
    MapBox* b = map_boxes + map_count;
    b->x = x; b->y = y; b->z = z;
    b->sx = sx; b->sy = sy; b->sz = sz;
    b->ct = ct; b->cs = cs;
    b->is_gate = gate;
    map_count++;
}

void set_pickup_pair(int i, float ax, float ay, float az, float hx, float hy, float hz) {
    PickupBox* a = ammo_boxes + i;
    a->x = ax; a->y = ay; a->z = az; a->timer = 0;
    PickupBox* h = health_boxes + i;
    h->x = hx; h->y = hy; h->z = hz; h->timer = 0;
}

void set_locker(int i, float x, float y, float z, int team) {
    Locker* l = lockers + i;
    l->x = x; l->y = y; l->z = z; l->team = team; l->cd = 0;
}

void build_turbine_map() {
    map_count = 0;
    unsigned int flr = 0xFF686868, w_neu = 0xFF8A8E94, w_blu = 0xFF9A6848, w_red = 0xFF48489A;
    unsigned int ceil_c = 0xFF4A4D52, turb_t = 0xFF50555C, turb_s = 0xFF35383D, met = 0xFF7A828A;
    unsigned int gate_c = 0xCC22AAFF;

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
    add_box(-5.0f, 2.2f, -28.0f, 0.6f, 4.4f, 4.0f, gate_c, gate_c, 1);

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
    add_box(5.0f, 2.2f, 28.0f, 0.6f, 4.4f, 4.0f, gate_c, gate_c, 1);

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
    unsigned int gate_c = 0xCC22AAFF;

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

    for (int s = 0; s < 8; s++) {
        add_box(12.5f, 0.2f + s * 0.4f, -21.0f + s * 0.7f, 4.0f, 0.4f, 0.8f, wood_t, wood_s, 0);
    }

    add_box(-11.0f, 4.0f, -20.0f, 12, 8, 1, blu_w, blu_w, 0);
    add_box(-11.0f, 4.0f, -31.0f, 12, 8, 1, blu_w, blu_w, 0);
    add_box(-11.0f, 8.2f, -25.5f, 12, 0.6f, 12, wood_t, wood_s, 0);
    add_box(-5.5f, 4.0f, -22.0f, 1, 8, 4, blu_w, blu_w, 0);
    add_box(-5.5f, 6.2f, -25.5f, 1, 3.6f, 3, blu_w, blu_w, 0);
    add_box(-5.5f, 4.0f, -29.0f, 1, 8, 4, blu_w, blu_w, 0);
    add_box(-5.5f, 2.2f, -25.5f, 0.6f, 4.4f, 3.0f, gate_c, gate_c, 1);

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
int check_collision(float x, float y, float z, float h_player, int gates_open) {
    float r = 0.55f;
    for (int i = 0; i < map_count; i++) {
        MapBox* b = map_boxes + i;
        if (b->is_gate && gates_open) continue;
        float hx = b->sx / 2.0f;
        float hy = b->sy / 2.0f;
        float hz = b->sz / 2.0f;
        if (x + r > b->x - hx && x - r < b->x + hx &&
            z + r > b->z - hz && z - r < b->z + hz &&
            y > b->y - hy && y - h_player < b->y + hy - 0.05f) {
            return 1;
        }
    }
    return 0;
}

float get_floor_y(float x, float y, float z, float h_player) {
    float r = 0.45f, max_y = -10.0f;
    for (int i = 0; i < map_count; i++) {
        MapBox* b = map_boxes + i;
        if (b->is_gate) continue;
        float hx = b->sx / 2.0f;
        float hz = b->sz / 2.0f;
        float top = b->y + (b->sy / 2.0f);
        if (x + r > b->x - hx && x - r < b->x + hx &&
            z + r > b->z - hz && z - r < b->z + hz &&
            y - (h_player - 0.5f) >= top - 0.15f && top > max_y) {
            max_y = top;
        }
    }
    return max_y;
}

const char* get_class_name(int i) {
    if (i == 0) return "1. SCOUT (AVAILABLE)";
    if (i == 1) return "2. SOLDIER (AVAILABLE)";
    if (i == 2) return "3. PYRO (LOCKED)";
    if (i == 3) return "4. DEMOMAN (LOCKED)";
    if (i == 4) return "5. HEAVY (AVAILABLE)";
    if (i == 5) return "6. ENGINEER (LOCKED)";
    if (i == 6) return "7. MEDIC (LOCKED)";
    if (i == 7) return "8. SNIPER (LOCKED)";
    return "9. SPY (LOCKED)";
}

int main() {
    unsigned int* list = (unsigned int*)memalign(16, 131072 * sizeof(unsigned int));
    void* vbuf_raw = memalign(16, MAX_VBUF_VERTS * sizeof(Vertex3D));
    vbuf_base = (Vertex3D*)((unsigned int)vbuf_raw | 0x40000000);

    pspDebugScreenInit();
    sceDisplaySetMode(0, SCR_WIDTH, SCR_HEIGHT);
    sceDisplaySetFrameBuf((void*)0x44000000, BUF_WIDTH, PSP_DISPLAY_PIXEL_FORMAT_8888, 1);
    sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, (void*)0, BUF_WIDTH);
    sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, (void*)(BUF_WIDTH * SCR_HEIGHT * 4), BUF_WIDTH);
    sceGuDepthBuffer((void*)(BUF_WIDTH * SCR_HEIGHT * 8), BUF_WIDTH);
    sceGuOffset(2048 - (SCR_WIDTH / 2), 2048 - (SCR_HEIGHT / 2));
    sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
    sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDepthRange(65535, 0);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuFinish(); sceGuSync(0, 0);
    sceDisplayWaitVblankStart(); sceGuDisplay(GU_TRUE);

    Texture* tex_loading = load_texture("loading.png");
    Texture* tex_menu = load_texture("menu.png");

    int state = 0, timer = 0, top_btn = 0, modal = 0, mode_choice = 0, exit_choice = 1;
    int map_choice = 0;
    int door_choice = 0, player_team = 1, class_choice = 0, player_class = 0, jumps_left = 2;
    int hp = 125, max_hp = 125;
    int ammo_clip = 6, max_clip = 6, ammo_res = 32, max_res = 32;
    int fire_cd = 0, reload_cd = 0, flash_timer = 0, hurt_flash = 0;
    int setup_frames = 3600;
    int dead_timer = 0;
    int crouched = 0;
    int blu_intel_stolen = 0, red_intel_stolen = 0;
    int blu_score = 0, red_score = 0;
    int banner_timer = 0, banner_type = 0, win_team = 0, win_choice = 0;

    float px = 0.0f, py = 1.7f, pz = 0.0f;
    float vx = 0.0f, vy = 0.0f, vz = 0.0f;
    float yaw = 0.0f, pitch = 0.0f, bob = 0.0f, recoil = 0.0f;
    float pickup_spin = 0.0f, minigun_spin = 0.0f;
    void* fb = (void*)0;

    SceCtrlData pad, old_pad;
    sceCtrlSetSamplingCycle(0); sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    sceCtrlReadBufferPositive(&old_pad, 1);

    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);
        unsigned int pr = pad.Buttons & ~old_pad.Buttons;
        old_pad = pad;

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
                pspDebugScreenSetXY(22, 32);
                pspDebugScreenPrintf(current_map == 0 ? "Map: ctf_turbine" : "Map: ctf_2fort");
            }
            if (++timer > 150) { timer = 0; state = (state == 0) ? 1 : 3; }
        }
        else if (state == 1) {
            sceGuClearColor(0xFF000000); sceGuClear(GU_COLOR_BUFFER_BIT);
            draw_fullscreen_texture(tex_menu);
            draw_rect(0, 0, SCR_WIDTH, 28, COL_PANEL); draw_rect(0, 28, SCR_WIDTH, 2, COL_BORDER);
            draw_rect(318, 4, 86, 20, (top_btn == 0 && modal == 0) ? COL_ORANGE : COL_DARKBTN);
            draw_rect(410, 4, 64, 20, (top_btn == 2 && modal == 0) ? COL_ORANGE : COL_DARKBTN);
            draw_rect(374, 244, 98, 22, (top_btn == 1 && modal == 0) ? COL_ORANGE : COL_DARKBTN);

            if (modal == 1) {
                draw_rect(236, 32, 240, 236, COL_PANEL); draw_rect(236, 32, 240, 2, COL_ORANGE);
                draw_rect(244, 64, 224, 44, (mode_choice == 0) ? COL_ORANGE : COL_DARKBTN);
                draw_rect(244, 116, 224, 44, (mode_choice == 1) ? COL_ORANGE : COL_DARKBTN);
                draw_rect(244, 174, 224, 34, COL_DARKBTN);
            } else if (modal == 2) {
                draw_rect(110, 84, 260, 104, COL_PANEL); draw_rect(110, 84, 260, 2, COL_ORANGE);
                draw_rect(136, 144, 90, 24, (exit_choice == 0) ? COL_ORANGE : COL_DARKBTN);
                draw_rect(254, 144, 90, 24, (exit_choice == 1) ? COL_ORANGE : COL_DARKBTN);
            } else if (modal == 3) {
                draw_rect(80, 68, 320, 136, COL_PANEL); draw_rect(80, 68, 320, 2, COL_ORANGE);
                draw_rect(185, 166, 110, 24, COL_ORANGE);
            }

            sceGuFinish(); sceGuSync(0, 0);
            pspDebugScreenSetBase((u32*)(0x44000000 + (unsigned int)fb));
            pspDebugScreenEnableBackColor(0); pspDebugScreenSetTextColor(COL_WHITE);
            pspDebugScreenSetXY(2, 1); pspDebugScreenPrintf("TEAM FORTRESS 2");
            pspDebugScreenSetTextColor((top_btn == 0 && modal == 0) ? COL_WHITE : COL_GRAY);
            pspDebugScreenSetXY(48, 1); pspDebugScreenPrintf("PLAY");
            pspDebugScreenSetTextColor((top_btn == 2 && modal == 0) ? COL_WHITE : COL_GRAY);
            pspDebugScreenSetXY(60, 1); pspDebugScreenPrintf("QUIT");
            if (modal == 0) {
                pspDebugScreenSetTextColor(top_btn == 1 ? COL_WHITE : COL_GRAY);
                pspDebugScreenSetXY(55, 31); pspDebugScreenPrintf("OPTIONS");
            }

            if (modal == 0) {
                if (pr & PSP_CTRL_LEFT) top_btn = (top_btn == 2) ? 0 : 2;
                if (pr & PSP_CTRL_RIGHT) top_btn = (top_btn == 0) ? 2 : 0;
                if (pr & PSP_CTRL_DOWN) top_btn = 1;
                if (pr & PSP_CTRL_UP) top_btn = 0;
                if (pr & PSP_CTRL_CROSS) {
                    if (top_btn == 0) { mode_choice = 0; modal = 1; }
                    else if (top_btn == 1) { modal = 3; }
                    else { exit_choice = 1; modal = 2; }
                }
            } else if (modal == 1) {
                pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(35, 5); pspDebugScreenPrintf("SELECT MODE");
                pspDebugScreenSetXY(36, 9); pspDebugScreenPrintf("CASUAL GAME");
                pspDebugScreenSetTextColor(mode_choice == 0 ? COL_WHITE : COL_GRAY);
                pspDebugScreenSetXY(36, 11); pspDebugScreenPrintf("Mode: Capture The Flag");
                pspDebugScreenSetTextColor(COL_WHITE); pspDebugScreenSetXY(36, 15); pspDebugScreenPrintf("TRAINING");
                pspDebugScreenSetTextColor(mode_choice == 1 ? COL_WHITE : COL_GRAY);
                pspDebugScreenSetXY(36, 17); pspDebugScreenPrintf("Bot Match (CTF)");
                pspDebugScreenSetTextColor(COL_ORANGE);
                pspDebugScreenSetXY(36, 23);
                pspDebugScreenPrintf(map_choice == 0 ? "MAP: < ctf_turbine >" : "MAP: < ctf_2fort >");
                pspDebugScreenSetTextColor(COL_GRAY); pspDebugScreenSetXY(36, 31); pspDebugScreenPrintf("(X) START    (O) CLOSE");

                if (pr & PSP_CTRL_UP) mode_choice = 0;
                if (pr & PSP_CTRL_DOWN) mode_choice = 1;
                if (pr & PSP_CTRL_LEFT) map_choice = (map_choice + 1) % 2;
                if (pr & PSP_CTRL_RIGHT) map_choice = (map_choice + 1) % 2;
                if (pr & PSP_CTRL_CIRCLE) modal = 0;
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
                pspDebugScreenSetTextColor(COL_WHITE);
                pspDebugScreenSetXY(28, 10); pspDebugScreenPrintf("GAME OPTIONS");
                pspDebugScreenSetTextColor(COL_GRAY);
                pspDebugScreenSetXY(17, 14); pspDebugScreenPrintf("Resolution: PSP LCD 480x272");
