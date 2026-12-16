#pragma once
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include "photo.h"

bool readPhoto(const WCHAR *path, int target, Photo *preview);
bool savePhoto(const WCHAR *path, const WCHAR *dest, TMEdit edit, bool png, int quality);
