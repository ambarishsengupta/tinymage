#include "photo.h"
#include <stdlib.h>
#include <string.h>
#include "webp/decode.h"
#include "webp/demux.h"

static int min2(int a,int b) { return a<b?a:b; }
static int max2(int a,int b) { return a>b?a:b; }
static int scaled(int value,int to,int from) {
    return (int)(((int64_t)value*to+from/2)/from);
}

bool decodeWebP(const uint8_t *data, size_t length, int target, Photo *p) {
    WebPDemuxer *demux=NULL;
    WebPIterator frame={0};
    WebPDecoderConfig cfg;
    bool ok=false;
    if (!WebPInitDecoderConfig(&cfg)) return false;
    WebPData source={data,length};
    if (length<12 || memcmp(data,"RIFF",4) || memcmp(data+8,"WEBP",4)) goto done;
    demux=WebPDemux(&source);
    if (!demux || !WebPDemuxGetFrame(demux,1,&frame)) goto done;
    p->width=WebPDemuxGetI(demux,WEBP_FF_CANVAS_WIDTH);
    p->height=WebPDemuxGetI(demux,WEBP_FF_CANVAS_HEIGHT);
    if (p->width<1 || p->height<1 || p->width>1000000 || p->height>1000000) goto done;
    int longer=max2(p->width,p->height);
    int edge=target>0 ? tm_preview_edge(p->width,p->height,target) : min2(longer,-target);
    p->w=tm_linked(edge,longer,p->width); p->h=tm_linked(edge,longer,p->height);
    if (!tm_output_ok(p->w,p->h)) goto done;
    int x=scaled(frame.x_offset,p->w,p->width), y=scaled(frame.y_offset,p->h,p->height);
    int w=max2(1,scaled(frame.width,p->w,p->width)), h=max2(1,scaled(frame.height,p->h,p->height));
    if (x<0 || y<0 || x>=p->w || y>=p->h) goto done;
    w=min2(w,p->w-x); h=min2(h,p->h-y);
    p->bytes=calloc((size_t)p->w*p->h,4);
    if (!p->bytes) goto done;
    cfg.options.use_scaling=(w!=frame.width || h!=frame.height);
    cfg.options.scaled_width=w; cfg.options.scaled_height=h;
    cfg.output.colorspace=MODE_bgrA;
    cfg.output.is_external_memory=1;
    cfg.output.u.RGBA.rgba=p->bytes+4*(y*p->w+x);
    cfg.output.u.RGBA.stride=p->w*4;
    cfg.output.u.RGBA.size=4*((p->h-y)*p->w-x);
    ok=WebPDecode(frame.fragment.bytes,frame.fragment.size,&cfg)==VP8_STATUS_OK;
    WebPFreeDecBuffer(&cfg.output);
    if (!ok) { free(p->bytes); p->bytes=NULL; }
done:
    if (frame.fragment.bytes) WebPDemuxReleaseIterator(&frame);
    if (demux) WebPDemuxDelete(demux);
    return ok;
}
