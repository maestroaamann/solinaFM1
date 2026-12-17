#include <stdint.h>
#define APP_NAME "SOLINA BBD"
#include "platform.c"

#define MAX_VOICES  12
#define BBD_SIZE    2048
#define BBD_MASK    (BBD_SIZE - 1)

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
