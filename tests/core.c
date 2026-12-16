#include "../core/tiny.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    TMEdit e;
    tm_init(&e, 6000,4000);
    assert(!tm_changed(e));
    assert(tm_preview_edge(6000,4000,8000)==2449);
    assert(tm_preview_edge(450,300,1600)==450);
    assert(tm_linked(101,400,200)==51);
    assert(!tm_output_ok(0,1) && !tm_output_ok(10001,10000));
    TMDrag drag=tm_begin(e.crop,1000,500,20,6000,4000);
    TMRect r=tm_drag(drag,3000,1500,6000,4000);
    assert(r.x==1000 && r.y==500 && r.w==2000 && r.h==1000);
    tm_crop(&e,r);
    assert(tm_changed(e) && e.outW==2000);
    e.outW=400; e.outH=200;
    assert(tm_decode_edge(e)==1200);
    drag=tm_begin(r,1500,700,10,6000,4000);
    r=tm_drag(drag,-10,-30,6000,4000);
    assert(r.x==0 && r.y==0 && r.w==2000 && r.h==1000);
    drag=tm_begin(r,0,0,5,6000,4000);
    r=tm_drag(drag,3000,4000,6000,4000);
    assert(r.w==1 && r.h==1);
    const uint8_t src[]={20,90,180,255, 170,185,232,255, 22,38,72,90, 0,0,0,0};
    uint8_t buf[sizeof(src)];
    for (int i=-1;i<=N_ADJUST;i++) {
        TMAdjust a={0};
        if (i==N_ADJUST) a.mono=true;
        else if (i>=0) a.value[i]=60;
        memcpy(buf,src,sizeof(src));
        tm_adjust(buf,2,2,8,a);
        assert((memcmp(buf,src,sizeof(src))==0)==(i==-1));
        for (int j=0;j<16;j+=4) {
            assert(buf[j+3]==src[j+3]);
            for (int k=0;k<3;k++) assert(buf[j+k]<=src[j+3]);
            if (a.mono) assert(buf[j]==buf[j+1] && buf[j+1]==buf[j+2]);
        }
    }
    assert(tm_image_extension("WebP") && tm_image_extension("CR3"));
    assert(tm_image_extension("SVGZ") && tm_image_extension("pfm"));
    assert(!tm_image_extension("pdf") && !tm_image_extension("p") && !tm_image_extension(""));
    assert(tm_destination(0,3,TM_PREVIOUS)==2 && tm_destination(2,3,TM_NEXT)==0);
    assert(tm_destination(1,3,TM_FIRST)==0 && tm_destination(1,3,TM_LAST)==2);
    assert(tm_destination(0,0,TM_PREVIOUS)==-1);
    assert(tm_zoom(1,.5)==.5 && tm_zoom(.5,.01)==.1 && tm_zoom(.8,1.5)==1);
    assert(tm_zoom(1.1,.9)==1 && tm_zoom(20,2)==32 && tm_pan(0,25,2)==-25);
    TMRect box=tm_nudge((TMRect){2,1,5,2},-10,10,8,6);
    assert(box.x==0 && box.y==4);
    TMState st={.quality=85}; tm_init(&st.edit,400,300);
    TMHistory h;
    tm_history_init(&h,st);
    for (int i=1;i<=80;i++) { st.edit.adj.value[0]=i; tm_record(&h,st,1); }
    assert(h.current==1 && tm_dirty(&h,st));
    st.quality=20; tm_record(&h,st,2);
    assert(tm_history_step(&h,-1,&st) && st.quality==85 && st.edit.adj.value[0]==80);
    assert(tm_history_step(&h,-1,&st) && !tm_dirty(&h,st));
    assert(tm_history_step(&h,1,&st) && st.edit.adj.value[0]==80);
    h.saved=st;
    assert(!tm_dirty(&h,st));
    tm_crop(&st.edit,(TMRect){0,0,40,30}); tm_record(&h,st,0);
    assert(tm_dirty(&h,st) && !tm_history_step(&h,1,&st));
    for (int i=1;i<=100;i++) { st.quality=i; tm_record(&h,st,0); }
    assert(h.current==TM_HISTORY_LIMIT-1);
    while (tm_history_step(&h,-1,&st)) {}
    assert(st.quality==101-TM_HISTORY_LIMIT);
    puts("Core tests passed");
}
