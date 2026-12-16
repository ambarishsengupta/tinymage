#import "Canvas.h"

@implementation Canvas {
    NSRect picture;
    NSPoint pan, last;
    CGFloat zoom;
    TMDrag drag;
    BOOL dragging, hovering, closedHand;
}
- (instancetype)initWithFrame:(NSRect)frame {
    if ((self=[super initWithFrame:frame])) {
        [self registerForDraggedTypes:@[NSPasteboardTypeFileURL]];
        zoom=1;
        self.accessibilityLabel=@"Image";
    }
    return self;
}
- (CGFloat)zoom { return zoom; }
- (BOOL)resignFirstResponder { [_owner compare:NO]; return [super resignFirstResponder]; }
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (void)setPhoto:(Photo *)p {
    _photo=p;
    self.needsDisplay=YES;
    [self.window invalidateCursorRectsForView:self];
}
- (void)resetCursorRects {
    if (_photo && cropping) [self addCursorRect:self.bounds cursor:NSCursor.crosshairCursor];
    else if (_photo && zoom>1) [self addCursorRect:self.bounds cursor:NSCursor.openHandCursor];
}
- (void)zoomChanged {
    [self.window invalidateCursorRectsForView:self];
    [_owner zoomChanged];
    self.needsDisplay=YES;
}
- (void)fit { zoom=1; pan=NSZeroPoint; [self zoomChanged]; }
- (void)zoomBy:(double)factor at:(NSPoint)point {
    if (cropping || !_photo) return;
    double before=zoom;
    zoom=tm_zoom(zoom,factor);
    pan.x=tm_pan(pan.x,point.x-NSMidX(self.bounds),zoom/before);
    pan.y=tm_pan(pan.y,point.y-NSMidY(self.bounds),zoom/before);
    if (zoom<=1) pan=NSZeroPoint;
    [self zoomChanged];
}
- (void)zoomBy:(double)factor {
    [self zoomBy:factor at:NSMakePoint(NSMidX(self.bounds),NSMidY(self.bounds))];
}
- (void)drawRect:(NSRect)dirty {
    NSRect b=self.bounds;
    [(_photo ? NSColor.controlBackgroundColor : NSColor.windowBackgroundColor) setFill];
    NSRectFill(dirty);
    if (hovering) {
        [NSColor.controlAccentColor setStroke];
        [NSBezierPath strokeRect:NSInsetRect(b,2,2)];
    }

    if (!_photo) return;
    TMRect r=cropping ? (TMRect){0,0,edit.width,edit.height} : edit.crop;
    double s=MIN((b.size.width-24)/r.w,(b.size.height-24)/r.h);
    s=MIN(s,1.0)*zoom;
    double w=r.w*s, h=r.h*s, dx=MAX(0,(w-b.size.width)/2), dy=MAX(0,(h-b.size.height)/2);
    pan.x=MIN(dx,MAX(-dx,pan.x)); pan.y=MIN(dy,MAX(-dy,pan.y));
    picture=NSMakeRect(NSMidX(b)-w/2+pan.x,NSMidY(b)-h/2+pan.y,w,h);
    CGContextRef ctx=NSGraphicsContext.currentContext.CGContext;
    CGContextSaveGState(ctx);
    CGContextClipToRect(ctx,picture);
    CGContextTranslateCTM(ctx,NSMinX(picture)-r.x*s,NSMinY(picture)+(edit.height-r.y)*s);
    CGContextScaleCTM(ctx,1,-1);
    CGContextSetInterpolationQuality(ctx,s>2 ? kCGInterpolationNone:kCGInterpolationLow);
    CGContextDrawImage(ctx,CGRectMake(0,0,edit.width*s,edit.height*s),_photo->image);
    CGContextRestoreGState(ctx);
    if (!cropping) return;

    NSRect cut=NSMakeRect(NSMinX(picture)+selection.x*s,NSMinY(picture)+selection.y*s,
                          selection.w*s,selection.h*s);
    NSBezierPath *shade=[NSBezierPath bezierPathWithRect:picture];
    [shade appendBezierPathWithRect:cut];
    shade.windingRule=NSWindingRuleEvenOdd;
    [[NSColor colorWithWhite:0 alpha:.55] setFill];
    [shade fill];
    [[NSColor colorWithWhite:1 alpha:.6] setStroke];
    for (int i=1;i<=2;i++) {
        double x=NSMinX(cut)+cut.size.width*i/3, y=NSMinY(cut)+cut.size.height*i/3;
        [NSBezierPath strokeLineFromPoint:NSMakePoint(x,NSMinY(cut)) toPoint:NSMakePoint(x,NSMaxY(cut))];
        [NSBezierPath strokeLineFromPoint:NSMakePoint(NSMinX(cut),y) toPoint:NSMakePoint(NSMaxX(cut),y)];
    }
    [NSColor.whiteColor setStroke]; [NSColor.whiteColor setFill];
    [NSBezierPath strokeRect:cut];
    for (int i=0;i<3;i++) for (int j=0;j<3;j++) {
        if (i==1 && j==1) continue;
        double x=NSMinX(cut)+cut.size.width*i/2, y=NSMinY(cut)+cut.size.height*j/2;
        NSRectFill(NSMakeRect(x-3,y-3,6,6));
    }
}
- (NSPoint)pixel:(NSPoint)p {
    return NSMakePoint(round((p.x-NSMinX(picture))*edit.width/picture.size.width),
                       round((p.y-NSMinY(picture))*edit.height/picture.size.height));
}
- (NSMenu *)menuForEvent:(NSEvent *)event { return [_owner imageMenu]; }
- (void)mouseDown:(NSEvent *)event {
    [self.window makeFirstResponder:self];
    last=[self convertPoint:event.locationInWindow fromView:nil];
    if (!_photo) return;
    if (cropping) {
        if (!NSPointInRect(last,picture)) return;
        if (event.clickCount==2) { [_owner toggleCrop:self]; return; }
        NSPoint p=[self pixel:last];
        drag=tm_begin(selection,p.x,p.y,ceil(9*edit.width/picture.size.width),edit.width,edit.height);
        dragging=YES;
    } else if (event.clickCount==2) {
        if (zoom!=1) [self fit]; else [self zoomBy:2 at:last];
    } else if (zoom>1) { [NSCursor.closedHandCursor push]; closedHand=YES; }
}
- (void)mouseDragged:(NSEvent *)event {
    NSPoint p=[self convertPoint:event.locationInWindow fromView:nil];
    if (cropping && dragging) {
        NSPoint xy=[self pixel:p];
        selection=tm_drag(drag,xy.x,xy.y,edit.width,edit.height);
        [_owner cropMoved];
    } else if (zoom>1) { pan.x+=p.x-last.x; pan.y+=p.y-last.y; }
    last=p;
    self.needsDisplay=YES;
}
- (void)mouseUp:(NSEvent *)event {
    if (closedHand) { [NSCursor pop]; closedHand=NO; }
    dragging=NO;
}
- (void)magnifyWithEvent:(NSEvent *)event {
    [self zoomBy:1+event.magnification at:[self convertPoint:event.locationInWindow fromView:nil]];
}
- (void)smartMagnifyWithEvent:(NSEvent *)event {
    if (zoom!=1) [self fit];
    else [self zoomBy:2 at:[self convertPoint:event.locationInWindow fromView:nil]];
}
- (void)scrollWheel:(NSEvent *)event {
    if (!event.hasPreciseScrollingDeltas || (event.modifierFlags & NSEventModifierFlagCommand)) {
        double delta=event.scrollingDeltaY;
        if (delta!=0) [self zoomBy:delta>0?1.2:1/1.2 at:[self convertPoint:event.locationInWindow fromView:nil]];
    } else if (zoom>1) {
        pan.x+=event.scrollingDeltaX; pan.y+=event.scrollingDeltaY;
        self.needsDisplay=YES;
    } else [super scrollWheel:event];
}
- (void)swipeWithEvent:(NSEvent *)event {
    if (!cropping && event.deltaX!=0) [_owner navigate:event.deltaX>0?TM_PREVIOUS:TM_NEXT];
}
- (void)keyDown:(NSEvent *)e {
    if (!_photo || (e.modifierFlags&(NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption))) {
        [super keyDown:e]; return;
    }
    int code=e.keyCode;
    if (cropping && (code==36 || code==76)) [_owner toggleCrop:self];
    else if (code==53) [_owner cancelOperation:self];
    else if (cropping && code>=123 && code<=126) {
        int step=(e.modifierFlags&NSEventModifierFlagShift) ? 10:1;
        selection=tm_nudge(selection,(code==124?step:code==123?-step:0),
            (code==125?step:code==126?-step:0),edit.width,edit.height);
        [_owner cropMoved]; self.needsDisplay=YES;
    } else if (!cropping && (code==123 || code==124 || code==115 || code==119)) {
        [_owner navigate:code==123?TM_PREVIOUS:code==124?TM_NEXT:code==115?TM_FIRST:TM_LAST];
    } else if (code==49) {
        if (!e.isARepeat) [_owner compare:YES];
    } else if ([e.characters isEqual:@"+"] || [e.characters isEqual:@"="]) [self zoomBy:1.5];
    else if ([e.characters isEqual:@"-"]) [self zoomBy:1/1.5];
    else if ([e.characters isEqual:@"0"]) [self fit];
    else [super keyDown:e];
}
- (void)keyUp:(NSEvent *)e {
    if (e.keyCode==49) [_owner compare:NO]; else [super keyUp:e];
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)info {
    hovering=YES; self.needsDisplay=YES;
    return NSDragOperationCopy;
}
- (void)draggingExited:(id<NSDraggingInfo>)info { hovering=NO; self.needsDisplay=YES; }
- (BOOL)performDragOperation:(id<NSDraggingInfo>)info {
    [self draggingExited:info];
    NSURL *url=[info.draggingPasteboard readObjectsForClasses:@[NSURL.class]
        options:@{NSPasteboardURLReadingFileURLsOnlyKey:@YES}].firstObject;
    if (url) [_owner loadFile:url];
    return url!=nil;
}
@end
