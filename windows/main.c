#include "image.h"
#include "folder.h"
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <dwmapi.h>
#include <objbase.h>
#include <wchar.h>
#include <stdlib.h>
#include <math.h>

enum { OPEN=1, MINUS, FIT, PLUS, EDIT_IMAGE, PREVIOUS, NEXT, CROP, CANCEL_CROP, RESET, FIELD_W, FIELD_H,
    MONO, FORMAT, QUALITY, SAVE, UNDO, REDO, SLIDER=20, VALUE=30, LABEL=40, SIZE_TEXT=50, Q_VALUE, LAST };
enum { REVEAL=80, LOADED=WM_APP+1, SAVED };
static const WCHAR *names[N_ADJUST]={L"Brightness",L"Highlights",L"Shadows",L"Contrast",
    L"Whites",L"Blacks",L"Vibrance",L"Saturation"};
static HWND mainWindow, ctrl[LAST];
static HINSTANCE instance;
static HFONT font;
static HBRUSH baseBrush, panelBrush;
static COLORREF base, panel, textColor, muted, accent, line;
static int dpi, width, height, rightEdge;
static bool previewPending, editing, cropping, dragging, changing, busy, saving, comparing;
static WCHAR source[MAX_PATH], pending[MAX_PATH];
static TMEdit edit;
static TMRect selection;
static TMDrag drag;
static Photo photo, incoming;
static BYTE *preview;
static double zoom=1, scale;
static int panX, panY;
static RECT picture;
static POINT last;
static bool png;
static int quality=TM_DEFAULT_QUALITY;
static TMHistory history;
static int direction, queued, position, total, nextPosition, nextTotal;

static TMState state(void) { return (TMState){edit,quality,png}; }
static void updateControls(void) {
    if (!ctrl[CROP]) return;
    EnableWindow(ctrl[UNDO],history.current>0);
    EnableWindow(ctrl[REDO],history.current<history.last);
    EnableWindow(ctrl[SAVE],cropping || tm_output_ok(edit.outW,edit.outH));
    EnableWindow(ctrl[PREVIOUS],!cropping); EnableWindow(ctrl[NEXT],!cropping);
    EnableWindow(ctrl[PLUS],!cropping); EnableWindow(ctrl[MINUS],!cropping); EnableWindow(ctrl[FIT],!cropping);
}
static void record(int group) {
    tm_record(&history,state(),group);
    updateControls();
}
static bool isSlider(int id) { return (id>=SLIDER && id<SLIDER+N_ADJUST) || id==QUALITY; }
static void setSlider(HWND bar,int n) {
    SendMessageW(bar,TBM_SETPOS,TRUE,n);
    SendMessageW(mainWindow,WM_HSCROLL,TB_ENDTRACK,(LPARAM)bar);
}
// Trackbars can translate a double-click into another mouse down.
static LRESULT CALLBACK sliderProc(HWND bar,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR ref) {
    (void)ref;
    static HWND previous;
    static DWORD lastDown;
    static POINT pt;
    if (msg==WM_LBUTTONDOWN || msg==WM_LBUTTONDBLCLK) {
        POINT here={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        DWORD now=GetMessageTime();
        if (msg==WM_LBUTTONDBLCLK || (bar==previous && now-lastDown<=GetDoubleClickTime() &&
            abs(here.x-pt.x)<=GetSystemMetrics(SM_CXDOUBLECLK) && abs(here.y-pt.y)<=GetSystemMetrics(SM_CYDOUBLECLK))) {
            previous=NULL;
            setSlider(bar,id==QUALITY?TM_DEFAULT_QUALITY:0);
            SetFocus(mainWindow); return 0;
        }
        previous=bar; pt=here; lastDown=now; history.group=0;
    }
    if (msg==WM_LBUTTONUP) {
        LRESULT result=DefSubclassProc(bar,msg,wp,lp);
        SetFocus(mainWindow); return result;
    }
    if (msg==WM_KEYDOWN) {
        history.group=0;
        if (wp==VK_BACK || wp==VK_DELETE) { setSlider(bar,id==QUALITY?TM_DEFAULT_QUALITY:0); return 0; }
        if (wp>=VK_LEFT && wp<=VK_DOWN) {
            int step=GetKeyState(VK_SHIFT)&0x8000 ? 10:1;
            int n=SendMessageW(bar,TBM_GETPOS,0,0)+(wp==VK_LEFT||wp==VK_DOWN?-step:step);
            setSlider(bar,n); return 0;
        }
    }
    return DefSubclassProc(bar,msg,wp,lp);
}

static int px(int points) { return MulDiv(points,dpi,96); }
static int bound(int n,int a,int b) { return min(b,max(a,n)); }
static void redraw(void) { InvalidateRect(mainWindow,NULL,FALSE); }
static void error(const WCHAR *why) { MessageBoxW(mainWindow,why,L"TinyMage",MB_OK|MB_ICONERROR); }
static void refresh(void) {
    if (!photo.bytes) return;
    size_t size=(size_t)photo.w*photo.h*4;
    if ((!comparing && tm_adjusted(edit.adj)) || photo.alpha) {
        if (!preview) preview=malloc(size);
        if (!preview) { error(L"Not enough memory for the preview."); return; }
        memcpy(preview,photo.bytes,size);
        if (!comparing) tm_adjust(preview,photo.w,photo.h,photo.w*4,edit.adj);
        if (photo.alpha) {
            int c[]={GetBValue(base),GetGValue(base),GetRValue(base)};
            for (size_t i=0;i<size;i+=4) {
                int alpha=255-preview[i+3];
                for (int k=0;k<3;k++) {
                    int n=preview[i+k]+(c[k]*alpha+127)/255;
                    preview[i+k]=(BYTE)min(n,255);
                }
            }
        }
    } else { free(preview); preview=NULL; }
    redraw();
}
static void compare(bool enable) {
    if (enable==comparing || (enable && (cropping || !tm_adjusted(edit.adj)))) return;
    comparing=enable;
    // Opaque photos can switch pointers. Only transparency needs recompositing.
    if (photo.alpha) refresh(); else redraw();
}
static void theme(void) {
    DWORD light=1, size=sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme",RRF_RT_REG_DWORD,NULL,&light,&size);
    HIGHCONTRASTW hc={.cbSize=sizeof(hc)};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0);
    BOOL dark=!light && !(hc.dwFlags&HCF_HIGHCONTRASTON);
    DwmSetWindowAttribute(mainWindow,20,&dark,sizeof(dark));
    base=dark ? RGB(27,28,30):RGB(243,244,245);
    panel=dark ? RGB(38,39,41):GetSysColor(COLOR_WINDOW);
    textColor=dark ? RGB(245,245,246):GetSysColor(COLOR_WINDOWTEXT);
    muted=dark ? RGB(186,188,192):RGB(88,90,96);
    line=dark ? RGB(68,69,72):RGB(212,215,218);
    accent=dark ? RGB(24,101,171):RGB(5,91,163);
    if (hc.dwFlags&HCF_HIGHCONTRASTON) { base=panel; muted=line=textColor; accent=GetSysColor(COLOR_HIGHLIGHT); }
    if (baseBrush) DeleteObject(baseBrush);
    if (panelBrush) DeleteObject(panelBrush);
    baseBrush=CreateSolidBrush(base); panelBrush=CreateSolidBrush(panel);
    refresh();
    RedrawWindow(mainWindow,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN);
}

static HWND control(int id,const WCHAR *cls,const WCHAR *name,DWORD style) {
    HWND c=CreateWindowExW(0,cls,name,WS_CHILD|style,0,0,0,0,mainWindow,(HMENU)(INT_PTR)id,instance,NULL);
    SendMessageW(c,WM_SETFONT,(WPARAM)font,FALSE);
    ctrl[id]=c;
    if (isSlider(id)) SetWindowSubclass(c,sliderProc,id,0);
    return c;
}
static void button(int id,const WCHAR *title) {
    control(id,L"BUTTON",title,BS_OWNERDRAW|WS_TABSTOP);
}
static void editorControls(void) {
    button(UNDO,L"Undo"); button(REDO,L"Redo");
    button(CROP,L"Crop"); button(CANCEL_CROP,L"Cancel"); button(RESET,L"Reset all");
    for (int id=FIELD_W;id<=FIELD_H;id++) {
        HWND f=control(id,L"EDIT",L"",ES_CENTER|ES_NUMBER|ES_AUTOHSCROLL|WS_BORDER|WS_TABSTOP);
        SendMessageW(f,EM_SETLIMITTEXT,5,0);
    }
    control(SIZE_TEXT,L"STATIC",L"Resize",SS_LEFT);
    for (int i=0;i<N_ADJUST;i++) {
        control(LABEL+i,L"STATIC",names[i],SS_LEFT);
        HWND s=control(SLIDER+i,TRACKBAR_CLASSW,names[i],TBS_HORZ|TBS_NOTICKS|WS_TABSTOP);
        SendMessageW(s,TBM_SETRANGE,FALSE,MAKELONG(-100,100));
        control(VALUE+i,L"STATIC",L"0",SS_RIGHT);
    }
    button(MONO,L"Black and white");
    HWND fmt=control(FORMAT,L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_TABSTOP);
    SendMessageW(fmt,CB_ADDSTRING,0,(LPARAM)L"JPEG");
    SendMessageW(fmt,CB_ADDSTRING,0,(LPARAM)L"PNG  (lossless)");
    HWND q=control(QUALITY,TRACKBAR_CLASSW,L"JPEG quality",TBS_HORZ|TBS_NOTICKS|WS_TABSTOP);
    SendMessageW(q,TBM_SETRANGE,FALSE,MAKELONG(1,100));
    control(Q_VALUE,L"STATIC",L"85%",SS_RIGHT);
    button(SAVE,L"Save Copy...");
}
static void place(int id,int x,int y,int w,int h,bool visible) {
    if (visible) SetWindowPos(ctrl[id],NULL,x,y,px(w),px(h),SWP_NOZORDER|SWP_SHOWWINDOW|SWP_NOACTIVATE);
    else ShowWindow(ctrl[id],SW_HIDE);
}
static void layout(void) {
    bool has=photo.bytes!=NULL;
    rightEdge=width-(editing?px(294):0);
    place(OPEN,has?px(14):(width-px(148))/2,has?px(9):height/2+px(16),has?78:148,has?30:36,true);
    place(PREVIOUS,px(104),px(9),36,30,has);
    place(NEXT,px(144),px(9),36,30,has);
    place(MINUS,width-px(242),px(9),32,30,has);
    place(FIT,width-px(205),px(9),64,30,has);
    place(PLUS,width-px(136),px(9),32,30,has);
    place(EDIT_IMAGE,width-px(91),px(9),77,30,has);
    SetWindowTextW(ctrl[OPEN],has?L"Open":L"Open Image...");
    SetWindowTextW(ctrl[EDIT_IMAGE],editing?L"Done":L"Edit");
    if (!editing) {
        if (ctrl[CROP]) for (int i=CROP;i<LAST;i++) if (ctrl[i]) ShowWindow(ctrl[i],SW_HIDE);
        redraw(); return;
    }
    int x=rightEdge;
    place(CROP,x+px(18),px(65),120,30,true);
    place(UNDO,x+px(150),px(65),60,30,!cropping);
    place(REDO,x+px(216),px(65),60,30,!cropping);
    place(CANCEL_CROP,x+px(156),px(65),120,30,cropping);
    place(SIZE_TEXT,x+px(18),px(108),256,20,true);
    place(FIELD_W,x+px(18),px(133),99,24,true);
    place(FIELD_H,x+px(147),px(133),99,24,true);
    place(RESET,x+px(184),px(180),92,27,true);
    for (int i=0;i<N_ADJUST;i++) {
        int y=px(222+27*i);
        place(LABEL+i,x+px(18),y,82,22,true);
        place(SLIDER+i,x+px(99),y-px(2),141,24,true);
        place(VALUE+i,x+px(239),y,37,22,true);
    }
    place(MONO,x+px(18),px(443),258,30,true);
    place(FORMAT,x+px(104),px(496),172,120,true);
    place(QUALITY,x+px(91),px(535),141,24,true);
    place(Q_VALUE,x+px(233),px(537),43,22,true);
    place(SAVE,x+px(18),px(577),258,36,true);
    redraw();
}
static void number(int id,int val) {
    WCHAR str[22]; swprintf(str,22,L"%d",val);
    SetWindowTextW(ctrl[id],str);
}
static void showQuality(void) {
    WCHAR str[20]; swprintf(str,20,L"%d%%",quality);
    SetWindowTextW(ctrl[Q_VALUE],png?L"—":str);
    EnableWindow(ctrl[QUALITY],!png);
}
static void syncPanel(void) {
    if (!ctrl[CROP]) return;
    changing=true;
    SetWindowTextW(ctrl[CROP],cropping?L"Apply Crop":L"Crop");
    SetWindowTextW(ctrl[SIZE_TEXT],cropping?L"Drag to select an area":L"Resize · proportions linked");
    EnableWindow(ctrl[FIELD_W],!cropping); EnableWindow(ctrl[FIELD_H],!cropping);
    number(FIELD_W,cropping?selection.w:edit.outW);
    number(FIELD_H,cropping?selection.h:edit.outH);
    for (int i=0;i<N_ADJUST;i++) {
        SendMessageW(ctrl[SLIDER+i],TBM_SETPOS,TRUE,edit.adj.value[i]);
        number(VALUE+i,edit.adj.value[i]);
        EnableWindow(ctrl[SLIDER+i],!edit.adj.mono || i<VIBRANCE);
    }
    SendMessageW(ctrl[FORMAT],CB_SETCURSEL,png?1:0,0);
    SendMessageW(ctrl[QUALITY],TBM_SETPOS,TRUE,quality);
    InvalidateRect(ctrl[MONO],NULL,FALSE);
    showQuality(); changing=false; updateControls();
}
static void fit(void) { panX=panY=0; zoom=1; SetWindowTextW(ctrl[FIT],L"Fit"); redraw(); }
static void historyStep(int step) {
    TMState next;
    if (!photo.bytes || cropping || busy || !tm_history_step(&history,step,&next)) return;
    compare(false); SetFocus(mainWindow);
    if (memcmp(&edit.crop,&next.edit.crop,sizeof(TMRect))) fit();
    edit=next.edit; quality=next.quality; png=next.png;
    syncPanel(); refresh();
}
static void reset(bool newImage) {
    comparing=false;
    tm_init(&edit,photo.width,photo.height);
    cropping=false; png=photo.alpha; quality=TM_DEFAULT_QUALITY;
    if (newImage) tm_history_init(&history,state()); else record(0);
    fit(); syncPanel(); layout(); refresh();
}
static void toggleCrop(bool apply) {
    compare(false);
    if (!cropping) selection=edit.crop;
    else if (apply && memcmp(&selection,&edit.crop,sizeof(selection))) {
        tm_crop(&edit,selection); record(0);
    }
    cropping=!cropping;
    fit(); syncPanel(); layout(); SetFocus(mainWindow);
}
static void toggleEditor(void) {
    if (!ctrl[CROP]) editorControls();
    if (cropping) toggleCrop(true);
    editing=!editing;
    syncPanel(); layout(); SetFocus(mainWindow);
}
static bool discard(void) {
    if (busy) return false;
    if (!photo.bytes) return true;
    bool moved=cropping && memcmp(&selection,&edit.crop,sizeof(TMRect));
    if (!moved && !tm_dirty(&history,state())) return true;
    return MessageBoxW(mainWindow,L"Discard unsaved edits? Your original will stay unchanged.",
        L"TinyMage",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES;
}

static DWORD WINAPI work(void *param) {
    (void)param;
    HRESULT hr=CoInitializeEx(NULL,COINIT_MULTITHREADED);
    bool ok=false;
    if (SUCCEEDED(hr)) {
        if (saving) ok=savePhoto(source,pending,edit,png,quality);
        else if (direction) ok=readNeighbor(source,direction,max(1600,px(980)),pending,&incoming,&nextPosition,&nextTotal);
        else {
            clearFolder();
            ok=readPhoto(pending,max(1600,px(980)),&incoming);
        }
        CoUninitialize();
    }
    PostMessageW(mainWindow,saving?SAVED:LOADED,ok,0);
    return 0;
}
static void startJob(bool write) {
    compare(false);
    busy=true; saving=write;
    if (!direction) SetWindowTextW(mainWindow,write?L"Saving…  ·  TinyMage":L"Opening…  ·  TinyMage");
    // Keep receiving arrow repeats while decoding, with just one pending move.
    if (!direction || editing) EnableWindow(mainWindow,FALSE);
    HANDLE thread=CreateThread(NULL,0,work,NULL,0,NULL);
    if (thread) CloseHandle(thread);
    else PostMessageW(mainWindow,write?SAVED:LOADED,FALSE,0);
}
static const WCHAR *basenameW(const WCHAR *path) {
    const WCHAR *last=wcsrchr(path,L'\\');
    return last?last+1:path;
}
static void navigate(int step) {
    if (busy && direction) { queued=step; return; }
    if (!photo.bytes || cropping || !discard()) return;
    direction=step;
    nextTotal=-1; nextPosition=0;
    startJob(false);
}
static void openImage(const WCHAR *path) {
    if (!discard()) return;
    if (path) {
        DWORD len=GetFullPathNameW(path,MAX_PATH,pending,NULL);
        if (!len || len>=MAX_PATH) { error(L"Please choose a shorter file path."); return; }
    } else {
        pending[0]=0;
        OPENFILENAMEW picker={.lStructSize=sizeof(picker),.hwndOwner=mainWindow,.lpstrFile=pending,
            .nMaxFile=MAX_PATH,.lpstrFilter=L"Images\0*.jpg;*.jpeg;*.png;*.webp;*.bmp;*.gif;*.tif;*.tiff;*.ico;*.heic;*.heif;*.avif;*.jxr;*.dng;*.arw;*.cr2;*.cr3;*.nef\0All files\0*.*\0",
            .Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST};
        if (!GetOpenFileNameW(&picker)) return;
    }
    startJob(false);
}
static void saveCopy(void) {
    history.group=0;
    if (cropping) toggleCrop(true);
    if (!tm_output_ok(edit.outW,edit.outH)) {
        error(L"Enter positive dimensions up to 65,535 pixels per side and 100 megapixels total."); return;
    }
    WCHAR destDir[MAX_PATH]; wcscpy(destDir,source);
    WCHAR *slash=wcsrchr(destDir,L'\\');
    if (slash) slash[1]=0;
    wcsncpy(pending,basenameW(source),MAX_PATH-15);
    pending[MAX_PATH-15]=0;
    WCHAR *dot=wcsrchr(pending,L'.');
    if (dot) *dot=0;
    wcscat(pending,png?L"-edited.png":L"-edited.jpg");
    OPENFILENAMEW picker={.lStructSize=sizeof(picker),.hwndOwner=mainWindow,.lpstrFile=pending,
        .lpstrInitialDir=slash?destDir:NULL,.nMaxFile=MAX_PATH,.lpstrFilter=png?L"PNG\0*.png\0":L"JPEG\0*.jpg;*.jpeg\0",
        .lpstrDefExt=png?L"png":L"jpg",.Flags=OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_OVERWRITEPROMPT};
    if (GetSaveFileNameW(&picker)) startJob(true);
}
static void finish(UINT message,bool ok) {
    busy=false;
    if (!IsWindowEnabled(mainWindow)) EnableWindow(mainWindow,TRUE);
    if (message==LOADED && direction && nextTotal>=0) {
        position=nextPosition; total=nextTotal;
    }
    if (message==LOADED && ok) {
        if (!direction) position=total=0;
        free(photo.bytes); free(preview); preview=NULL;
        photo=incoming; incoming=(Photo){0};
        wcscpy(source,pending);
        editing=false; reset(true); SetFocus(mainWindow);
    } else if (message==SAVED && ok) history.saved=state();
    bool empty=direction && nextTotal>=0;
    int again=queued; queued=direction=0;
    if (empty && !ok) redraw();
    WCHAR title[MAX_PATH+32];
    swprintf(title,MAX_PATH+32,L"%ls%lsTinyMage",basenameW(source),*source?L"  ·  ":L"");
    SetWindowTextW(mainWindow,title);
    if (!ok && !empty) error(message==SAVED ? L"Could not save a copy. Choose a new name in a writable folder and check the image size.":
        L"Could not open this image. It may be damaged or need an additional Windows image codec.");
    if (ok && message==SAVED && ctrl[SAVE]) {
        SetWindowTextW(ctrl[SAVE],L"Saved"); SetTimer(mainWindow,1,1100,NULL);
    }
    if (ok && again) navigate(again);
}

static void caption(HDC dc,const WCHAR *title,RECT box,COLORREF color,UINT align) {
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,color);
    DrawTextW(dc,title,-1,&box,align|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
}
static void stroke(HDC dc,int x1,int y1,int x2,int y2,COLORREF color) {
    HPEN pen=CreatePen(PS_SOLID,1,color);
    HGDIOBJ old=SelectObject(dc,pen);
    MoveToEx(dc,x1,y1,NULL); LineTo(dc,x2,y2);
    SelectObject(dc,old); DeleteObject(pen);
}
static void drawButton(DRAWITEMSTRUCT *d) {
    HDC dc=d->hDC;
    bool highlight=d->CtlID==SAVE || (d->CtlID==OPEN && !photo.bytes) ||
        (d->CtlID==MONO && edit.adj.mono) || (d->CtlID==CROP && cropping);
    RECT box=d->rcItem;
    bool pressed=d->itemState&ODS_SELECTED;
    HBRUSH bg=CreateSolidBrush(pressed?line:highlight?accent:panel);
    HPEN border=CreatePen(PS_SOLID,1,highlight?accent:line);
    HGDIOBJ brush=SelectObject(dc,bg), pen=SelectObject(dc,border), old=SelectObject(dc,font);
    FillRect(dc,&box,panelBrush);
    RoundRect(dc,0,0,box.right,box.bottom,px(10),px(10));
    WCHAR title[60]; GetWindowTextW(d->hwndItem,title,60);
    caption(dc,title,box,d->itemState&ODS_DISABLED?muted:highlight&&!pressed?RGB(255,255,255):textColor,DT_CENTER);
    if (d->itemState&ODS_FOCUS) { InflateRect(&box,-3,-3); DrawFocusRect(dc,&box); }
    SelectObject(dc,old); SelectObject(dc,brush); SelectObject(dc,pen);
    DeleteObject(bg); DeleteObject(border);
}
static void drawCrop(HDC dc) {
    int x=picture.left+(int)round(selection.x*scale), y=picture.top+(int)round(selection.y*scale);
    int w=(int)round(selection.w*scale), h=(int)round(selection.h*scale);
    RECT r={x,y,x+w,y+h}, outer={x-1,y-1,x+w+1,y+h+1};
    HBRUSH white=GetStockObject(WHITE_BRUSH);
    FrameRect(dc,&outer,GetStockObject(BLACK_BRUSH)); FrameRect(dc,&r,white);
    for (int i=1;i<3;i++) {
        stroke(dc,x+w*i/3,y,x+w*i/3,y+h,RGB(245,245,245));
        stroke(dc,x,y+h*i/3,x+w,y+h*i/3,RGB(245,245,245));
    }
    for (int a=0;a<3;a++) for (int b=0;b<3;b++) {
        if (a==1 && b==1) continue;
        int cx=x+w*a/2, cy=y+h*b/2, m=px(4);
        RECT handle={cx-m,cy-m,cx+m,cy+m};
        FillRect(dc,&handle,white);
        FrameRect(dc,&handle,GetStockObject(BLACK_BRUSH));
    }
}
static void paint(HDC dc) {
    int top=px(48);
    RECT client={0,0,width,height};
    HGDIOBJ old=SelectObject(dc,font);
    if (!photo.bytes) {
        FillRect(dc,&client,panelBrush);
        int s=px(90);
        HICON icon=LoadImageW(instance,MAKEINTRESOURCEW(1),IMAGE_ICON,s,s,LR_SHARED);
        DrawIconEx(dc,(width-s)/2,height/2-s,icon,s,s,0,NULL,DI_NORMAL);
        RECT hint={0,height/2+px(62),width,height/2+px(88)};
        caption(dc,L"or drop an image here",hint,muted,DT_CENTER);
        SelectObject(dc,old); return;
    }
    RECT bar={0,0,width,top};
    FillRect(dc,&bar,panelBrush);
    WCHAR dims[60]; swprintf(dims,60,L"%d × %d px",edit.outW,edit.outH);
    if (total>0) swprintf(dims,60,L"%d × %d px  ·  %d of %d",edit.outW,edit.outH,position,total);
    caption(dc,comparing?L"Original colors":dims,(RECT){px(191),0,width-px(248),top},muted,DT_LEFT);
    stroke(dc,0,top-1,width,top-1,line);
    int x=rightEdge;
    if (editing) {
        RECT side={x,top,width,height};
        FillRect(dc,&side,panelBrush);
        stroke(dc,x,top,x,height,line);
        stroke(dc,x+px(18),px(170),width-px(18),px(170),line);
        stroke(dc,x+px(18),px(484),width-px(18),px(484),line);
        caption(dc,L"×",(RECT){x+px(117),px(133),x+px(147),px(157)},muted,DT_CENTER);
        caption(dc,L"px",(RECT){x+px(253),px(133),width,px(157)},muted,DT_LEFT);
        caption(dc,L"Adjust",(RECT){x+px(18),px(180),x+px(149),px(207)},textColor,DT_LEFT);
        caption(dc,L"Format",(RECT){x+px(18),px(496),x+px(98),px(520)},textColor,DT_LEFT);
        const WCHAR *hint=cropping?L"Arrows move the crop. Enter applies it.":
            !tm_output_ok(edit.outW,edit.outH)?L"Enter a valid size up to 100 megapixels":
            tm_adjusted(edit.adj)?L"Hold Space on the photo to compare":L"Double-click a slider to reset it";
        caption(dc,hint,(RECT){x+px(6),px(557),width-px(6),px(576)},muted,DT_CENTER);
        caption(dc,L"Quality",(RECT){x+px(18),px(534),x+px(87),px(558)},textColor,DT_LEFT);
    }
    TMRect r=cropping?(TMRect){0,0,photo.width,photo.height}:edit.crop;
    scale=fmin(1,fmin((x-px(24))/(double)r.w,(height-top-px(24))/(double)r.h))*zoom;
    int w=max(1,(int)round(r.w*scale)), h=max(1,(int)round(r.h*scale));
    int dx=max(0,(w-x)/2), dy=max(0,(h-height+top)/2);
    panX=bound(panX,-dx,dx); panY=bound(panY,-dy,dy);
    int l=(x-w)/2+panX, t=(height+top-h)/2+panY;
    picture=(RECT){l,t,l+w,t+h};
    // Paint only the uncovered strips. GDI can stretch the existing preview
    // directly into the window without keeping another screen-sized bitmap.
    int saved=SaveDC(dc);
    IntersectClipRect(dc,0,top,x,height);
    ExcludeClipRect(dc,l,t,l+w,t+h);
    RECT area={0,top,x,height};
    FillRect(dc,&area,baseBrush);
    RestoreDC(dc,saved);
    saved=SaveDC(dc);
    IntersectClipRect(dc,0,top,x,height);
    IntersectClipRect(dc,l,t,l+w,t+h);
    BITMAPINFO info={.bmiHeader={.biSize=sizeof(BITMAPINFOHEADER),.biWidth=photo.w,.biHeight=-photo.h,
        .biPlanes=1,.biBitCount=32,.biCompression=BI_RGB}};
    SetStretchBltMode(dc,HALFTONE); SetBrushOrgEx(dc,0,0,NULL);
    int sx=MulDiv(r.x,photo.w,photo.width),sy=MulDiv(r.y,photo.h,photo.height);
    int sw=max(1,MulDiv(r.w,photo.w,photo.width)),sh=max(1,MulDiv(r.h,photo.h,photo.height));
    sx=min(photo.w-sw,sx); sy=min(photo.h-sh,sy);
    StretchDIBits(dc,l,t,w,h,sx,sy,sw,sh,preview&&(!comparing||photo.alpha)?preview:photo.bytes,&info,DIB_RGB_COLORS,SRCCOPY);
    RestoreDC(dc,saved);
    if (cropping) drawCrop(dc);
    SelectObject(dc,old);
}
static void zoomAt(double factor,POINT p) {
    if (cropping || !photo.bytes) return;
    double previous=zoom;
    zoom=tm_zoom(zoom,factor);
    if (zoom==1) { fit(); return; }
    panX=zoom<1?0:(int)round(tm_pan(panX,p.x-rightEdge/2,zoom/previous));
    panY=zoom<1?0:(int)round(tm_pan(panY,p.y-(height+px(48))/2,zoom/previous));
    WCHAR percent[12]; swprintf(percent,12,L"%d%%",(int)round(zoom*100));
    SetWindowTextW(ctrl[FIT],percent);
    redraw();
}
static void setZoom(double factor) {
    zoomAt(factor,(POINT){rightEdge/2,(height+px(48))/2});
}
static void reveal(void) {
    HRESULT hr=CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);
    PIDLIST_ABSOLUTE item=ILCreateFromPathW(source);
    if (!item || FAILED(SHOpenFolderAndSelectItems(item,0,NULL,0))) error(L"Could not show this file in Explorer.");
    if (item) ILFree(item);
    if (SUCCEEDED(hr)) CoUninitialize();
}
static void command(int id,int event) {
    if (busy && direction && (id==PREVIOUS || id==NEXT)) queued=id==PREVIOUS?TM_PREVIOUS:TM_NEXT;
    if (busy || changing) return;
    if (id==OPEN) { openImage(NULL); return; }
    if (!photo.bytes) return;
    compare(false);
    switch(id) {
    case REVEAL: reveal(); break;
    case NEXT: navigate(TM_NEXT); break;
    case PREVIOUS: navigate(TM_PREVIOUS); break;
    case UNDO: historyStep(-1); break;
    case REDO: historyStep(1); break;
    case PLUS: setZoom(1.5); break;
    case MINUS: setZoom(1/1.5); break;
    case FIT: fit(); break;
    case EDIT_IMAGE: toggleEditor(); break;
    case RESET: reset(false); SetFocus(mainWindow); break;
    case CROP: if (!editing) toggleEditor(); toggleCrop(true); break;
    case CANCEL_CROP: if (cropping) toggleCrop(false); break;
    case MONO:
        edit.adj.mono=!edit.adj.mono; record(0); syncPanel(); refresh(); SetFocus(mainWindow); break;
    case FIELD_W: case FIELD_H:
        if (event==EN_KILLFOCUS) history.group=0;
        if (event==EN_CHANGE && !cropping) {
            BOOL valid=FALSE;
            int n=GetDlgItemInt(mainWindow,id,&valid,FALSE);
            if (!valid || n>65535 || n<1) n=0;
            changing=true;
            if (id==FIELD_W) {
                edit.outW=n; edit.outH=tm_linked(n,edit.crop.w,edit.crop.h);
                number(FIELD_H,edit.outH);
            } else {
                edit.outH=n; edit.outW=tm_linked(n,edit.crop.h,edit.crop.w);
                number(FIELD_W,edit.outW);
            }
            changing=false; record(id==FIELD_W?N_ADJUST+2:N_ADJUST+3); redraw();
        }
        break;
    case FORMAT:
        if (event==CBN_SELCHANGE) { png=SendMessageW(ctrl[FORMAT],CB_GETCURSEL,0,0)==1; record(0); showQuality(); }
        break;
    case SAVE: saveCopy(); break;
    }
}
static void contextMenu(POINT p) {
    if (busy) return;
    if (p.x==-1 && p.y==-1) {
        p=(POINT){rightEdge/2,height/2};
        ClientToScreen(mainWindow,&p);
    }
    HMENU menu=CreatePopupMenu();
    if (cropping) {
        AppendMenuW(menu,MF_STRING,CROP,L"Apply Crop\tEnter");
        AppendMenuW(menu,MF_STRING,CANCEL_CROP,L"Cancel Crop\tEsc");
    } else {
        if (photo.bytes) {
            AppendMenuW(menu,MF_STRING,PREVIOUS,L"Previous Image\t←");
            AppendMenuW(menu,MF_STRING,NEXT,L"Next Image\t→");
            AppendMenuW(menu,MF_STRING,FIT,L"Fit to Window\t0");
            AppendMenuW(menu,MF_SEPARATOR,0,NULL);
            AppendMenuW(menu,MF_STRING,EDIT_IMAGE,editing?L"Hide Editor\tCtrl+E":L"Edit Image\tCtrl+E");
            AppendMenuW(menu,MF_STRING,SAVE,L"Save Copy...\tCtrl+S");
            AppendMenuW(menu,MF_STRING,REVEAL,L"Show in Explorer\tCtrl+Shift+R");
            AppendMenuW(menu,MF_SEPARATOR,0,NULL);
        }
        AppendMenuW(menu,MF_STRING,OPEN,L"Open...\tCtrl+O");
    }
    int choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,mainWindow,NULL);
    DestroyMenu(menu);
    if (choice) command(choice,0);
}
static void moveSelection(POINT pt) {
    if (cropping) {
        selection=tm_drag(drag,(int)round((pt.x-picture.left)/scale),(int)round((pt.y-picture.top)/scale),
                          photo.width,photo.height);
        changing=true;
        number(FIELD_W,selection.w); number(FIELD_H,selection.h);
        changing=false;
    } else {
        panX+=pt.x-last.x; panY+=pt.y-last.y;
    }
    last=pt; redraw();
}
static LRESULT CALLBACK windowProc(HWND win,UINT msg,WPARAM wp,LPARAM lp) {
    POINT pt={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
    switch(msg) {
    case WM_CREATE:
        mainWindow=win;
        font=CreateFontW(-px(14),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        theme();
        button(PREVIOUS,L"←"); button(NEXT,L"→");
        button(OPEN,L"Open Image..."); button(MINUS,L"−"); button(FIT,L"Fit");
        button(PLUS,L"+"); button(EDIT_IMAGE,L"Edit");
        DragAcceptFiles(win,TRUE);
        return 0;
    case WM_SETTINGCHANGE: case WM_THEMECHANGED:
        if (mainWindow) theme();
        break;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *m=(MINMAXINFO *)lp;
        m->ptMinTrackSize=(POINT){px(600),px(674)};
        return 0;
    }
    case WM_SIZE:
        if (wp!=SIZE_MINIMIZED) { width=LOWORD(lp); height=HIWORD(lp); layout(); }
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc=BeginPaint(win,&ps); paint(dc); EndPaint(win,&ps); return 0;
    }
    case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT:
        SetBkColor((HDC)wp,panel); SetTextColor((HDC)wp,textColor);
        return (LRESULT)panelBrush;
    case WM_DRAWITEM:
        if (((DRAWITEMSTRUCT *)lp)->CtlType==ODT_BUTTON) { drawButton((DRAWITEMSTRUCT *)lp); return TRUE; }
        break;
    case WM_CONTEXTMENU: if ((HWND)wp==win) contextMenu(pt); return 0;
    case WM_COMMAND: command(LOWORD(wp),HIWORD(wp)); return 0;
    case WM_HSCROLL: {
        if (busy || !lp) break;
        int id=GetDlgCtrlID((HWND)lp);
        int n=(int)SendMessageW((HWND)lp,TBM_GETPOS,0,0);
        compare(false);
        if (id==QUALITY) { quality=n; showQuality(); record(N_ADJUST+1); }
        else if (id>=SLIDER && id<SLIDER+N_ADJUST) {
            int i=id-SLIDER;
            if (n!=edit.adj.value[i]) {
                edit.adj.value[i]=n; number(VALUE+i,n); record(i+1);
                // Coalesce mouse movement while keeping the controls responsive.
                if (LOWORD(wp)==TB_THUMBTRACK) {
                    if (!previewPending) previewPending=SetTimer(win,2,16,NULL)!=0;
                    if (!previewPending) refresh();
                } else { KillTimer(win,2); previewPending=false; refresh(); }
            }
        }
        return 0;
    }
    case WM_TIMER:
        KillTimer(win,wp);
        if (wp==1) SetWindowTextW(ctrl[SAVE],L"Save Copy...");
        if (wp==2) { previewPending=false; refresh(); }
        return 0;
    case WM_DROPFILES: {
        WCHAR name[MAX_PATH];
        HDROP drop=(HDROP)wp;
        bool ok=DragQueryFileW(drop,0,NULL,0)<MAX_PATH && DragQueryFileW(drop,0,name,MAX_PATH);
        DragFinish(drop);
        if (ok && !busy) openImage(name);
        return 0;
    }
    case WM_LBUTTONDOWN:
        if (busy) return 0;
        SetFocus(win);
        if (photo.bytes && PtInRect(&picture,pt) && (cropping || zoom>1)) {
            last=pt; dragging=true; SetCapture(win);
            if (cropping) drag=tm_begin(selection,(int)round((pt.x-picture.left)/scale),
                (int)round((pt.y-picture.top)/scale),(int)ceil(px(9)/scale),photo.width,photo.height);
        }
        return 0;
    case WM_LBUTTONDBLCLK:
        if (cropping) toggleCrop(true);
        else if (zoom!=1) fit(); else zoomAt(2,pt);
        return 0;
    case WM_MOUSEMOVE: if (dragging) moveSelection(pt); return 0;
    case WM_LBUTTONUP: if (dragging) ReleaseCapture(); return 0;
    case WM_CAPTURECHANGED: dragging=false; return 0;
    case WM_MOUSEWHEEL:
        ScreenToClient(win,&pt);
        if (pt.x<rightEdge && pt.y>=px(48)) zoomAt(GET_WHEEL_DELTA_WPARAM(wp)>0?1.2:1/1.2,pt);
        return 0;
    case WM_ACTIVATEAPP: if (!wp) { compare(false); queued=0; } break;
    case WM_SETCURSOR:
        if ((HWND)wp==win && LOWORD(lp)==HTCLIENT && photo.bytes && (zoom>1 || cropping)) {
            POINT cursor;
            GetCursorPos(&cursor); ScreenToClient(win,&cursor);
            if (cursor.x<rightEdge && cursor.y>=px(48) && PtInRect(&picture,cursor)) {
                SetCursor(LoadCursorW(NULL,cropping?IDC_CROSS:IDC_SIZEALL)); return TRUE;
            }
        }
        break;
    case LOADED: case SAVED: finish(msg,wp!=0); return 0;
    case WM_CLOSE: if (discard()) DestroyWindow(win); return 0;
    case WM_DESTROY:
        clearFolder(); free(photo.bytes); free(preview);
        DeleteObject(font); DeleteObject(baseBrush); DeleteObject(panelBrush);
        PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(win,msg,wp,lp);
}

static bool key(WPARAM key) {
    if (busy) {
        if (direction && (key==VK_LEFT || key==VK_RIGHT)) queued=key==VK_LEFT?TM_PREVIOUS:TM_NEXT;
        return true;
    }
    HWND focus=GetFocus();
    int id=focus==mainWindow ? 0:GetDlgCtrlID(focus);
    bool field=id==FIELD_W || id==FIELD_H;
    bool shift=(GetKeyState(VK_SHIFT)&0x8000)!=0;
    if (GetKeyState(VK_CONTROL)&0x8000) {
        switch (key) {
        case 'O': command(OPEN,0); break;
        case 'S': command(SAVE,0); break;
        case 'E': command(EDIT_IMAGE,0); break;
        case 'K': command(CROP,0); break;
        case 'R': command(shift?REVEAL:RESET,0); break;
        case 'Z':
            if (field && !shift && SendMessageW(focus,EM_CANUNDO,0,0)) return false;
            command(shift?REDO:UNDO,0); break;
        case 'Y': command(REDO,0); break;
        case '0': command(FIT,0); break;
        case VK_OEM_4: command(PREVIOUS,0); break;
        case VK_OEM_6: command(NEXT,0); break;
        case VK_ADD: case VK_OEM_PLUS: command(PLUS,0); break;
        case VK_SUBTRACT: case VK_OEM_MINUS: command(MINUS,0); break;
        default: return false;
        }
        return true;
    }
    if (key==VK_ESCAPE) {
        if (id==FORMAT && SendMessageW(focus,CB_GETDROPPEDSTATE,0,0)) return false;
        if (cropping) toggleCrop(false);
        else if (editing) toggleEditor(); else fit();
        return true;
    }
    if (field && key==VK_RETURN) { SetFocus(mainWindow); return true; }
    if (field || isSlider(id) || id==FORMAT) return false;
    if (cropping && key>=VK_LEFT && key<=VK_DOWN) {
        int step=shift?10:1;
        selection=tm_nudge(selection,key==VK_LEFT?-step:key==VK_RIGHT?step:0,
            key==VK_UP?-step:key==VK_DOWN?step:0,photo.width,photo.height);
        syncPanel(); redraw();
    } else if (key==VK_LEFT || key==VK_RIGHT || key==VK_HOME || key==VK_END) {
        navigate(key==VK_LEFT?TM_PREVIOUS:key==VK_RIGHT?TM_NEXT:key==VK_HOME?TM_FIRST:TM_LAST);
    } else if (key==VK_RETURN && cropping) toggleCrop(true);
    else if (key==VK_RETURN && focus==mainWindow && !photo.bytes) openImage(NULL);
    else if (key==VK_SPACE && focus==mainWindow && photo.bytes) compare(true);
    else if (key=='0') command(FIT,0);
    else if (key==VK_ADD || key==VK_OEM_PLUS) command(PLUS,0);
    else if (key==VK_SUBTRACT || key==VK_OEM_MINUS) command(MINUS,0);
    else return false;
    return true;
}
int WINAPI wWinMain(HINSTANCE app,HINSTANCE previous,LPWSTR args,int show) {
    (void)previous; (void)args;
    instance=app;
    HDC screen=GetDC(NULL); dpi=GetDeviceCaps(screen,LOGPIXELSX); ReleaseDC(NULL,screen);
    INITCOMMONCONTROLSEX ic={sizeof(ic),ICC_BAR_CLASSES|ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&ic);
    WNDCLASSW cls={.style=CS_DBLCLKS,.lpfnWndProc=windowProc,.hInstance=app,.lpszClassName=L"TinyMage.Viewer",
        .hCursor=LoadCursorW(NULL,IDC_ARROW),.hIcon=LoadIconW(app,MAKEINTRESOURCEW(1))};
    if (!RegisterClassW(&cls)) return 1;
    HWND win=CreateWindowExW(0,cls.lpszClassName,L"TinyMage",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        CW_USEDEFAULT,CW_USEDEFAULT,px(940),px(688),NULL,NULL,app,NULL);
    if (!win) return 1;
    ShowWindow(win,show); UpdateWindow(win);
    int argc=0; WCHAR **argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if (argv && argc>1) openImage(argv[1]);
    if (argv) LocalFree(argv);
    MSG msg;
    while (GetMessageW(&msg,NULL,0,0)>0) {
        if (msg.message==WM_KEYUP && msg.wParam==VK_SPACE && comparing) { compare(false); continue; }
        if (msg.message==WM_KEYDOWN && key(msg.wParam)) continue;
        if (msg.message==WM_KEYDOWN && msg.wParam==VK_TAB && IsDialogMessageW(win,&msg)) continue;
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    return 0;
}
