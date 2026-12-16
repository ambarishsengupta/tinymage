#pragma once
#include "image.h"

void clearFolder(void);
bool readNeighbor(const WCHAR *path, int direction, int edge, WCHAR *destination,
                  Photo *photo, int *position, int *count);
