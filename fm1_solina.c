#include <stdint.h>
#define APP_NAME "SOLINA BBD"
#include "platform.c"

#define MAX_VOICES  6
#define BBD_SIZE    512
#define BBD_MASK    (BBD_SIZE - 1)
#define KEY0        53u  /* FM-1 nederste tangent = F3 */

typedef struct {
volatile uint32_t inc;
volatile int32_t  gate;
int32_t  env;
int32_t  lp_state;
uint32_t phase;
uint32_t age;
uint8_t  note;
} StringVoice;

static StringVoice voices[MAX_VOICES];
static int16_t  bbd_l[BBD_SIZE];
static int16_t  bbd_r[BBD_SIZE];
static uint32_t bbd_w = 0;
static uint32_t lfo_ph[3] = { 0u, 0x55555555u, 0xAAAAAAAAu };
static uint32_t ages = 0;

static volatile int32_t reg_16   = 18000;
static volatile int32_t reg_8    = 24000;
static volatile int32_t reg_4    = 14000;
static volatile int32_t tone_cut = 7000;
static volatile int32_t bbd_mix  = 22000;
static volatile uint8_t bbd_on   = 1;

static int32_t k_bal  = 55; /* 0..100 /
static int32_t k_4ft  = 55; / 0..100 /
static int32_t k_tone = 60; / 0..100 /
static int32_t k_bbd  = 75; / 0..100 */

static int32_t clamp_pct(int32_t v) {
if (v < 0) return 0;
if (v > 100) return 100;
return v;
}

static void update_solina_params(void) {
reg_16   = 28000 - (k_bal * 180);
reg_8    = 12000 + (k_bal * 190);
reg_4    = k_4ft * 240;
tone_cut = 1500 + (k_tone * 140);
bbd_mix  = bbd_on ? (k_bbd * 280) : 0;
}

static const uint32_t INC_C9[12] = {
815363807u, 863847862u, 915214929u, 969636441u, 1027294024u, 1088380105u,
1153098554u, 1221665363u, 1294309365u, 1371273005u, 1452813141u, 1539201906u
};

static int32_t sine_q15(uint32_t ph) {
int32_t x = (int32_t)ph >> 16, ax = x < 0 ? -x : x;
int32_t y = (x * (32768 - ax)) >> 13;
int32_t ay = y < 0 ? -y : y;
y += ((((y * ay) >> 15) - y) * 7373) >> 15;
return y > 32767 ? 32767 : y < -32767 ? -32767 : y;
}

static void play_note(uint32_t note, uint32_t vel) {
uint32_t v, pick = 0, best = 0xFFFFFFFFu;
if (note > 127u || !vel) return;
for (v = 0; v < MAX_VOICES; v++) {
uint32_t score = (voices[v].note == note && voices[v].gate) ? 0u
: voices[v].gate ? (0x80000000u + voices[v].age)
: ((uint32_t)voices[v].env + 1u);
if (score < best) { best = score; pick = v; }
}
voices[pick].note = (uint8_t)note;
voices[pick].age  = ++ages;
voices[pick].inc  = INC_C9[note % 12u] >> (10u - note / 12u);
voices[pick].gate = (int32_t)(vel * 110u);
}

static void stop_note(uint32_t note) {
for (uint32_t v = 0; v < MAX_VOICES; v++)
if (voices[v].note == note) voices[v].gate = 0;
}

static void all_off(void) {
for (uint32_t v = 0; v < MAX_VOICES; v++)
voices[v].gate = 0;
}

/* MÅ defineres FØR #include "kit_midi.h"! */
#define MIDI_NOTE(on, note, vel) ((on) ? play_note(note, vel) : stop_note(note))
#define MIDI_PANIC() all_off()
#include "kit_midi.h"

static inline int32_t bbd_read(const int16_t *buf, uint32_t w, int32_t d_q8) {
uint32_t i0 = (w - (uint32_t)(d_q8 >> 8)) & BBD_MASK;
uint32_t i1 = (i0 - 1u) & BBD_MASK;
int32_t f = d_q8 & 0xFF;
return (int32_t)buf[i0] + ((((int32_t)buf[i1] - (int32_t)buf[i0]) * f) >> 8);
}

static void app_audio(int32_t *out, uint32_t n) {
int32_t r16 = reg_16, r8 = reg_8, r4 = reg_4, tc = tone_cut, bm = bbd_mix;
int32_t dry_m = 32767 - (bm >> 1);

for (uint32_t i = 0; i < n; i++) {
    int32_t acc = 0;

    for (uint32_t v = 0; v < MAX_VOICES; v++) {
        StringVoice *sv = &voices[v];
        int32_t env = sv->env, g = sv->gate;
        if (!env && !g) continue;

        if (env < g) { env += 12; if (env > g) env = g; }
        else if (env > g) { env -= 4; if (env < g) env = g; }
        sv->env = env;

        sv->phase += sv->inc;
        int32_t s8  = (int32_t)(sv->phase >> 17) - 16384;
        int32_t s16 = (int32_t)((sv->phase >> 1) >> 17) - 16384;
        int32_t s4  = (int32_t)((sv->phase << 1) >> 17) - 16384;

        int32_t raw = ((s8 * r8) >> 15) + ((s16 * r16) >> 15) + ((s4 * r4) >> 15);
        sv->lp_state += ((raw - sv->lp_state) * tc) >> 15;
        acc += (sv->lp_state * env) >> 15;
    }

    int32_t dry = acc >> 1;
    if (dry > 32767) dry = 32767;
    if (dry < -32767) dry = -32767;

    bbd_l[bbd_w] = (int16_t)dry;
    bbd_r[bbd_w] = (int16_t)dry;

    int32_t d0 = (160 << 8) + ((sine_q15(lfo_ph[0]) * 55) >> 7);
    int32_t d1 = (160 << 8) + ((sine_q15(lfo_ph[1]) * 55) >> 7);
    int32_t d2 = (160 << 8) + ((sine_q15(lfo_ph[2]) * 55) >> 7);
    lfo_ph[0] += 63293u;
    lfo_ph[1] += 63293u;
    lfo_ph[2] += 63293u;

    int32_t wet_l = (bbd_read(bbd_l, bbd_w, d0) + bbd_read(bbd_l, bbd_w, d1)) >> 1;
    int32_t wet_r = (bbd_read(bbd_r, bbd_w, d2) + bbd_read(bbd_r, bbd_w, d1)) >> 1;
    bbd_w = (bbd_w + 1u) & BBD_MASK;

    out[2u * i]      += ((dry * dry_m) >> 15) + ((wet_l * bm) >> 15);
    out[2u * i + 1u] += ((dry * dry_m) >> 15) + ((wet_r * bm) >> 15);
}


}

static void draw_ui(int32_t oct) {
lcd_fill(0, 0, 240, 240, C_BLACK);
draw_text_box(0, 22, 240, &FONT_L, "SOLINA BBD", RGB(255, 180, 40), 1);
draw_text_box(0, 62, 240, &FONT_S, bbd_on ? "BBD ENSEMBLE: ON" : "BBD ENSEMBLE: OFF",
bbd_on ? RGB(100, 240, 160) : RGB(180, 90, 90), 1);

char pbuf[40];
pbuf[0] = 'K'; pbuf[1] = '1'; pbuf[2] = ':';
pbuf[3] = (char)('0' + (k_bal / 10)); pbuf[4] = (char)('0' + (k_bal % 10));
pbuf[5] = ' '; pbuf[6] = ' ';
pbuf[7] = 'K'; pbuf[8] = '2'; pbuf[9] = ':';
pbuf[10] = (char)('0' + (k_4ft / 10)); pbuf[11] = (char)('0' + (k_4ft % 10));
pbuf[12] = 0;
draw_text_box(0, 108, 240, &FONT_S, pbuf, RGB(180, 220, 255), 1);

char pbuf2[40];
pbuf2[0] = 'K'; pbuf2[1] = '3'; pbuf2[2] = ':';
pbuf2[3] = (char)('0' + (k_tone / 10)); pbuf2[4] = (char)('0' + (k_tone % 10));
pbuf2[5] = ' '; pbuf2[6] = ' ';
pbuf2[7] = 'K'; pbuf2[8] = '4'; pbuf2[9] = ':';
pbuf2[10] = (char)('0' + (k_bbd / 10)); pbuf2[11] = (char)('0' + (k_bbd % 10));
pbuf2[12] = 0;
draw_text_box(0, 134, 240, &FONT_S, pbuf2, RGB(180, 220, 255), 1);

draw_text_box(0, 166, 240, &FONT_S, "FX: BBD  |  OCT-/+: OKTAV", RGB(150, 150, 150), 1);

char s[16] = "OCT  ";
s[4] = oct < 0 ? '-' : '+';
s[5] = (char)('0' + (oct < 0 ? -oct : oct));
s[6] = 0;
draw_text_box(0, 198, 240, &FONT_S, s, C_WHITE, 1);


}

static void app_main(void) {
uint32_t prev = 0;
uint8_t held[27] = {0};
int32_t oct = 0;
update_solina_params();
draw_ui(oct);

for (;;) {
    platform_poll();
    midi_poll(0);

    uint32_t keys = fm1_in.notes;
    uint32_t down = keys & ~prev;
    uint32_t up   = prev & ~keys;
    prev = keys;
    uint32_t base = (uint32_t)((int32_t)KEY0 + 12 * oct);

    for (uint32_t k = 0; k < 27u; k++) {
        if ((down >> k) & 1u) { held[k] = (uint8_t)(base + k); play_note(held[k], 110); }
        if ((up   >> k) & 1u) { stop_note(held[k]); }
        fm1_led_key(KEY_LED(k), (keys >> k) & 1u);
    }

    uint32_t rel = 0;
    uint32_t b = fm1_input_edges(&rel);
    uint8_t dirty = 0;

    if ((b & (1u << BTN_OCT_DOWN)) && oct > -2) { oct--; dirty = 1; }
    if ((b & (1u << BTN_OCT_UP))   && oct <  2) { oct++; dirty = 1; }
    if (b & (1u << BTN_FX)) { bbd_on ^= 1; dirty = 1; }

    int32_t e0 = fm1_enc_take(ENC_KNOB1);
    int32_t e1 = fm1_enc_take(ENC_KNOB2);
    int32_t e2 = fm1_enc_take(ENC_KNOB3);
    int32_t e3 = fm1_enc_take(ENC_KNOB4);

    if (e0) { k_bal  = clamp_pct(k_bal  + e0 * 5); dirty = 1; }
    if (e1) { k_4ft  = clamp_pct(k_4ft  + e1 * 5); dirty = 1; }
    if (e2) { k_tone = clamp_pct(k_tone + e2 * 5); dirty = 1; }
    if (e3) { k_bbd  = clamp_pct(k_bbd  + e3 * 5); dirty = 1; }

    if (dirty) {
        update_solina_params();
        draw_ui(oct);
    }

    fm1_led_key(BTN_OCT_DOWN, oct < 0);
    fm1_led_key(BTN_OCT_UP,   oct > 0);
    fm1_led_key(BTN_FX,       bbd_on);
}


}
