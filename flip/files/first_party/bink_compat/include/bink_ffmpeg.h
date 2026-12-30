#ifndef BINK_FFMPEG_H_
#define BINK_FFMPEG_H_

#include <stdbool.h>
#include <stdint.h>

typedef struct BinkPlayer BinkPlayer;

// IYUV planes belong to the decoder until the next read.
typedef struct BinkFrame {
    int width;
    int height;
    uint8_t** planes;
    int* pitch;
    double ms; // from the start
} BinkFrame;

BinkPlayer* bink_open(const char* path, int track);
bool bink_next(BinkPlayer* player, BinkFrame* frame, bool (*cancel)(void));
void bink_close(BinkPlayer* player);

#endif
