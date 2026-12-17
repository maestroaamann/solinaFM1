#include <stdint.h>
   #define APP_NAME "SOLINA BBD"
   #include "platform.c"
/* ============================================================================

M-VAVE FM-1 (JieLi AC7911B / pi32v2) — Solina / VP-330 String Machine

Single-Unit Firmware Module for zvenson/dinghy (platform.c + app_audio)

Features:

12-voice full polyphonic divide-down engine (16' Cello, 8' Violin, 4' Upper)

Per-voice resonant 1-pole analog lowpass filter + bowed string envelope

Authentic 3-phase (0 deg, 120 deg, 240 deg) Q8-interpolated stereo BBD chorus

Full USB/TRS MIDI Note On/Off + All Notes Off (CC 123) + Sustain Pedal (CC 64)

High-contrast 240x240 ST7789 LCD screen with live register bars & 4 knob tiles

============================================================================ */
#define APP_NAME "SOLINA BBD"
#include "platform.c"

#define MAX_VOICES  12
#define BBD_SIZE    2048
#define BBD_MASK    (BBD_SIZE - 1)

/* ST7789 RGB565 Color Palette /
#define COL_BG      0x0841  / Deep Charcoal /
#define COL_PANEL   0x10A3  / Dark Slate Card /
#define COL_BORDER  0x31A6  / Subtle Frame /
#define COL_AMBER   0xFD20  / Solina Warm Gold /
#define COL_CYAN    0x3E7F  / 16' Cello Blue /
#define COL_GREEN   0x2FE8  / 4' Upper Emerald /
#define COL_WHITE   0xFFFF  / Crisp Text /
#define COL_MUTED   0x8410  / Dim Label */

typedef struct {
uint8_t  active;
uint8_t  sustained;
uint8_t  note;
uint8_t  vel;
uint32_t phase;
