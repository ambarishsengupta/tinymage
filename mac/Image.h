#import <Cocoa/Cocoa.h>
#import <ImageIO/ImageIO.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "../core/tiny.h"

@interface Photo : NSObject {
@public
    CGImageRef image;
    int width, height;
    BOOL alpha;
}
+ (Photo *)read:(NSURL *)url target:(int)target;
- (Photo *)adjust:(TMAdjust)values;
@end
BOOL savePhoto(NSURL *source, NSURL *dest, TMEdit edit, BOOL png, int quality);
