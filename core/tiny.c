#include "tiny.h"
#include <math.h>
#include <string.h>

static int clamp(int x, int lo, int hi) { return x < lo ? lo : x > hi ? hi : x; }
static int max2(int x, int y) { return x > y ? x : y; }
static int min2(int x, int y) { return x < y ? x : y; }
bool tm_adjusted(TMAdjust a) {
    for (int i=0; i<N_ADJUST; i++) if (a.value[i]) return true;
    return a.mono;
}
bool tm_changed(TMEdit e) {
    return tm_adjusted(e.adj) || e.outW != e.width || e.outH != e.height ||
        e.crop.w != e.width || e.crop.h != e.height;
}
void tm_crop(TMEdit *e, TMRect crop) {
    e->crop = crop;
    e->outW = crop.w;
    e->outH = crop.h;
}
void tm_init(TMEdit *e, int width, int height) {
    *e = (TMEdit){.width=width, .height=height};
    tm_crop(e, (TMRect){0,0,width,height});
}
int tm_linked(int value, int from, int to) {
    if (from < 1 || value < 1) return 0;
    int64_t n = ((int64_t)value * to + from/2) / from;
    return n > 1000000 ? 1000001 : max2(1, (int)n);
}
bool tm_output_ok(int w, int h) {
    return w>0 && h>0 && w<=65535 && h<=65535 && (int64_t)w*h<=100000000;
}
// Ask the decoder for only the resolution needed by the exported crop.
int tm_decode_edge(TMEdit e) {
    double scale = fmax(e.outW/(double)e.crop.w, e.outH/(double)e.crop.h);
    return (int)ceil(max2(e.width,e.height) * fmin(1,scale));
}
int tm_preview_edge(int w, int h, int target) {
    int longer=max2(w,h);
    double cap = sqrt(4000000.0 * longer / min2(w,h));
    return min2(longer,min2(max2(1,target),(int)fmin(cap,8192)));
}

TMDrag tm_begin(TMRect c, int x, int y, int r, int w, int h) {
    x=clamp(x,0,w); y=clamp(y,0,h);
    int mode=0, right=c.x+c.w, bottom=c.y+c.h;
    if (x>=c.x-r && x<=right+r && y>=c.y-r && y<=bottom+r) {
        if (x<=c.x+r && x<=c.x+c.w/2) mode |= LEFT_EDGE;
        else if (x>=right-r) mode |= RIGHT_EDGE;
        if (y<=c.y+r && y<=c.y+c.h/2) mode |= TOP_EDGE;
        else if (y>=bottom-r) mode |= BOTTOM_EDGE;
        if (!mode && (c.w != w || c.h != h)) mode = MOVE_CROP;
    }
    return (TMDrag){c,x,y,mode};
}
TMRect tm_drag(TMDrag d, int x, int y, int w, int h) {
    x=clamp(x,0,w); y=clamp(y,0,h);
    TMRect c=d.start;
    if (d.mode==MOVE_CROP) {
        c.x=clamp(c.x+x-d.x,0,w-c.w);
        c.y=clamp(c.y+y-d.y,0,h-c.h);
        return c;
    }
    if (!d.mode) {
        int l=min2(d.x,x), t=min2(d.y,y);
        return (TMRect){min2(l,w-1),min2(t,h-1),max2(1,max2(d.x,x)-l),max2(1,max2(d.y,y)-t)};
    }
    int right=c.x+c.w, bottom=c.y+c.h;
    if (d.mode&LEFT_EDGE) c.x=min2(x,right-1);
    if (d.mode&RIGHT_EDGE) right=max2(x,c.x+1);
    if (d.mode&TOP_EDGE) c.y=min2(y,bottom-1);
    if (d.mode&BOTTOM_EDGE) bottom=max2(y,c.y+1);
    c.w=right-c.x; c.h=bottom-c.y;
    return c;
}

// Build a small luminance curve per edit. Tonal changes shift all three
// channels equally. Vibrance weights muted colors more than vivid ones.
void tm_adjust(uint8_t *pixels, int w, int h, size_t stride, TMAdjust a) {
    if (!tm_adjusted(a)) return;
    int tone[256], color[256];
    const int *v=a.value;
    for (int i=0; i<256; ++i) {
        double x=i/255., inv=1-x;
        double y=x + .004*v[BRIGHTNESS] + .01*v[CONTRAST]*(x-.5)
            + .008*x*inv*(v[HIGHLIGHTS]*x*2+v[SHADOWS]*inv*2)
            + .0035*(v[WHITES]*x*x*x*x+v[BLACKS]*inv*inv*inv*inv);
        tone[i]=(int)(255*fmax(0,fmin(1,y))+.5);
        color[i]=a.mono ? 0 : (int)(256*(1+.01*v[SATURATION])*(1+.01*v[VIBRANCE]*inv)+.5);
    }
    for (int y=0; y<h; ++y) {
        uint8_t *p=pixels+(size_t)y*stride;
        for (int x=0; x<w; ++x,p+=4) {
            int alpha=p[3];
            if (!alpha) continue;
            int b=p[0], g=p[1], r=p[2];
            if (alpha!=255) {
                b=min2(255,(b*255+alpha/2)/alpha);
                g=min2(255,(g*255+alpha/2)/alpha);
                r=min2(255,(r*255+alpha/2)/alpha);
            }
            int l=(54*r+183*g+19*b+128)>>8;
            int sat=color[max2(max2(r,g),b)-min2(min2(r,g),b)];
            int base=(tone[l]<<8)-l*sat+128;
            p[0]=(uint8_t)((clamp((base+b*sat)>>8,0,255)*alpha+127)/255);
            p[1]=(uint8_t)((clamp((base+g*sat)>>8,0,255)*alpha+127)/255);
            p[2]=(uint8_t)((clamp((base+r*sat)>>8,0,255)*alpha+127)/255);
        }
    }
}


static bool equal_state(TMState a, TMState b) {
    return a.png==b.png && a.quality==b.quality &&
        a.edit.outW==b.edit.outW && a.edit.outH==b.edit.outH &&
        !memcmp(&a.edit.crop,&b.edit.crop,sizeof(TMRect)) &&
        a.edit.adj.mono==b.edit.adj.mono &&
        !memcmp(a.edit.adj.value,b.edit.adj.value,sizeof(a.edit.adj.value));
}
void tm_history_init(TMHistory *h, TMState initial) {
    h->current=h->last=h->group=0;
    h->states[0]=h->saved=h->initial=initial;
}
void tm_record(TMHistory *h, TMState state, int group) {
    if (equal_state(h->states[h->current],state)) return;
    if (group && group==h->group && h->current>0) {
        // Returning a slider to its starting value cancels the gesture.
        if (equal_state(h->states[h->current-1],state)) {
            h->last=--h->current;
            h->group=0;
            return;
        }
    } else if (h->current==TM_HISTORY_LIMIT-1) {
        memmove(h->states,h->states+1,(TM_HISTORY_LIMIT-1)*sizeof(TMState));
    } else {
        h->current++;
    }
    h->group=group;
    h->last=h->current;
    h->states[h->current]=state;
}
bool tm_history_step(TMHistory *h, int direction, TMState *out) {
    int next=h->current+direction;
    if (next<0 || next>h->last) return false;
    h->group=0;
    h->current=next;
    *out=h->states[next];
    return true;
}
bool tm_dirty(const TMHistory *h, TMState state) {
    return !equal_state(state,h->initial) && !equal_state(state,h->saved);
}

bool tm_image_extension(const char *ext) {
    // Only for scanning a directory. Files opened explicitly always reach the decoder.
    static const char formats[]=" jpg jpeg jpe jfif jif jfi png apng webp gif bmp dib tif tiff "
        "heic heif hif heics avif avifs jxl jp2 j2c j2k jpf jpx jxr hdp wdp svg ico cur icns "
        "psd tga targa exr hdr pbm ppm pgm pnm sgi rgb rgba pict pct pic dds dcm dicom "
        "raw dng cr2 cr3 crw nef nrw arw srf sr2 orf rw2 raf pef srw x3f mos 3fr fff "
        "erf iiq mrw rwl mef kdc dcr gpr mpo pvr ktx ktx2 astc "
        "svgz avis dxo nefx axr atx avci ori pfm ";
    char token[12]={' '};
    size_t n=1;
    if (!ext || !*ext) return false;
    for (;*ext;ext++) {
        if (n>=sizeof(token)-2) return false;
        char ch=*ext;
        if (ch>='A' && ch<='Z') ch+='a'-'A';
        if (!(ch>='a' && ch<='z') && !(ch>='0' && ch<='9')) return false;
        token[n++]=ch;
    }
    token[n]=' ';
    return strstr(formats,token)!=NULL;
}
int tm_destination(int current, int count, int direction) {
    if (count<1) return -1;
    if (direction==TM_FIRST) return 0;
    if (direction==TM_LAST) return count-1;
    if (direction==TM_PREVIOUS) return current<=0 ? count-1 : current-1;
    return current+1>=count ? 0 : current+1;
}
double tm_zoom(double current, double factor) {
    double proposed=fmin(32,fmax(.1,current*factor));
    // Stop at Fit on the way through, even after a trackpad pinch.
    if ((current<1 && proposed>=1) || (current>1 && proposed<=1) || fabs(proposed-1)<1e-7) return 1;
    return proposed;
}
double tm_pan(double pan, double anchor, double ratio) {
    return anchor+(pan-anchor)*ratio;
}
TMRect tm_nudge(TMRect r, int dx, int dy, int w, int h) {
    r.x=clamp(r.x+dx,0,w-r.w);
    r.y=clamp(r.y+dy,0,h-r.h);
    return r;
}
