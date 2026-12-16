#import "Image.h"
#include <unistd.h>
#include <sys/stat.h>
#include <zlib.h>

// Finder assigns .svg and .svgz to the same image viewer. Bound the size of
// the expanded document before passing it to AppKit's SVG renderer.
static NSImage *readSVGZ(NSURL *url) {
    gzFile file=gzopen(url.fileSystemRepresentation,"rb");
    if (!file) return nil;
    NSMutableData *data=[NSMutableData data];
    uint8_t chunk[16384];
    int n;
    while ((n=gzread(file,chunk,sizeof(chunk)))>0) {
        if (data.length+n>16*1024*1024) break;
        [data appendBytes:chunk length:n];
    }
    if (gzclose(file)!=Z_OK || n!=0 || !data.length) return nil;
    return [[NSImage alloc] initWithData:data];
}

// An Image I/O thumbnail honors EXIF orientation, including mirrored photos.
// Do not keep the decoder, file contents or a full-size pixel cache alive.
@implementation Photo
- (void)dealloc { CGImageRelease(image); }
+ (Photo *)readSVG:(NSURL *)url target:(int)target {
    NSImage *vector=[url.pathExtension.lowercaseString isEqual:@"svgz"] ?
        readSVGZ(url) : [[NSImage alloc] initWithContentsOfURL:url];
    NSSize dimensions=vector.size;
    if (!(dimensions.width>0 && dimensions.height>0 && dimensions.width<=1000000 && dimensions.height<=1000000))
        return nil;
    Photo *p=[Photo new];
    p->width=(int)ceil(dimensions.width);
    p->height=(int)ceil(dimensions.height);
    p->alpha=YES;
    int longest=MAX(p->width,p->height);
    int edge=target>0 ? tm_preview_edge(p->width,p->height,target) : -target;
    int w=tm_linked(edge,longest,p->width), h=tm_linked(edge,longest,p->height);
    if (!tm_output_ok(w,h)) return nil;
    CGColorSpaceRef space=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx=CGBitmapContextCreate(NULL,w,h,8,0,space,
        kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
    CGColorSpaceRelease(space);
    if (!ctx) return nil;
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext=[NSGraphicsContext graphicsContextWithCGContext:ctx flipped:NO];
    [vector drawInRect:NSMakeRect(0,0,w,h)];
    [NSGraphicsContext restoreGraphicsState];
    p->image=CGBitmapContextCreateImage(ctx);
    CGContextRelease(ctx);
    return p->image ? p : nil;
}

+ (Photo *)read:(NSURL *)url target:(int)target {
    NSString *ext=url.pathExtension.lowercaseString;
    if ([ext isEqual:@"svg"] || [ext isEqual:@"svgz"]) return [self readSVG:url target:target];
    NSDictionary *options = @{(id)kCGImageSourceShouldCache:@NO};
    CGImageSourceRef src=CGImageSourceCreateWithURL((__bridge CFURLRef)url,(__bridge CFDictionaryRef)options);
    if (!src) return nil;
    NSDictionary *info=CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(src,0,NULL));
    int w=[info[(id)kCGImagePropertyPixelWidth] intValue];
    int h=[info[(id)kCGImagePropertyPixelHeight] intValue];
    if (w<1 || h<1 || w>1000000 || h>1000000) { CFRelease(src); return nil; }
    int rotation=[info[(id)kCGImagePropertyOrientation] intValue];
    Photo *p=[Photo new];
    p->width=rotation>=5 ? h:w;
    p->height=rotation>=5 ? w:h;
    int limit=target>0 ? tm_preview_edge(w,h,target) : -target;
    NSDictionary *thumb=@{(id)kCGImageSourceCreateThumbnailFromImageAlways:@YES,
        (id)kCGImageSourceCreateThumbnailWithTransform:@YES,
        (id)kCGImageSourceShouldCacheImmediately:@YES,
        (id)kCGImageSourceThumbnailMaxPixelSize:@(limit)};
    if (target>0 && MAX(w,h)>=2*limit) {
        int factor=MAX(w,h)>=8*limit ? 8 : MAX(w,h)>=4*limit ? 4 : 2;
        NSMutableDictionary *scaled=[thumb mutableCopy];
        scaled[(id)kCGImageSourceSubsampleFactor]=@(factor);
        thumb=scaled;
    }
    p->image=CGImageSourceCreateThumbnailAtIndex(src,0,(__bridge CFDictionaryRef)thumb);
    CFRelease(src);
    if (!p->image) return nil;
    CGImageAlphaInfo a=CGImageGetAlphaInfo(p->image);
    p->alpha=[info[(id)kCGImagePropertyHasAlpha] boolValue] ||
        (a!=kCGImageAlphaNone && a!=kCGImageAlphaNoneSkipFirst && a!=kCGImageAlphaNoneSkipLast);
    return p;
}

static CGImageRef render(CGImageRef original, int w, int h, TMAdjust adj, BOOL flatten) {
    CGColorSpaceRef space=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx=CGBitmapContextCreate(NULL,w,h,8,0,space,
        kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
    CGColorSpaceRelease(space);
    if (!ctx) return NULL;
    CGRect bounds=CGRectMake(0,0,w,h);
    CGContextSetInterpolationQuality(ctx,kCGInterpolationHigh);
    CGContextDrawImage(ctx,bounds,original);
    tm_adjust(CGBitmapContextGetData(ctx),w,h,CGBitmapContextGetBytesPerRow(ctx),adj);
    if (flatten) {
        CGContextSetBlendMode(ctx,kCGBlendModeDestinationOver);
        CGContextSetRGBFillColor(ctx,1,1,1,1);
        CGContextFillRect(ctx,bounds);
    }
    CGImageRef output=CGBitmapContextCreateImage(ctx);
    CGContextRelease(ctx);
    return output;
}

- (Photo *)adjust:(TMAdjust)values {
    if (!tm_adjusted(values)) return self;
    Photo *p=[Photo new];
    p->width=width; p->height=height; p->alpha=alpha;
    p->image=render(image,(int)CGImageGetWidth(image),(int)CGImageGetHeight(image),values,NO);
    return p->image ? p : nil;
}
@end

BOOL savePhoto(NSURL *source, NSURL *dest, TMEdit edit, BOOL png, int quality) {
    struct stat from, to;
    if (!tm_output_ok(edit.outW,edit.outH) || stat(source.fileSystemRepresentation,&from) ||
        (!stat(dest.fileSystemRepresentation,&to) && from.st_dev==to.st_dev && from.st_ino==to.st_ino))
        return NO;
    int edge=tm_decode_edge(edit);
    double scale=(double)edge / MAX(edit.width,edit.height);
    if (scale*scale*edit.width*edit.height > 100000001.) return NO;
    CGImageRef output=NULL;
    @autoreleasepool {
        Photo *p=[Photo read:source target:-edge];
        if (!p || p->width!=edit.width || p->height!=edit.height) return NO;
        TMRect r=edit.crop;
        double sx=CGImageGetWidth(p->image)/(double)edit.width;
        double sy=CGImageGetHeight(p->image)/(double)edit.height;
        double x=round(r.x*sx), y=round(r.y*sy);
        CGRect region=CGRectMake(MIN(x,CGImageGetWidth(p->image)-1),MIN(y,CGImageGetHeight(p->image)-1),
            MAX(1,round((r.x+r.w)*sx)-x),MAX(1,round((r.y+r.h)*sy)-y));
        CGImageRef cut=CGImageCreateWithImageInRect(p->image,region);
        if (!cut) return NO;
        if (!tm_adjusted(edit.adj) && (png || !p->alpha) &&
            CGImageGetWidth(cut)==(size_t)edit.outW && CGImageGetHeight(cut)==(size_t)edit.outH)
            output=CGImageRetain(cut);
        else output=render(cut,edit.outW,edit.outH,edit.adj,!png);
        CGImageRelease(cut);
    }
    if (!output) return NO;
    NSURL *tmp=[dest.URLByDeletingLastPathComponent URLByAppendingPathComponent:NSUUID.UUID.UUIDString];
    CGImageDestinationRef writer=CGImageDestinationCreateWithURL((__bridge CFURLRef)tmp,
        (__bridge CFStringRef)(png?UTTypePNG.identifier:UTTypeJPEG.identifier),1,NULL);
    BOOL ok=NO;
    if (writer) {
        NSDictionary *options=png ? @{} : @{(id)kCGImageDestinationLossyCompressionQuality:@(quality/100.)};
        CGImageDestinationAddImage(writer,output,(__bridge CFDictionaryRef)options);
        ok=CGImageDestinationFinalize(writer);
        CFRelease(writer);
    }
    CGImageRelease(output);
    if (ok) ok=rename(tmp.fileSystemRepresentation,dest.fileSystemRepresentation)==0;
    if (!ok) unlink(tmp.fileSystemRepresentation);
    return ok;
}
