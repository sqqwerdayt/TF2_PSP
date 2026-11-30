#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspctrl.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

PSP_MODULE_INFO("TF2_PSP", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-1024);

#define BUF_WIDTH  512
#define SCR_WIDTH  480
#define SCR_HEIGHT 272

#define COL_WHITE   0xFFFFFFFF
#define COL_GRAY    0xFFAAAAAA
#define COL_ORANGE  0xFF1D6BE8
#define COL_DARKBTN 0xFF3A3E44
#define COL_PANEL   0xEE1E2024
#define COL_BORDER  0xFF4A4E54

typedef struct {
    float u, v;
    short x, y, z;
} TexVertex;

typedef struct {
    unsigned int color;
    short x, y, z;
} ColorVertex;

typedef struct {
    unsigned int* data;
    int width;
    int height;
} Texture;

Texture* load_texture(const char* filename) {
    int w, h, channels;
    unsigned char* img = stbi_load(filename, &w, &h, &channels, 4);
    if (!img) return NULL;

    if (w > 512 || h > 512) {
        stbi_image_free(img);
        return NULL;
    }

    Texture* tex = (Texture*)malloc(sizeof(Texture));
    if (!tex) {
        stbi_image_free(img);
        return NULL;
    }

    tex->width = w;
    tex->height = h;
    tex->data = (unsigned int*)memalign(16, 512 * 256 * 4);
    if (!tex->data) {
        free(tex);
        stbi_image_free(img);
        return NULL;
    }

    memset(tex->data, 0, 512 * 256 * 4);
    for (int y = 0; y < h; y++) {
        memcpy(tex->data + y * 512, img + y * w * 4, w * 4);
    }
    stbi_image_free(img);

    sceKernelDcacheWritebackInvalidateAll();
    return tex;
}

void draw_fullscreen_texture(Texture* tex) {
    if (!tex) return;

    sceGuEnable(GU_TEXTURE_2D);
    sceGuDisable(GU_BLEND);
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexImage(0, 512, 256, 512, tex->data);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);

    TexVertex* v = (TexVertex*)sceGuGetMemory(2 * sizeof(TexVertex));
    v->u = 0.0f; v->v = 0.0f;
    v->x = 0;    v->y = 0;          v->z = 0;

    (v + 1)->u = (float)tex->width / 512.0f;
    (v + 1)->v = (float)tex->height / 256.0f;
    (v + 1)->x = SCR_WIDTH;
    (v + 1)->y = SCR_HEIGHT;
    (v + 1)->z = 0;

    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
}

void draw_rect(short x, short y, short w, short h, unsigned int color) {
    sceGuDisable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);

    ColorVertex* v = (ColorVertex*)sceGuGetMemory(2 * sizeof(ColorVertex));
    v->color = color;
    v->x = x;
    v->y = y;
    v->z = 0;

    (v + 1)->color = color;
    (v + 1)->x = x + w;
    (v + 1)->y = y + h;
    (v + 1)->z = 0;

    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
}

int main() {
    unsigned int* list = (unsigned int*)memalign(16, 16384 * sizeof(unsigned int));

    void* fbp0 = (void*)0;
    void* fbp1 = (void*)(BUF_WIDTH * SCR_HEIGHT * 4);
    void* zbp  = (void*)(BUF_WIDTH * SCR_HEIGHT * 8);

    sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, fbp0, BUF_WIDTH);
    sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, fbp1, BUF_WIDTH);
    sceGuDepthBuffer(zbp, BUF_WIDTH);
    sceGuOffset(2048 - (SCR_WIDTH / 2), 2048 - (SCR_HEIGHT / 2));
    sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
    sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuFinish();
    sceGuSync(0, 0);

    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);

    pspDebugScreenInitEx((void*)(0x44000000), PSP_DISPLAY_PIXEL_FORMAT_8888, 0);

    Texture* tex_loading = load_texture("loading.png");
    Texture* tex_menu    = load_texture("menu.png");

    int state = 0;
    int timer = 0;
    int top_btn = 0;
    int modal = 0;
    int exit_choice = 1;
    int frame = 0;

    SceCtrlData pad, old_pad;
    sceCtrlReadBufferPositive(&old_pad, 1);

    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);
        unsigned int pressed = pad.Buttons & ~old_pad.Buttons;
        old_pad = pad;

        unsigned int draw_offset = (frame == 0) ? 0 : (BUF_WIDTH * SCR_HEIGHT * 4);
        pspDebugScreenSetBase((unsigned int*)(0x44000000 + draw_offset));
        pspDebugScreenEnableBackColor(0);

        sceGuStart(GU_DIRECT, list);
        sceGuClearColor(0xFF000000);
        sceGuClear(GU_COLOR_BUFFER_BIT);

        if (state == 0) {
            draw_fullscreen_texture(tex_loading);
            sceGuFinish();
            sceGuSync(0, 0);

            pspDebugScreenSetTextColor(COL_WHITE);
            pspDebugScreenSetXY(28, 30);
            pspDebugScreenPrintf("Zagruzka...");

            timer++;
            if (timer > 180) {
                state = 1;
            }
        } 
        else if (state == 1) {
            draw_fullscreen_texture(tex_menu);

            draw_rect(0, 0, SCR_WIDTH, 28, COL_PANEL);
            draw_rect(0, 28, SCR_WIDTH, 2, COL_BORDER);

            unsigned int col_play = (top_btn == 0 && modal == 0) ? COL_ORANGE : COL_DARKBTN;
            unsigned int col_exit = (top_btn == 1 && modal == 0) ? COL_ORANGE : COL_DARKBTN;

            draw_rect(310, 4, 96, 20, col_play);
            draw_rect(412, 4, 62, 20, col_exit);

            if (modal == 1) {
                draw_rect(90, 56, 300, 160, COL_PANEL);
                draw_rect(90, 56, 300, 2, COL_ORANGE);
                draw_rect(104, 96, 272, 24, COL_ORANGE);
            }
            else if (modal == 2) {
                draw_rect(110, 84, 260, 104, COL_PANEL);
                draw_rect(110, 84, 260, 2, COL_ORANGE);

                unsigned int col_yes = (exit_choice == 0) ? COL_ORANGE : COL_DARKBTN;
                unsigned int col_no  = (exit_choice == 1) ? COL_ORANGE : COL_DARKBTN;

                draw_rect(136, 144, 90, 24, col_yes);
                draw_rect(254, 144, 90, 24, col_no);
            }

            sceGuFinish();
            sceGuSync(0, 0);

            pspDebugScreenSetTextColor(COL_WHITE);
            pspDebugScreenSetXY(2, 1);
            pspDebugScreenPrintf("TEAM FORTRESS 2");

            pspDebugScreenSetTextColor((top_btn == 0 && modal == 0) ? COL_WHITE : COL_GRAY);
            pspDebugScreenSetXY(46, 1);
            pspDebugScreenPrintf("IGRAT");

            pspDebugScreenSetTextColor((top_btn == 1 && modal == 0) ? COL_WHITE : COL_GRAY);
            pspDebugScreenSetXY(60, 1);
            pspDebugScreenPrintf("VYHOD");

            if (modal == 0) {
                if (pressed & PSP_CTRL_LEFT) {
                    top_btn = 0;
                }
                if (pressed & PSP_CTRL_RIGHT) {
                    top_btn = 1;
                }
                if (pressed & PSP_CTRL_CROSS) {
                    if (top_btn == 0) {
                        modal = 1;
                    } else {
                        exit_choice = 1;
                        modal = 2;
                    }
                }
            } 
            else if (modal == 1) {
                pspDebugScreenSetTextColor(COL_WHITE);
                pspDebugScreenSetXY(15, 8);
                pspDebugScreenPrintf("VYBOR KARTY (CTF)");

                pspDebugScreenSetTextColor(COL_WHITE);
                pspDebugScreenSetXY(16, 13);
                pspDebugScreenPrintf("> ctf_turbine  [24 igroka]");

                pspDebugScreenSetTextColor(COL_GRAY);
                pspDebugScreenSetXY(15, 24);
                pspDebugScreenPrintf("[X] VYBRAT     [O] ZAKRYT");

                if (pressed & PSP_CTRL_CIRCLE) {
                    modal = 0;
                }
            }
            else if (modal == 2) {
                pspDebugScreenSetTextColor(COL_WHITE);
                pspDebugScreenSetXY(18, 12);
                pspDebugScreenPrintf("VY TOCHNO HOTITE VYITI?");

                pspDebugScreenSetTextColor(exit_choice == 0 ? COL_WHITE : COL_GRAY);
                pspDebugScreenSetXY(24, 19);
                pspDebugScreenPrintf("DA");

                pspDebugScreenSetTextColor(exit_choice == 1 ? COL_WHITE : COL_GRAY);
                pspDebugScreenSetXY(41, 19);
                pspDebugScreenPrintf("NET");

                if (pressed & PSP_CTRL_LEFT) {
                    exit_choice = 0;
                }
                if (pressed & PSP_CTRL_RIGHT) {
                    exit_choice = 1;
                }
                if (pressed & PSP_CTRL_CIRCLE) {
                    modal = 0;
                }
                if (pressed & PSP_CTRL_CROSS) {
                    if (exit_choice == 0) {
                        break;
                    } else {
                        modal = 0;
                    }
                }
            }
        }

        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();
        frame = 1 - frame;
    }

    sceGuTerm();
    sceKernelExitGame();
    return 0;
}
