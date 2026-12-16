#import "../mac/Image.h"
#include <assert.h>
#include <zlib.h>
static NSURL *path(NSString *name) {
    return [NSURL fileURLWithPath:[@"build/" stringByAppendingString:name]];
}
static void fixture(NSString *name, CFStringRef type, int w, int h, int orientation, BOOL alpha) {
    CGColorSpaceRef space=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx=CGBitmapContextCreate(NULL,w,h,8,0,space,(CGBitmapInfo)(alpha?kCGImageAlphaPremultipliedLast:kCGImageAlphaNoneSkipLast));
    CGColorSpaceRelease(space);
    CGContextSetRGBFillColor(ctx,.85,.16,.09,alpha?.6:1);
    CGContextFillRect(ctx,CGRectMake(0,h/2,w,h/2));
    CGContextSetRGBFillColor(ctx,.1,.45,.92,1);
    CGContextFillRect(ctx,CGRectMake(0,0,w,h/2));
    for (int i=0;i<500;i++) {
        CGContextSetRGBFillColor(ctx,.2+(i%10)*.07,.4,.3+(i%14)*.05,1);
        CGContextFillEllipseInRect(ctx,CGRectMake(w/2+(i*251)%(w/2),(i*79)%h,27,25));
    }
    CGImageRef image=CGBitmapContextCreateImage(ctx);
    CGImageDestinationRef d=CGImageDestinationCreateWithURL((__bridge CFURLRef)path(name),type,1,NULL);
    assert(d);
    NSDictionary *options=@{(id)kCGImagePropertyOrientation:@(orientation)};
    CGImageDestinationAddImage(d,image,(__bridge CFDictionaryRef)options);
    assert(CGImageDestinationFinalize(d));
    CFRelease(d); CGImageRelease(image); CGContextRelease(ctx);
}
static void pixel(Photo *p,uint8_t *rgb) {
    CGImageRef region=CGImageCreateWithImageInRect(p->image,CGRectMake(0,0,1,1));
    CGColorSpaceRef space=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx=CGBitmapContextCreate(rgb,1,1,8,4,space,(CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGContextSetBlendMode(ctx,kCGBlendModeCopy);
    CGContextDrawImage(ctx,CGRectMake(0,0,1,1),region);
    CGContextRelease(ctx); CGColorSpaceRelease(space); CGImageRelease(region);
}
int main(void) {
    @autoreleasepool {
        fixture(@"photo.jpg",CFSTR("public.jpeg"),6000,4000,1,NO);
        fixture(@"rotated.jpg",CFSTR("public.jpeg"),300,200,6,NO);
        fixture(@"alpha.png",CFSTR("public.png"),800,600,1,YES);
        NSArray *extras=@[@"public.tiff",@"com.microsoft.bmp",@"com.compuserve.gif"];
        for (NSString *name in extras) {
            fixture(name,(__bridge CFStringRef)name,640,480,1,NO);
            Photo *probe=[Photo read:path(name) target:320];
            assert(probe && probe->width==640 && probe->height==480);
        }
        Photo *p=[Photo read:path(@"photo.jpg") target:1800];
        assert(p && p->width==6000 && p->height==4000 && CGImageGetWidth(p->image)==1800);
        Photo *r=[Photo read:path(@"rotated.jpg") target:800];
        assert(r && r->width==200 && r->height==300 && CGImageGetHeight(r->image)==300);
        uint8_t c[4]={0};
        pixel(r,c); assert(c[2]>c[0]);
        TMEdit e; tm_init(&e,800,600); tm_crop(&e,(TMRect){10,10,200,200});
        e.outW=e.outH=100;
        assert(!savePhoto(path(@"alpha.png"),path(@"alpha.png"),e,YES,85));
        assert(savePhoto(path(@"alpha.png"),path(@"copy.png"),e,YES,85));
        Photo *copy=[Photo read:path(@"copy.png") target:500];
        assert(copy && copy->width==100 && copy->height==100);
        pixel(copy,c); assert(c[0]>c[2] && abs(c[3]-153)<=1);
        e.adj.mono=YES;
        assert(savePhoto(path(@"alpha.png"),path(@"mono.png"),e,YES,85));
        pixel([Photo read:path(@"mono.png") target:500],c);
        assert(c[0]==c[1] && c[0]==c[2] && c[3]>150);
        tm_init(&e,800,600); tm_crop(&e,(TMRect){30,390,128,72});
        assert(savePhoto(path(@"alpha.png"),path(@"bottom.png"),e,YES,90));
        Photo *bottom=[Photo read:path(@"bottom.png") target:500];
        assert(bottom && bottom->width==128 && bottom->height==72);
        pixel(bottom,c); assert(c[2]>c[0] && c[3]==255);
        tm_init(&e,6000,4000); e.outW=900; e.outH=600;
        assert(savePhoto(path(@"photo.jpg"),path(@"low.jpg"),e,NO,10));
        assert(savePhoto(path(@"photo.jpg"),path(@"high.jpg"),e,NO,98));
        assert([NSData dataWithContentsOfURL:path(@"low.jpg")].length<[NSData dataWithContentsOfURL:path(@"high.jpg")].length);
        assert(![Photo read:path(@"missing.png") target:1600]);
        if ([NSFileManager.defaultManager fileExistsAtPath:@"build/sample.webp"]) {
            Photo *webp=[Photo read:path(@"sample.webp") target:1600];
            assert(webp && webp->width==800 && webp->height==600);
            tm_init(&e,800,600);
            assert(savePhoto(path(@"sample.webp"),path(@"webp.png"),e,YES,85));
            puts("WebP read and export passed");
        }
        [@"<svg xmlns='http://www.w3.org/2000/svg' width='400' height='200'><rect fill='red' width='400' height='200'/></svg>"
            writeToURL:path(@"vector.svg") atomically:YES encoding:NSUTF8StringEncoding error:NULL];
        Photo *vector=[Photo read:path(@"vector.svg") target:100];
        assert(vector && vector->width==400 && CGImageGetWidth(vector->image)==100);
        pixel(vector,c); assert(c[0]>245 && c[1]<5 && c[3]==255);
        tm_init(&e,400,200);
        assert(savePhoto(path(@"vector.svg"),path(@"svg.png"),e,YES,90));
        NSData *svg=[NSData dataWithContentsOfURL:path(@"vector.svg")];
        NSURL *compressed=path(@"vector.SVGZ");
        gzFile gz=gzopen(compressed.fileSystemRepresentation,"wb");
        assert(gz && gzwrite(gz,svg.bytes,(unsigned)svg.length)==(int)svg.length);
        assert(gzclose(gz)==Z_OK);
        Photo *svgz=[Photo read:compressed target:100];
        assert(svgz && svgz->width==400 && svgz->height==200 && CGImageGetWidth(svgz->image)==100);
        pixel(svgz,c); assert(c[0]>245 && c[1]<5 && c[3]==255);
        assert(savePhoto(compressed,path(@"svgz.png"),e,YES,90));
        NSMutableData *damaged=[NSMutableData dataWithContentsOfURL:compressed];
        damaged.length-=4;
        assert([damaged writeToURL:compressed atomically:YES]);
        assert(![Photo read:compressed target:100]);
        // Case-insensitive filesystems and aliases must not replace the source.
        NSURL *alias=path(@"linked.png");
        if ([NSFileManager.defaultManager linkItemAtURL:path(@"alpha.png") toURL:alias error:NULL]) {
            tm_init(&e,800,600);
            assert(!savePhoto(path(@"alpha.png"),alias,e,YES,80));
            [NSFileManager.defaultManager removeItemAtURL:alias error:NULL];
        }
        puts("Mac image tests passed");
    }
}
