#include "image.h"
#include <wincodec.h>
#include <objbase.h>
#include <oleauto.h>
#include <stdlib.h>
#include <math.h>

#define RELEASE(obj) do { if (obj) (obj)->lpVtbl->Release(obj); } while (0)
#define TRY(expr) do { if (FAILED(expr)) goto done; } while (0)

static bool factoryForThread(IWICImagingFactory **out) {
    return SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory,NULL,CLSCTX_INPROC_SERVER,
        &IID_IWICImagingFactory,(void **)out));
}

static int orientation(IWICBitmapFrameDecode *frame) {
    IWICMetadataQueryReader *reader=NULL;
    if (FAILED(IWICBitmapFrameDecode_GetMetadataQueryReader(frame,&reader))) return 1;
    const WCHAR *keys[]={L"/app1/ifd/{ushort=274}",L"/ifd/{ushort=274}"};
    int orient=1;
    for (int i=0;i<2;i++) {
        PROPVARIANT v={0};
        if (SUCCEEDED(IWICMetadataQueryReader_GetMetadataByName(reader,keys[i],&v))) {
            if (v.vt==VT_UI2 && v.uiVal>=1 && v.uiVal<=8) orient=v.uiVal;
            PropVariantClear(&v);
            break;
        }
    }
    RELEASE(reader);
    return orient;
}

// WIC is tried first. For machines without a WebP codec, map the compressed
// file read-only and decode at preview size straight into the destination.
static bool webp(const WCHAR *path, int target, Photo *p) {
    bool ok=false;
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    if (file==INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size;
    HANDLE mapping=NULL;
    const BYTE *data=NULL;
    if (!GetFileSizeEx(file,&size) || size.QuadPart<12 || size.QuadPart>0xffffffff) goto done;
    mapping=CreateFileMappingW(file,NULL,PAGE_READONLY,0,0,NULL);
    if (!mapping || !(data=MapViewOfFile(mapping,FILE_MAP_READ,0,0,0))) goto done;
    ok=decodeWebP(data,(size_t)size.QuadPart,target,p);
done:
    if (data) UnmapViewOfFile(data);
    if (mapping) CloseHandle(mapping);
    CloseHandle(file);
    return ok;
}

static bool decode(const WCHAR *path, int target, const TMEdit *edit, Photo *p) {
    IWICImagingFactory *factory=NULL;
    IWICBitmapDecoder *decoder=NULL;
    IWICBitmapFrameDecode *frame=NULL;
    IWICBitmapFlipRotator *rotator=NULL;
    IWICBitmapClipper *clipper=NULL;
    IWICBitmapScaler *scaler=NULL;
    IWICFormatConverter *converter=NULL;
    IWICBitmap *fallback=NULL;
    IWICBitmapSource *src=NULL;
    Photo raw={0};
    UINT w=0,h=0;
    bool ok=false;
    *p=(Photo){0};
    if (!factoryForThread(&factory)) return false;
    if (SUCCEEDED(IWICImagingFactory_CreateDecoderFromFilename(factory,path,NULL,GENERIC_READ,
            WICDecodeMetadataCacheOnDemand,&decoder)) &&
        SUCCEEDED(IWICBitmapDecoder_GetFrame(decoder,0,&frame))) {
        TRY(IWICBitmapFrameDecode_GetSize(frame,&w,&h));
        if (!w || !h || w>1000000 || h>1000000) goto done;
        int o=orientation(frame);
        src=(IWICBitmapSource *)frame;
        if (o!=1) {
            static const WICBitmapTransformOptions transform[]={
                0,0,WICBitmapTransformFlipHorizontal,WICBitmapTransformRotate180,
                WICBitmapTransformFlipVertical,WICBitmapTransformRotate90|WICBitmapTransformFlipHorizontal,
                WICBitmapTransformRotate90,WICBitmapTransformRotate90|WICBitmapTransformFlipVertical,
                WICBitmapTransformRotate270};
            TRY(IWICImagingFactory_CreateBitmapFlipRotator(factory,&rotator));
            TRY(IWICBitmapFlipRotator_Initialize(rotator,src,transform[o]));
            src=(IWICBitmapSource *)rotator;
            TRY(IWICBitmapSource_GetSize(src,&w,&h));
        }
        p->width=(int)w; p->height=(int)h;
    } else {
        if (!webp(path,edit ? -tm_decode_edge(*edit):target,&raw)) goto done;
        if (!edit) { *p=raw; raw.bytes=NULL; ok=true; goto done; }
        w=raw.w; h=raw.h;
        p->width=raw.width; p->height=raw.height;
        TRY(IWICImagingFactory_CreateBitmapFromMemory(factory,w,h,&GUID_WICPixelFormat32bppPBGRA,
            w*4,w*h*4,raw.bytes,&fallback));
        src=(IWICBitmapSource *)fallback;
    }
    if (edit) {
        if (edit->width!=p->width || edit->height!=p->height) goto done;
        TMRect r=edit->crop;
        WICRect area={MulDiv(r.x,w,p->width),MulDiv(r.y,h,p->height),
            max(1,MulDiv(r.w,w,p->width)),max(1,MulDiv(r.h,h,p->height))};
        area.X=min(area.X,(int)w-area.Width); area.Y=min(area.Y,(int)h-area.Height);
        if (area.Width!=(int)w || area.Height!=(int)h) {
            TRY(IWICImagingFactory_CreateBitmapClipper(factory,&clipper));
            TRY(IWICBitmapClipper_Initialize(clipper,src,&area));
            src=(IWICBitmapSource *)clipper;
            w=area.Width; h=area.Height;
        }
        p->w=edit->outW; p->h=edit->outH;
    } else {
        int edge=tm_preview_edge(w,h,target);
        p->w=tm_linked(edge,max(w,h),w); p->h=tm_linked(edge,max(w,h),h);
    }
    if (!tm_output_ok(p->w,p->h)) goto done;
    if ((int)w!=p->w || (int)h!=p->h) {
        TRY(IWICImagingFactory_CreateBitmapScaler(factory,&scaler));
        TRY(IWICBitmapScaler_Initialize(scaler,src,p->w,p->h,WICBitmapInterpolationModeFant));
        src=(IWICBitmapSource *)scaler;
    }
    TRY(IWICImagingFactory_CreateFormatConverter(factory,&converter));
    TRY(IWICFormatConverter_Initialize(converter,src,&GUID_WICPixelFormat32bppPBGRA,
        WICBitmapDitherTypeNone,NULL,0,WICBitmapPaletteTypeCustom));
    p->bytes=malloc(4*(size_t)p->w*p->h);
    if (!p->bytes) goto done;
    TRY(IWICFormatConverter_CopyPixels(converter,NULL,p->w*4,p->w*p->h*4,p->bytes));
    ok=true;
done:
    RELEASE(converter); RELEASE(scaler); RELEASE(clipper); RELEASE(rotator);
    RELEASE(frame); RELEASE(decoder); RELEASE(fallback); RELEASE(factory);
    free(raw.bytes);
    if (!ok) { free(p->bytes); p->bytes=NULL; }
    return ok;
}
bool readPhoto(const WCHAR *path, int target, Photo *p) {
    if (!decode(path,target,NULL,p)) return false;
    for (int i=3;i<p->w*p->h*4;i+=4) {
        if (p->bytes[i]!=255) { p->alpha=true; break; }
    }
    return true;
}

static bool encode(const WCHAR *path, Photo p, bool png, int quality) {
    IWICImagingFactory *factory=NULL;
    IWICStream *stream=NULL;
    IWICBitmapEncoder *encoder=NULL;
    IWICBitmapFrameEncode *frame=NULL;
    IPropertyBag2 *props=NULL;
    bool ok=false;
    if (!factoryForThread(&factory)) return false;
    TRY(IWICImagingFactory_CreateStream(factory,&stream));
    TRY(IWICStream_InitializeFromFilename(stream,path,GENERIC_WRITE));
    TRY(IWICImagingFactory_CreateEncoder(factory,png?&GUID_ContainerFormatPng:&GUID_ContainerFormatJpeg,NULL,&encoder));
    TRY(IWICBitmapEncoder_Initialize(encoder,(IStream *)stream,WICBitmapEncoderNoCache));
    TRY(IWICBitmapEncoder_CreateNewFrame(encoder,&frame,&props));
    if (!png) {
        PROPBAG2 option={.pstrName=L"ImageQuality"};
        VARIANT v={0}; v.vt=VT_R4; v.fltVal=quality/100.f;
        if (!props) goto done;
        TRY(IPropertyBag2_Write(props,1,&option,&v));
    }
    TRY(IWICBitmapFrameEncode_Initialize(frame,props));
    TRY(IWICBitmapFrameEncode_SetSize(frame,p.w,p.h));
    GUID fmt=png ? GUID_WICPixelFormat32bppBGRA:GUID_WICPixelFormat24bppBGR;
    GUID accepted=fmt;
    TRY(IWICBitmapFrameEncode_SetPixelFormat(frame,&accepted));
    if (!IsEqualGUID(&fmt,&accepted)) goto done;
    // Convert in place, either to straight-alpha PNG or white-backed JPEG.
    int bpp=png ? 4:3;
    for (int i=0;i<p.w*p.h;i++) {
        BYTE *in=p.bytes+4*i, *out=p.bytes+bpp*i;
        int a=in[3];
        for (int k=0;k<3;k++) {
            int n=png ? (a ? (in[k]*255+a/2)/a:0) : in[k]+255-a;
            out[k]=(BYTE)min(n,255);
        }
    }
    TRY(IWICBitmapFrameEncode_WritePixels(frame,p.h,p.w*bpp,p.w*p.h*bpp,p.bytes));
    TRY(IWICBitmapFrameEncode_Commit(frame));
    TRY(IWICBitmapEncoder_Commit(encoder));
    ok=true;
done:
    RELEASE(props); RELEASE(frame); RELEASE(encoder); RELEASE(stream); RELEASE(factory);
    return ok;
}
static bool sameFile(const WCHAR *a, const WCHAR *b) {
    if (!_wcsicmp(a,b)) return true;
    DWORD share=FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE;
    HANDLE dest=CreateFileW(b,0,share,NULL,OPEN_EXISTING,0,NULL);
    if (dest==INVALID_HANDLE_VALUE) return false;
    HANDLE source=CreateFileW(a,0,share,NULL,OPEN_EXISTING,0,NULL);
    BY_HANDLE_FILE_INFORMATION x, y;
    bool same=source!=INVALID_HANDLE_VALUE && GetFileInformationByHandle(source,&x) &&
        GetFileInformationByHandle(dest,&y) && x.dwVolumeSerialNumber==y.dwVolumeSerialNumber &&
        x.nFileIndexHigh==y.nFileIndexHigh && x.nFileIndexLow==y.nFileIndexLow;
    if (source!=INVALID_HANDLE_VALUE) CloseHandle(source);
    CloseHandle(dest);
    return same;
}

bool savePhoto(const WCHAR *path, const WCHAR *dest, TMEdit edit, bool png, int quality) {
    if (!tm_output_ok(edit.outW,edit.outH) || sameFile(path,dest)) return false;
    WCHAR dir[MAX_PATH], temp[MAX_PATH];
    if (wcslen(dest)>=MAX_PATH) return false;
    wcscpy(dir,dest);
    WCHAR *slash=wcsrchr(dir,L'\\');
    if (!slash) return false;
    slash[1]=0;
    Photo p;
    if (!decode(path,0,&edit,&p)) return false;
    tm_adjust(p.bytes,p.w,p.h,p.w*4,edit.adj);
    bool ok=false;
    if (GetTempFileNameW(dir,L"tmg",0,temp)) {
        ok=encode(temp,p,png,quality) && MoveFileExW(temp,dest,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
        if (!ok) DeleteFileW(temp);
    }
    free(p.bytes);
    return ok;
}
