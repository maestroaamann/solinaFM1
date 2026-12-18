#include <stdint.h>
#define APP_NAME "SOLINA TEST"
#include "platform.c"

static volatile uint32_t g_phase = 0;
static volatile uint32_t g_inc   = 0;
static volatile uint8_t  g_on    = 0;

static void app_audio(int32_t *out, uint32_t frames) {
    if (!g_on) return;
    for (uint32_t n = 0; n < frames; n++) {
        g_phase += g_inc;
        /* Enkel trekant/saggtann rett ut i stereo */
        int32_t s = ((int32_t)(g_phase >> 18) - 8192);
        out[n * 2]     += s;
        out[n * 2 + 1] += s;
    }
}

static void app_main(void) {
    /* 440 Hz A4 som testtone så vi vet at app_main faktisk lever */
    g_inc = 42862994u;
    g_on  = 1;

    while (1) {
        uint8_t st, d1, d2;
        while (midi_get(&st, &d1, &d2)) {
            uint8_t cmd = st & 0xF0;
            if (cmd == 0x90 && d2 > 0) {
                g_on = 1;
            } else if (cmd == 0x80 || (cmd == 0x90 && d2 == 0)) {
                g_on = 0;
            }
        }
    }
}
