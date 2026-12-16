#ifndef TINY_H
#define TINY_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

enum { BRIGHTNESS, HIGHLIGHTS, SHADOWS, CONTRAST, WHITES, BLACKS, VIBRANCE, SATURATION, N_ADJUST };
typedef struct { int value[N_ADJUST]; bool mono; } TMAdjust;
typedef struct { int x, y, w, h; } TMRect; // Pixel edges, origin at top left
typedef struct {
    int width, height;
    TMRect crop;
    int outW, outH;
    TMAdjust adj;
} TMEdit;
typedef struct { TMRect start; int x, y, mode; } TMDrag;
enum { LEFT_EDGE=1, RIGHT_EDGE=2, TOP_EDGE=4, BOTTOM_EDGE=8, MOVE_CROP=16 };

enum { TM_FIRST=-2, TM_PREVIOUS=-1, TM_NEXT=1, TM_LAST=2 };
enum { TM_HISTORY_LIMIT=64, TM_DEFAULT_QUALITY=85 };
typedef struct { TMEdit edit; int quality; bool png; } TMState;
// Store small parameter snapshots only. A drag is one undoable change.
typedef struct {
    TMState states[TM_HISTORY_LIMIT], saved, initial;
    int current, last, group;
} TMHistory;

void tm_history_init(TMHistory *h, TMState initial);
void tm_record(TMHistory *h, TMState state, int group);
bool tm_history_step(TMHistory *h, int direction, TMState *out);
bool tm_dirty(const TMHistory *h, TMState state);
bool tm_image_extension(const char *ext);
int tm_destination(int current, int count, int direction);
double tm_zoom(double current, double factor);
double tm_pan(double pan, double anchor, double ratio);
TMRect tm_nudge(TMRect r, int dx, int dy, int w, int h);

bool tm_adjusted(TMAdjust a);
bool tm_changed(TMEdit e);
void tm_init(TMEdit *e, int width, int height);
void tm_crop(TMEdit *e, TMRect crop);
int tm_linked(int value, int from, int to);
bool tm_output_ok(int width, int height);
int tm_decode_edge(TMEdit e);
int tm_preview_edge(int w, int h, int target);
TMDrag tm_begin(TMRect crop, int x, int y, int radius, int w, int h);
TMRect tm_drag(TMDrag d, int x, int y, int w, int h);
// Both backends use premultiplied BGRA with a top-left origin.
void tm_adjust(uint8_t *pixels, int width, int height, size_t stride, TMAdjust a);
#endif
