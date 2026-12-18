#include <stdint.h>
#define APP_NAME "SOLINA BBD"
#include "platform.c"

#define MAX_VOICES  6
#define BBD_SIZE    2048
#define BBD_MASK    (BBD_SIZE - 1)

static inline int32_t clamp_i32(int32_t v, int32_t lo, int32_t hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

typedef struct {
    uint8_t  active;
    uint8_t  sustained;
    uint8_t  note;
    uint8_t  vel;
    uint32_t phase;
    uint32_t inc;
    int32_t  env;
    int32_t  attack_step;
    int32_t  release_step;
    int32_t  lp_state;
} StringVoice;

typedef struct {
    StringVoice voices[MAX_VOICES];
    int32_t  bbd_l[BBD_SIZE];
    int32_t  bbd_r[BBD_SIZE];
    uint32_t write_idx;
    uint32_t lfo_phase[3];
    uint32_t lfo_inc;

    int32_t  knob_bal;
    int32_t  knob_4ft;
    int32_t  knob_tone;
    int32_t  knob_bbd;

    int32_t  reg_16;
    int32_t  reg_8;
    int32_t  reg_4;
    int32_t  tone_cut;
    int32_t  attack_rate;
    int32_t  bbd_depth_q8;
    int32_t  base_delay_q8;
    int32_t  mix_dry;
    int32_t  mix_bbd;

    uint8_t  bbd_enabled;
    uint8_t  brilliance_2ft;
    uint8_t  sustain_pedal;
    uint8_t  active_count;
} SolinaState;

static SolinaState sm;

static const int16_t SIN256[256] = {
    0,804,1608,2410,3212,4011,4808,5602,6393,7179,7962,8739,9512,10278,11039,11793,
    12539,13279,14010,14732,15446,16150,16846,17530,18204,18868,19519,20159,20787,21402,22005,22594,
    23170,23731,24279,24811,25329,25832,26319,26790,27245,27683,28105,28510,28898,29268,29621,29956,
    30273,30571,30852,31113,31356,31580,31785,31971,32137,32285,32412,32521,32609,32678,32728,32757,
    32767,32757,32728,32678,32609,32521,32412,32285,32137,31971,31785,31580,31356,31113,30852,30571,
    30273,29956,29621,29268,28898,28510,28105,27683,27245,26790,26319,25832,25329,24811,24279,23731,
    23170,22594,22005,21402,20787,20159,19519,18868,18204,17530,16846,16150,15446,14732,14010,13279,
    12539,11793,11039,10278,9512,8739,7962,7179,6393,5602,4808,4011,3212,2410,1608,804,
    0,-804,-1608,-2410,-3212,-4011,-4808,-5602,-6393,-7179,-7962,-8739,-9512,-10278,-11039,-11793,
    -12539,-13279,-14010,-14732,-15446,-16150,-16846,-17530,-18204,-18868,-19519,-20159,-20787,-21402,-22005,-22594,
    -23170,-23731,-24279,-24811,-25329,-25832,-26319,-26790,-27245,-27683,-28105,-28510,-28898,-29268,-29621,-29956,
    -30273,-30571,-30852,-31113,-31356,-31580,-31785,-31971,-32137,-32285,-32412,-32521,-32609,-32678,-32728,-32757,
    -32767,-32757,-32728,-32678,-32609,-32521,-32412,-32285,-32137,-31971,-31785,-31580,-31356,-31113,-30852,-30571,
    -30273,-29956,-29621,-29268,-28898,-28510,-28105,-27683,-27245,-26790,-26319,-25832,-25329,-24811,-24279,-23731,
    -23170,-22594,-22005,-21402,-20787,-20159,-19519,-18868,-18204,-17530,-16846,-16150,-15446,-14732,-14010,-13279,
    -12539,-11793,-11039,-10278,-9512,-8739,-7962,-7179,-6393,-5602,-4808,-4011,-3212,-2410,-1608,-804
};

static uint32_t midi_to_phase_inc(uint8_t note) {
    static const uint32_t top_oct[12] = {
        815633312u, 864134572u, 915519896u, 969960696u,
        1027638956u, 1088746796u, 1153488024u, 1222079432u,
        1294749316u, 1371740824u, 1453310532u, 1539730680u
    };
    if (note > 127) note = 127;
    int oct_down = (120 - (int)note) / 12;
    int semi = (int)note % 12;
    if (note >= 120) return top_oct[semi];
    if (((120 - (int)note) % 12) != 0) oct_down += 1;
    return top_oct[semi] >> oct_down;
}

static inline int32_t sin_q15(uint32_t p) {
    uint8_t i = (uint8_t)(p >> 24);
    uint8_t f = (uint8_t)((p >> 16) & 0xFF);
    int32_t a = SIN256[i];
    int32_t b = SIN256[(i + 1) & 0xFF];
    return a + (((b - a) * (int32_t)f) >> 8);
}

static inline int32_t bbd_read_q8(const int32_t *buf, uint32_t w, int32_t d_q8) {
    uint32_t i0 = (w - (uint32_t)(d_q8 >> 8)) & BBD_MASK;
    uint32_t i1 = (i0 - 1u) & BBD_MASK;
    int32_t frac = d_q8 & 0xFF;
    return buf[i0] + (((buf[i1] - buf[i0]) * frac) >> 8);
}

static void solina_update_dsp_params(void) {
    sm.reg_16 = 28000 - ((sm.knob_bal * 18000) >> 15);
    sm.reg_8  = 14000 + ((sm.knob_bal * 18500) >> 15);
    sm.reg_4  = (sm.knob_4ft * 24000) >> 15;
    sm.tone_cut    = 1800 + ((sm.knob_tone * 14700) >> 15);
    sm.attack_rate = 2 + ((sm.knob_tone * 24) >> 15);
    sm.bbd_depth_q8 = (18 + ((sm.knob_bbd * 145) >> 15)) << 8;
    sm.mix_dry      = 32767 - ((sm.knob_bbd * 18000) >> 15);
    sm.mix_bbd      = (sm.knob_bbd * 29000) >> 15;
}

static void solina_note_on(uint8_t note, uint8_t vel) {
    if (vel == 0) {
        for (int i = 0; i < MAX_VOICES; i++) {
            if (sm.voices[i].active && sm.voices[i].note == note) {
                if (sm.sustain_pedal) sm.voices[i].sustained = 1;
                else sm.voices[i].active = 0;
            }
        }
        return;
    }

    int slot = -1;
    int32_t lowest_env = 0x7FFFFFFF;
    for (int i = 0; i < MAX_VOICES; i++) {
        if (sm.voices[i].active && sm.voices[i].note == note) {
            slot = i;
            break;
        }
        if (!sm.voices[i].active && sm.voices[i].env < lowest_env) {
            lowest_env = sm.voices[i].env;
            slot = i;
        }
    }
    if (slot < 0) {
        for (int i = 0; i < MAX_VOICES; i++) {
            if (sm.voices[i].env < lowest_env) {
                lowest_env = sm.voices[i].env;
                slot = i;
            }
        }
    }
    if (slot < 0) return;

    StringVoice *v = &sm.voices[slot];
    v->active       = 1;
    v->sustained    = 0;
    v->note         = note;
    v->vel          = vel;
    v->inc          = midi_to_phase_inc(note);
    v->attack_step  = sm.attack_rate;
    v->release_step = 4;
}

static void solina_note_off(uint8_t note) {
    for (int i = 0; i < MAX_VOICES; i++) {
        if (sm.voices[i].active && sm.voices[i].note == note) {
            if (sm.sustain_pedal) sm.voices[i].sustained = 1;
            else sm.voices[i].active = 0;
        }
    }
}

static void solina_all_notes_off(void) {
    for (int i = 0; i < MAX_VOICES; i++) {
        sm.voices[i].active = 0;
        sm.voices[i].sustained = 0;
    }
}

static void app_audio(int32_t *out, uint32_t frames) {
    uint8_t count = 0;
    for (int i = 0; i < MAX_VOICES; i++) {
        if (sm.voices[i].active || sm.voices[i].env > 64) count++;
    }
    sm.active_count = count;

    for (uint32_t n = 0; n < frames; n++) {
        int64_t dry_acc = 0;

        for (int i = 0; i < MAX_VOICES; i++) {
            StringVoice *v = &sm.voices[i];
            if (!v->active && v->env <= 0) continue;

            if (v->active) {
                v->env += v->attack_step;
                if (v->env > 32768) v->env = 32768;
            } else {
                v->env -= v->release_step;
                if (v->env < 0) v->env = 0;
            }

            v->phase += v->inc;
            int32_t s8  = (int32_t)(v->phase >> 16) - 32768;
            int32_t s16 = (int32_t)((v->phase >> 1) >> 16) - 32768;
            int32_t s4  = (int32_t)((v->phase << 1) >> 16) - 32768;

            int64_t raw = ((int64_t)s8  * sm.reg_8 +
                           (int64_t)s16 * sm.reg_16 +
                           (int64_t)s4  * sm.reg_4) >> 15;

            if (sm.brilliance_2ft) {
                int32_t s2 = (int32_t)((v->phase << 2) >> 16) - 32768;
                raw += ((int64_t)s2 * (sm.reg_4 >> 1)) >> 15;
            }

            v->lp_state += ((raw - v->lp_state) * sm.tone_cut) >> 15;
            dry_acc += (v->lp_state * v->env) >> 15;
        }

        int32_t dry = (int32_t)(dry_acc >> 2);
        sm.bbd_l[sm.write_idx] = dry;
        sm.bbd_r[sm.write_idx] = dry;

        int32_t d0 = sm.base_delay_q8 + (((int64_t)sin_q15(sm.lfo_phase[0]) * sm.bbd_depth_q8) >> 15);
        int32_t d1 = sm.base_delay_q8 + (((int64_t)sin_q15(sm.lfo_phase[1]) * sm.bbd_depth_q8) >> 15);
        int32_t d2 = sm.base_delay_q8 + (((int64_t)sin_q15(sm.lfo_phase[2]) * sm.bbd_depth_q8) >> 15);

        sm.lfo_phase[0] += sm.lfo_inc;
        sm.lfo_phase[1] += sm.lfo_inc;
        sm.lfo_phase[2] += sm.lfo_inc;

        int64_t wet_l = ((int64_t)bbd_read_q8(sm.bbd_l, sm.write_idx, d0) * 22000 +
                         (int64_t)bbd_read_q8(sm.bbd_l, sm.write_idx, d1) * 10768) >> 15;
        int64_t wet_r = ((int64_t)bbd_read_q8(sm.bbd_r, sm.write_idx, d2) * 22000 +
                         (int64_t)bbd_read_q8(sm.bbd_r, sm.write_idx, d1) * 10768) >> 15;

        sm.write_idx = (sm.write_idx + 1u) & BBD_MASK;

        int32_t out_l = sm.bbd_enabled
            ? (int32_t)(((int64_t)dry * sm.mix_dry + wet_l * sm.mix_bbd) >> 15)
            : dry;
        int32_t out_r = sm.bbd_enabled
            ? (int32_t)(((int64_t)dry * sm.mix_dry + wet_r * sm.mix_bbd) >> 15)
            : dry;

        out[n * 2]     += out_l;
        out[n * 2 + 1] += out_r;
    }
}

static void app_main(void) {
    sm.knob_bal       = 18022;
    sm.knob_4ft       = 18022;
    sm.knob_tone      = 20316;
    sm.knob_bbd       = 27525;
    sm.bbd_enabled    = 1;
    sm.brilliance_2ft = 0;
    sm.base_delay_q8  = 520 << 8;

    sm.lfo_phase[0] = 0u;
    sm.lfo_phase[1] = 0x55555555u;
    sm.lfo_phase[2] = 0xAAAAAAAAu;
    sm.lfo_inc      = (uint32_t)((0.65 * 4294967296.0) / 44100.0);

    solina_update_dsp_params();

  static void app_main(void) {
    sm.knob_bal       = 18022;
    sm.knob_4ft       = 18022;
    sm.knob_tone      = 20316;
    sm.knob_bbd       = 27525;
    sm.bbd_enabled    = 1;
    sm.brilliance_2ft = 0;
    sm.base_delay_q8  = 520 << 8;

    sm.lfo_phase[0] = 0u;
    sm.lfo_phase[1] = 0x55555555u;
    sm.lfo_phase[2] = 0xAAAAAAAAu;
    sm.lfo_inc      = (uint32_t)((0.65 * 4294967296.0) / 44100.0);

    solina_update_dsp_params();

    while (1) {
        uint8_t st, d1, d2;
        while (midi_get(&st, &d1, &d2)) {
            uint8_t status = st & 0xF0;
            if (status == 0x90) {
                solina_note_on(d1, d2);
            } else if (status == 0x80) {
                solina_note_off(d1);
            } else if (status == 0xB0) {
                if (d1 == 64) {
                    sm.sustain_pedal = (d2 >= 64) ? 1 : 0;
                    if (!sm.sustain_pedal) {
                        for (int i = 0; i < MAX_VOICES; i++) {
                            if (sm.voices[i].sustained) {
                                sm.voices[i].active = 0;
                                sm.voices[i].sustained = 0;
                            }
                        }
                    }
                } else if (d1 == 120 || d1 == 123) {
                    solina_all_notes_off();
                }
            }
        }
    }
}
