#include <pspkernel.h>
#include <pspdisplay.h>
#include 1
2
3
4
5
6
7
8
9
10
11
12
13
14
15
16
17
18
19
20
21
22
23
24
25
26
27
28
29
30
31
32
33
34
35
36
<pspdebug.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspctrl.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

PSP_MODULE_INFO("TF2_PSP", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define BUF_WIDTH  512
#define SCR_WIDTH  480
#define SCR_HEIGHT 272

static unsigned int attribute((aligned(16))) list[262144];

typedef struct {
    float u, v;
    short x, y, z;
} TexVertex;

typedef struct {
    unsigned int* data;
    int width;
    int height;
} Texture;

Texture* load_texture(const char* filename) {
    int w, h, channels;
    unsigned char* img = stbi_load(filename, &w, &h, &channels, 4);
    if (!img) return NULL;

    Texture* tex = (Texture*)malloc(sizeof(Texture));
    tex->width = w;
    tex->height = h;
    tex->data = (unsigned int*)memalign(16, w * h * 4);
    memcpy(tex->data, img, w * h * 4);
    stbi_image_free(img);

    sceKernelDcacheWritebackInvalidateAll();
    return tex;
}

void draw_fullscreen_texture(Texture* tex) {
    if (!tex) return;

    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexImage(0, tex->width, tex->height, tex->width, tex->data);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);

    TexVertex* vertices = (TexVertex*)sceGuGetMemory(2 * sizeof(TexVertex));
    vertices[0].u = 0.0f; vertices[0].v = 0.0f;
    vertices[0].x = 0;    vertices[0].y = 0;          vertices[0].z = 0;

    vertices[1].u = 1.0f; vertices[1].v = 1.0f;
    vertices[1].x = SCR_WIDTH; vertices[1].y = SCR_HEIGHT; vertices[1].z = 0;

    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, vertices);
}

int main() {
    pspDebugScreenInit();
    sceGuInit();

    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, (void*)0, BUF_WIDTH);
    sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, (void*)(BUF_WIDTH * SCR_HEIGHT * 4), BUF_WIDTH);
    sceGuDepthBuffer((void*)(BUF_WIDTH * SCR_HEIGHT * 8), BUF_WIDTH);
    sceGuOffset(2048 - (SCR_WIDTH / 2), 2048 - (SCR_HEIGHT / 2));
    sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
    sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuFinish();
    sceGuSync(0, 0);

    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);

    Texture* tex_loading = load_texture("loading.png");
    Texture* tex_menu    = load_texture("menu.png");

    int state = 0;
    int timer = 0;

    SceCtrlData pad;

    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);

        sceGuStart(GU_DIRECT, list);
        sceGuClearColor(0xFF000000);
        sceGuClear(GU_COLOR_BUFFER_BIT);

        if (state == 0) {
            draw_fullscreen_texture(tex_loading);
            sceGuFinish();
            sceGuSync(0, 0);

            pspDebugScreenSetOffset(0);
            pspDebugScreenSetXY(28, 30);
            pspDebugScreenSetTextColor(0xFFFFFFFF);
            pspDebugScreenPrintf("Zagruzka...");

            timer++;
            if (timer > 180) {
                state = 1;
            }
        } 
        else if (state == 1) {
            draw_fullscreen_texture(tex_menu);
            sceGuFinish();
            sceGuSync(0, 0);

            pspDebugScreenSetOffset(0);
            pspDebugScreenSetTextColor(0xFFFFFFFF);
            pspDebugScreenSetXY(4, 12);
            pspDebugScreenPrintf("TEAM FORTRESS 2 PSP");
            pspDebugScreenSetXY(4, 15);
            pspDebugScreenPrintf("> [X] IGRAT (Karta: ctf_turbine)");
            pspDebugScreenSetXY(4, 17);
            pspDebugScreenPrintf("  [O] VYHOD");

            if (pad.Buttons & PSP_CTRL_CIRCLE) {
                break;
            }
        }

        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();
    }

    sceGuTerm();
    sceKernelExitGame();
    return 0;
}
