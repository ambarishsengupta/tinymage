#import "Image.h"
@protocol CanvasDelegate
- (void)loadFile:(NSURL *)file;
- (void)cropMoved;
- (void)navigate:(int)direction;
- (void)zoomChanged;
- (void)compare:(BOOL)show;
- (NSMenu *)imageMenu;
- (void)toggleCrop:(id)sender;
- (void)cancelOperation:(id)sender;
@end

@interface Canvas : NSView <NSDraggingDestination> {
@public
    TMEdit edit;
    BOOL cropping;
    TMRect selection;
}
@property(nonatomic,weak) id<CanvasDelegate> owner;
@property(nonatomic,strong) Photo *photo;
@property(nonatomic,readonly) CGFloat zoom;
- (void)fit;
- (void)zoomBy:(double)factor;
@end
