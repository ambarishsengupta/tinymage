#pragma once
#include "../core/tiny.h"

typedef struct {
    int width, height, w, h;
    uint8_t *bytes;
    bool alpha;
} Photo;

bool decodeWebP(const uint8_t *data, size_t length, int target, Photo *p);
