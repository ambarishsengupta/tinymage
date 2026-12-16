// Build-time vector artwork. The application only needs the small native icons.
#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>
static void fill(CGContextRef c, unsigned rgb) {
    CGContextSetRGBFillColor(c,(rgb>>16)/255.,((rgb>>8)&255)/255.,(rgb&255)/255.,1);
}
static NSData *art(int n) {
    CGColorSpaceRef space=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c=CGBitmapContextCreate(NULL,n,n,8,n*4,space,(CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(space);
    CGContextScaleCTM(c,n/128.,n/128.);
    CGPathRef path=CGPathCreateWithRoundedRect(CGRectMake(8,8,112,112),26,26,NULL);
    CGContextAddPath(c,path); CGContextClip(c);
    fill(c,0x183248); CGContextFillRect(c,CGRectMake(0,0,128,128));
    CGPathRelease(path);
    path=CGPathCreateWithRoundedRect(CGRectMake(16,16,96,96),19,19,NULL);
    CGContextAddPath(c,path); CGContextClip(c);
    fill(c,0xFFF3D9); CGContextFillRect(c,CGRectMake(0,0,128,128));
    fill(c,0xFF753B); CGContextFillEllipseInRect(c,CGRectMake(65,66,32,32));
    fill(c,0x4CB9A4);
    CGContextMoveToPoint(c,0,26); CGContextAddLineToPoint(c,39,73);
    CGContextAddQuadCurveToPoint(c,45,80,51,74); CGContextAddLineToPoint(c,125,0);
    CGContextAddLineToPoint(c,0,0); CGContextFillPath(c);
    fill(c,0x146F83);
    CGContextMoveToPoint(c,0,0); CGContextAddLineToPoint(c,93,62);
    CGContextAddQuadCurveToPoint(c,99,66,104,61); CGContextAddLineToPoint(c,128,37);
    CGContextAddLineToPoint(c,128,0); CGContextFillPath(c);
    fill(c,0x183248);
    CGContextMoveToPoint(c,0,0); CGContextAddLineToPoint(c,62,42);
    CGContextAddLineToPoint(c,110,0); CGContextFillPath(c);
    CGPathRelease(path);
    CGImageRef image=CGBitmapContextCreateImage(c);
    CGContextRelease(c);
    NSMutableData *data=[NSMutableData data];
    CGImageDestinationRef dest=CGImageDestinationCreateWithData((__bridge CFMutableDataRef)data,CFSTR("public.png"),1,NULL);
    CGImageDestinationAddImage(dest,image,NULL);
    if (!CGImageDestinationFinalize(dest)) abort();
    CFRelease(dest); CGImageRelease(image);
    return data;
}
int main(void) {
    @autoreleasepool {
        int sizes[]={16,32,64,128,256};
        const char *tags[]={"icp4","icp5","icp6","ic07","ic08"};
        NSMutableData *icns=[NSMutableData dataWithBytes:"icns\0\0\0\0" length:8];
        NSMutableData *ico=[NSMutableData dataWithLength:6+5*16];
        uint16_t header[]={0,1,5};
        memcpy(ico.mutableBytes,header,6);
        for(int i=0;i<5;i++) {
            NSData *png=art(sizes[i]);
            uint32_t len=CFSwapInt32HostToBig((uint32_t)png.length+8);
            [icns appendBytes:tags[i] length:4]; [icns appendBytes:&len length:4]; [icns appendData:png];
            uint32_t info[]={(sizes[i]&255)*257,0x00200001,(uint32_t)png.length,(uint32_t)ico.length};
            memcpy((uint8_t *)ico.mutableBytes+6+i*16,info,16); [ico appendData:png];
        }
        ((uint32_t *)icns.mutableBytes)[1]=CFSwapInt32HostToBig((uint32_t)icns.length);
        [icns writeToFile:@"assets/TinyMage.icns" atomically:YES];
        [ico writeToFile:@"assets/TinyMage.ico" atomically:YES];
    }
}
