#import "Image.h"

// Access only from the serial image queue. The cache contains names, never thumbnails.
@interface Folder : NSObject
- (Photo *)neighborOf:(NSURL *)file direction:(int)direction target:(int)edge
                found:(NSURL *__strong *)result index:(int *)index count:(int *)count;
@end
