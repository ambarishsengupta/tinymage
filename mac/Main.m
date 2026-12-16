#import "Canvas.h"
#import "Folder.h"
#ifdef TM_TEST
#import <mach/mach.h>
#endif

// Keep native keyboard handling and accessibility, with a plain bipolar track.
@interface ToneCell : NSSliderCell
@end
@implementation ToneCell
- (void)drawBarInside:(NSRect)r flipped:(BOOL)flipped {
    CGFloat middle=NSMidY(r), left=NSMinX(r), right=NSMaxX(r);
    NSRect track=NSMakeRect(left,middle-2,right-left,4);
    [NSColor.quaternaryLabelColor setFill];
    [[NSBezierPath bezierPathWithRoundedRect:track xRadius:2 yRadius:2] fill];
    if (!self.enabled) return;
    CGFloat origin=self.minValue<0?NSMidX(r):left;
    CGFloat point=NSMidX([self knobRectFlipped:flipped]);
    [NSColor.controlAccentColor setFill];
    NSRectFill(NSMakeRect(MIN(origin,point),middle-2,fabs(point-origin),4));
}
- (void)drawKnob:(NSRect)r {
    NSRect circle=NSMakeRect(NSMidX(r)-6.5,NSMidY(r)-6.5,13,13);
    NSBezierPath *p=[NSBezierPath bezierPathWithOvalInRect:circle];
    [(self.enabled?NSColor.controlAccentColor:NSColor.disabledControlTextColor) setFill];
    [p fill];
}
@end
@protocol GestureOwner <CanvasDelegate>
- (void)endGesture;
- (void)focusCanvas;
@end

@interface ResetSlider : NSSlider
@property(nonatomic,weak) id<GestureOwner> owner;
@end
@implementation ResetSlider
- (void)resetValue {
    self.intValue=self.minValue<0?0:TM_DEFAULT_QUALITY;
    [self sendAction:self.action to:self.target];
}
- (void)mouseDown:(NSEvent *)e {
    if (!self.enabled) return;
    if (e.clickCount==1) [_owner endGesture];
    if (e.clickCount==2 || (e.modifierFlags&NSEventModifierFlagOption)) [self resetValue];
    else [super mouseDown:e];
    [_owner focusCanvas];
}
- (void)keyDown:(NSEvent *)e {
    [_owner endGesture];
    if (e.keyCode==51 || e.keyCode==117) [self resetValue];
    else if (e.keyCode>=123 && e.keyCode<=126) {
        int step=(e.modifierFlags&NSEventModifierFlagShift)?10:1;
        int n=self.intValue+(e.keyCode==123 || e.keyCode==125 ? -step:step);
        self.intValue=MAX(self.minValue,MIN(self.maxValue,n));
        [self sendAction:self.action to:self.target];
    } else [super keyDown:e];
}
@end

static NSSlider *slider(id<GestureOwner> owner, SEL action, int min, int value) {
    ResetSlider *s=[[ResetSlider alloc] initWithFrame:NSMakeRect(0,0,128,20)];
    s.owner=owner;
    s.toolTip=min<0?@"Double-click to reset to zero. Shift + arrow changes by 10.":@"Double-click to restore 85% quality.";
    s.cell=[ToneCell new]; s.target=owner; s.action=action;
    s.minValue=min; s.maxValue=100; s.intValue=value; s.continuous=YES;
    return s;
}

@interface Inspector : NSView
@end
@implementation Inspector
- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)r {
    [NSColor.windowBackgroundColor setFill]; NSRectFill(r);
    [NSColor.separatorColor setFill];
    NSRectFill(NSMakeRect(0,0,1,self.bounds.size.height));
    for (int i=0;i<2;i++) NSRectFill(NSMakeRect(18,i?392:111,248,1));
}
@end

static NSTextField *label(NSView *parent, NSString *title, NSRect r, int size, BOOL bold) {
    NSTextField *f=[NSTextField labelWithString:title];
    f.frame=r;
    f.font=[NSFont systemFontOfSize:size weight:bold?NSFontWeightSemibold:NSFontWeightRegular];
    f.lineBreakMode=NSLineBreakByTruncatingTail;
    [parent addSubview:f];
    return f;
}

@interface App : NSObject<NSApplicationDelegate, NSWindowDelegate, GestureOwner, NSTextFieldDelegate, NSToolbarDelegate>
@end
@implementation App {
    NSWindow *window;
    Canvas *canvas;
    Inspector *panel;
    NSView *welcome;
    NSButton *cropButton, *cancelCrop, *mono, *save, *editButton, *undoButton, *redoButton;
    NSTextField *widthField, *heightField, *numbers[N_ADJUST], *qualityLabel, *sizeLabel;
    NSSlider *sliders[N_ADJUST], *quality;
    NSPopUpButton *format;
    NSURL *file;
    Photo *original, *afterComparison;
    Folder *folder;
    NSSegmentedControl *magnification, *arrows;
    TMHistory history;
    NSUInteger request;
    int position, total, queued;
    BOOL navigating;
#ifdef TM_TEST
    BOOL receivedOpenEvent;
#endif
    NSTextField *hintLabel;
    BOOL busy, adjusting, rerender;
    dispatch_queue_t worker;
}
- (NSButton *)button:(NSString *)title action:(SEL)action parent:(NSView *)parent rect:(NSRect)r {
    NSButton *b=[NSButton buttonWithTitle:title target:self action:action];
    b.frame=r;
    [parent addSubview:b];
    return b;
}
- (NSMenuItem *)item:(NSString *)title in:(NSMenu *)menu action:(SEL)action key:(NSString *)key {
    NSMenuItem *it=[menu addItemWithTitle:title action:action keyEquivalent:key];
    it.target=self;
    return it;
}
- (NSMenu *)menu:(NSString *)title {
    NSMenu *m=[[NSMenu alloc] initWithTitle:title];
    NSMenuItem *item=[NSApp.mainMenu addItemWithTitle:title action:nil keyEquivalent:@""];
    item.submenu=m;
    return m;
}
- (void)menus {
    NSApp.mainMenu=[NSMenu new];
    NSMenu *app=[self menu:@"TinyMage"];
    [app addItemWithTitle:@"Hide TinyMage" action:@selector(hide:) keyEquivalent:@"h"];
    [app addItemWithTitle:@"Quit TinyMage" action:@selector(terminate:) keyEquivalent:@"q"];
    NSMenu *files=[self menu:@"File"];
    [self item:@"Open…" in:files action:@selector(open:) key:@"o"];
    [self item:@"Save Copy…" in:files action:@selector(export:) key:@"s"];
    [self item:@"Show in Finder" in:files action:@selector(reveal:) key:@"R"];
    [files addItemWithTitle:@"Close" action:@selector(performClose:) keyEquivalent:@"w"];
    NSMenu *edit=[self menu:@"Edit"];
    [self item:@"Undo" in:edit action:@selector(undoChange:) key:@"z"];
    [self item:@"Redo" in:edit action:@selector(redoChange:) key:@"Z"];
    [edit addItem:NSMenuItem.separatorItem];
    [edit addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"];
    [edit addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];
    [edit addItemWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@"v"];
    [edit addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"];
    [edit addItem:NSMenuItem.separatorItem];
    [self item:@"Edit Image" in:edit action:@selector(toggleEdit:) key:@"e"];
    [self item:@"Crop" in:edit action:@selector(toggleCrop:) key:@"k"];
    [self item:@"Reset Edits" in:edit action:@selector(reset:) key:@"r"];
    NSMenu *view=[self menu:@"View"];
    [self item:@"Previous Image" in:view action:@selector(previous:) key:@"["];
    [self item:@"Next Image" in:view action:@selector(next:) key:@"]"];
    [view addItem:NSMenuItem.separatorItem];
    [self item:@"Zoom In" in:view action:@selector(zoomIn:) key:@"="];
    [self item:@"Zoom Out" in:view action:@selector(zoomOut:) key:@"-"];
    [self item:@"Fit" in:view action:@selector(fit:) key:@"0"];
    [view addItemWithTitle:@"Enter Full Screen" action:@selector(toggleFullScreen:) keyEquivalent:@"f"].keyEquivalentModifierMask=NSEventModifierFlagCommand|NSEventModifierFlagControl;
}
- (void)reveal:(id)sender {
    if (file) [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[file]];
}
- (NSMenu *)imageMenu {
    NSMenu *menu=[NSMenu new];
    if (canvas->cropping) {
        [self item:@"Apply Crop" in:menu action:@selector(toggleCrop:) key:@""];
        [self item:@"Cancel Crop" in:menu action:@selector(cancelOperation:) key:@""];
        return menu;
    }
    if (file) {
        [self item:@"Previous Image" in:menu action:@selector(previous:) key:@"["];
        [self item:@"Next Image" in:menu action:@selector(next:) key:@"]"];
        [self item:@"Fit to Window" in:menu action:@selector(fit:) key:@"0"];
        [menu addItem:NSMenuItem.separatorItem];
        [self item:(panel && !panel.hidden)?@"Hide Editor":@"Edit Image" in:menu action:@selector(toggleEdit:) key:@"e"];
        [self item:@"Save Copy…" in:menu action:@selector(export:) key:@"s"];
        [self item:@"Show in Finder" in:menu action:@selector(reveal:) key:@"R"];
        [menu addItem:NSMenuItem.separatorItem];
    }
    [self item:@"Open…" in:menu action:@selector(open:) key:@"o"];
    return menu;
}
- (BOOL)validateMenuItem:(NSMenuItem *)it {
    if (it.action==@selector(open:)) return !busy;
    if (!file || busy) return NO;
    if (it.action==@selector(undoChange:) || it.action==@selector(redoChange:)) {
        BOOL undo=it.action==@selector(undoChange:);
        NSUndoManager *manager=[self textUndoManager];
        if (manager && (undo?manager.canUndo:manager.canRedo)) return YES;
        return !canvas->cropping && (undo?history.current>0:history.current<history.last);
    }
    return !canvas->cropping || (it.action!=@selector(previous:) && it.action!=@selector(next:));
}
- (void)applicationWillFinishLaunching:(NSNotification *)note {
    worker=dispatch_queue_create("TinyMage.images",DISPATCH_QUEUE_SERIAL);
    [self menus];
    window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,890,574)
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable|NSWindowStyleMaskMiniaturizable
        backing:NSBackingStoreBuffered defer:NO];
    window.releasedWhenClosed=NO;
    window.title=@"TinyMage"; window.delegate=self;
    window.contentMinSize=NSMakeSize(570,548);
    window.animationBehavior=NSWindowAnimationBehaviorNone;
    [window center];
    canvas=[[Canvas alloc] initWithFrame:window.contentView.bounds];
    canvas.clipsToBounds=YES;
    canvas.wantsLayer=YES;
    canvas.owner=self; canvas.autoresizingMask=NSViewWidthSizable|NSViewHeightSizable;
    [window.contentView addSubview:canvas];
    welcome=[[NSView alloc] initWithFrame:NSMakeRect(295,190,300,194)];
    welcome.autoresizingMask=NSViewMinXMargin|NSViewMaxXMargin|NSViewMinYMargin|NSViewMaxYMargin;
    [canvas addSubview:welcome];
    NSImageView *icon=[NSImageView imageViewWithImage:NSApp.applicationIconImage];
    icon.frame=NSMakeRect(102,100,96,96);
    [welcome addSubview:icon];
    NSButton *b=[self button:@"Open Image…" action:@selector(open:) parent:welcome rect:NSMakeRect(77,43,146,42)];
    b.controlSize=NSControlSizeLarge; b.keyEquivalent=@"\r";
    NSTextField *hint=label(welcome,@"or drop an image here",NSMakeRect(0,11,300,22),13,NO);
    hint.textColor=NSColor.secondaryLabelColor; hint.alignment=NSTextAlignmentCenter;
}
#ifdef TM_TEST
#include "../tests/ui.inc"
#endif
- (void)applicationDidFinishLaunching:(NSNotification *)note {
    [window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    NSArray *args=NSProcessInfo.processInfo.arguments;
    for (NSUInteger i=1;i<args.count;i++) {
        NSString *arg=args[i];
        if ([arg hasPrefix:@"-"]) continue;
        if (!file && !request && [NSFileManager.defaultManager fileExistsAtPath:arg])
            [self loadFile:[NSURL fileURLWithPath:arg]];
    }
#ifdef TM_TEST
    [self smoke];
#endif
}
- (BOOL)application:(NSApplication *)app openFile:(NSString *)name {
#ifdef TM_TEST
    receivedOpenEvent=YES;
#endif
    [self loadFile:[NSURL fileURLWithPath:name]];
    return YES;
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)app { return YES; }
- (BOOL)allowDiscard {
    if (busy) { NSBeep(); return NO; }
    if (!original) return YES;
    TMRect current=canvas->edit.crop;
    BOOL pending=canvas->cropping && memcmp(&current,&canvas->selection,sizeof(current));
    if (!pending && !tm_dirty(&history,[self state])) return YES;
    NSAlert *alert=[NSAlert new];
    alert.messageText=@"Discard your unsaved edits?";
    alert.informativeText=@"Your original image will stay unchanged.";
    [alert addButtonWithTitle:@"Cancel"];
    [alert addButtonWithTitle:@"Discard"];
    return [alert runModal]==NSAlertSecondButtonReturn;
}
- (BOOL)windowShouldClose:(NSWindow *)w { return [self allowDiscard]; }
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)app {
    return !window.visible || [self allowDiscard] ? NSTerminateNow:NSTerminateCancel;
}
- (void)notice:(NSString *)msg detail:(NSString *)detail {
    NSAlert *a=[NSAlert new]; a.messageText=msg; a.informativeText=detail;
    [a beginSheetModalForWindow:window completionHandler:nil];
}
- (void)open:(id)sender {
    if (busy) return;
    NSOpenPanel *picker=NSOpenPanel.openPanel;
    picker.allowedContentTypes=@[UTTypeImage,UTTypeData];
    if (file) picker.directoryURL=file.URLByDeletingLastPathComponent;
    [picker beginSheetModalForWindow:window completionHandler:^(NSModalResponse result) {
        if (result==NSModalResponseOK) [self loadFile:picker.URL];
    }];
}
- (NSArray *)toolbarDefaultItemIdentifiers:(NSToolbar *)toolbar {
    return @[@"open",@"browse",NSToolbarFlexibleSpaceItemIdentifier,@"zoom",@"edit"];
}
- (NSArray *)toolbarAllowedItemIdentifiers:(NSToolbar *)toolbar {
    return [self toolbarDefaultItemIdentifiers:toolbar];
}
- (NSToolbarItem *)toolbar:(NSToolbar *)toolbar itemForItemIdentifier:(NSString *)key willBeInsertedIntoToolbar:(BOOL)flag {
    NSToolbarItem *it=[[NSToolbarItem alloc] initWithItemIdentifier:key];
    if ([key isEqual:@"browse"]) {
        arrows=[NSSegmentedControl segmentedControlWithLabels:@[@"←",@"→"]
            trackingMode:NSSegmentSwitchTrackingMomentary target:self action:@selector(browse:)];
        arrows.segmentStyle=NSSegmentStyleTexturedRounded;
        [arrows setToolTip:@"Previous image in this folder (←)" forSegment:0];
        [arrows setToolTip:@"Next image in this folder (→)" forSegment:1];
        for (int i=0;i<2;i++) [arrows setWidth:32 forSegment:i];
        it.view=arrows; it.label=@"Browse";
    } else if ([key isEqual:@"zoom"]) {
        NSSegmentedControl *zoom=[NSSegmentedControl segmentedControlWithLabels:@[@"−",@"Fit",@"+"]
            trackingMode:NSSegmentSwitchTrackingMomentary target:self action:@selector(zoom:)];
        zoom.segmentStyle=NSSegmentStyleTexturedRounded;
        magnification=zoom;
        [zoom setWidth:28 forSegment:0]; [zoom setWidth:58 forSegment:1]; [zoom setWidth:28 forSegment:2];
        [zoom setToolTip:@"Zoom out (−)" forSegment:0];
        [zoom setToolTip:@"Zoom relative to Fit. Click to fit (0)." forSegment:1];
        [zoom setToolTip:@"Zoom in (+)" forSegment:2];
        it.view=zoom; it.label=@"Zoom";
    } else {
        BOOL edit=[key isEqual:@"edit"];
        NSButton *b=[NSButton buttonWithTitle:edit?@"Edit":@"Open"
            image:[NSImage imageWithSystemSymbolName:edit?@"slider.horizontal.3":@"folder" accessibilityDescription:nil]
            target:self action:edit?@selector(toggleEdit:):@selector(open:)];
        b.bezelStyle=NSBezelStyleTexturedRounded;
        b.imagePosition=NSImageLeading;
        if (edit) { editButton=b; b.title=@"Done"; }
        b.toolTip=edit?@"Show or hide the editor (⌘E)":@"Open an image (⌘O)";
        [b sizeToFit];
        if (edit) b.title=@"Edit";
        it.view=b; it.label=b.title;
    }
    return it;
}
- (void)zoom:(NSSegmentedControl *)sender {
    if (sender.selectedSegment==1) [canvas fit];
    else [canvas zoomBy:sender.selectedSegment==2?1.5:1/1.5];
}
- (void)zoomIn:(id)sender { [canvas zoomBy:1.5]; }
- (void)zoomOut:(id)sender { [canvas zoomBy:1/1.5]; }
- (void)fit:(id)sender { [canvas fit]; }
- (void)focusCanvas { [window makeFirstResponder:canvas]; }
- (void)zoomChanged {
    NSString *title=canvas.zoom==1 ? @"Fit":[NSString stringWithFormat:@"%.0f%%",canvas.zoom*100];
    if (![[magnification labelForSegment:1] isEqual:title]) [magnification setLabel:title forSegment:1];
}
- (void)updateSubtitle {
    TMEdit e=canvas->edit;
    NSString *size=tm_output_ok(e.outW,e.outH) || !tm_changed(e) ?
        [NSString stringWithFormat:@"%d × %d px",e.outW,e.outH]:@"Invalid size";
    if (afterComparison) size=@"Original colors";
    window.subtitle=total>0?[NSString stringWithFormat:@"%@  ·  %d of %d",size,position,total]:size;
}
- (void)compare:(BOOL)show {
    if (show && !afterComparison && !canvas->cropping && tm_adjusted(canvas->edit.adj)) {
        afterComparison=canvas.photo; canvas.photo=original;
    } else if (!show && afterComparison) {
        canvas.photo=afterComparison; afterComparison=nil;
    } else return;
    [self updateSubtitle];
}
- (void)windowDidResignKey:(NSNotification *)note { [self compare:NO]; }
- (void)previous:(id)sender { [self navigate:TM_PREVIOUS]; }
- (void)next:(id)sender { [self navigate:TM_NEXT]; }
- (void)browse:(NSSegmentedControl *)sender {
    [self navigate:sender.selectedSegment?TM_NEXT:TM_PREVIOUS];
}
- (void)navigate:(int)direction {
    if (!file || busy || canvas->cropping || window.attachedSheet) return;
    [self compare:NO];
    if (navigating) {
        // Don't queue an unbounded number of decodes on key repeat.
        queued=direction;
        return;
    }
    navigating=YES;
    [self readFile:file direction:direction];
}
- (void)loadFile:(NSURL *)url {
    if (busy) return;
    [self compare:NO];
    queued=0; navigating=NO;
    [self readFile:url direction:0];
}
- (void)folderUnavailable:(int)direction {
    NSURL *parent=file.URLByDeletingLastPathComponent;
    NSAlert *alert=[NSAlert new];
    alert.messageText=@"Couldn’t browse this folder";
    alert.informativeText=[NSString stringWithFormat:@"Select “%@” to allow TinyMage to find neighboring images. You can keep viewing the open image without folder access.",parent.lastPathComponent];
    [alert addButtonWithTitle:@"Choose Folder…"];
    [alert addButtonWithTitle:@"Cancel"];
    [alert beginSheetModalForWindow:window completionHandler:^(NSModalResponse response) {
        if (response!=NSAlertFirstButtonReturn) return;
        NSOpenPanel *picker=NSOpenPanel.openPanel;
        picker.canChooseDirectories=YES; picker.canChooseFiles=NO;
        picker.directoryURL=parent; picker.prompt=@"Allow Browsing";
        [picker beginSheetModalForWindow:self->window completionHandler:^(NSModalResponse chosen) {
            if (chosen!=NSModalResponseOK) return;
            if (![picker.URL.standardizedURL.path isEqual:parent.standardizedURL.path] ||
                ![NSFileManager.defaultManager isReadableFileAtPath:parent.path]) {
                [self notice:@"Folder unavailable" detail:@"Choose the folder containing this image, or check Files and Folders in System Settings."];
                return;
            }
            [self navigate:direction];
        }];
    }];
}
- (void)readFile:(NSURL *)url direction:(int)direction {
    NSUInteger token=++request;
    int edge=MAX(1600,(int)(MAX(window.contentView.bounds.size.width,window.contentView.bounds.size.height)*window.backingScaleFactor));
    dispatch_async(worker, ^{ @autoreleasepool {
        int index=0, count=0;
        NSURL *target=url;
        Photo *photo;
        if (direction) {
            if (!self->folder) self->folder=[Folder new];
            photo=[self->folder neighborOf:url direction:direction target:edge found:&target index:&index count:&count];
        } else {
            self->folder=nil;
            photo=[Photo read:url target:edge];
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            if (token!=self->request) return;
            self->navigating=NO;
            int next=self->queued; self->queued=0;
            if (!photo) {
                if (!direction) [self notice:@"Couldn’t open this image" detail:@"The file may be damaged or its format may not be supported on this Mac."];
                else if (count<0) [self folderUnavailable:direction];
                else { self->position=index; self->total=count; [self updateSubtitle]; }
                return;
            }
            if (self->window.attachedSheet || ![self allowDiscard]) return;
            self->position=index; self->total=count;
            [self displayPhoto:photo file:target];
            if (next) [self navigate:next];
        });
    }});
}
- (void)displayPhoto:(Photo *)photo file:(NSURL *)url {
    afterComparison=nil;
    file=url; original=photo;
    [welcome removeFromSuperview]; welcome=nil;
    if (!window.toolbar) {
        NSToolbar *bar=[[NSToolbar alloc] initWithIdentifier:@"Viewer"];
        bar.delegate=self;
        window.toolbarStyle=NSWindowToolbarStyleUnifiedCompact;
        window.toolbar=bar;
    }
    window.title=url.lastPathComponent;
    [self reset:nil];
    [self showPanel:NO];
    if (!window.keyWindow) [window makeKeyAndOrderFront:nil];
#ifdef TM_TEST
    [window displayIfNeeded]; measure(@"Image");
#endif
}
- (NSTextField *)dimension:(NSString *)name x:(int)x {
    NSTextField *f=[NSTextField textFieldWithString:@""];
    f.frame=NSMakeRect(x,69,84,26);
    f.alignment=NSTextAlignmentCenter; f.delegate=self;
    f.accessibilityLabel=name; f.toolTip=name;
    [panel addSubview:f];
    return f;
}
- (void)buildPanel {
    NSRect b=window.contentView.bounds;
    panel=[[Inspector alloc] initWithFrame:NSMakeRect(b.size.width-284,0,284,b.size.height)];
    panel.clipsToBounds=YES;
    panel.autoresizingMask=NSViewMinXMargin|NSViewHeightSizable;
    [window.contentView addSubview:panel];
    cropButton=[self button:@"Crop" action:@selector(toggleCrop:) parent:panel rect:NSMakeRect(13,11,122,36)];
    cropButton.image=[NSImage imageWithSystemSymbolName:@"crop" accessibilityDescription:nil];
    cropButton.imagePosition=NSImageLeading;
    cancelCrop=[self button:@"Cancel" action:@selector(cancelOperation:) parent:panel rect:NSMakeRect(146,11,124,36)];
    undoButton=[self button:@"Undo" action:@selector(undoChange:) parent:panel rect:NSMakeRect(137,11,68,36)];
    redoButton=[self button:@"Redo" action:@selector(redoChange:) parent:panel rect:NSMakeRect(204,11,67,36)];
    undoButton.toolTip=@"Undo the last change (⌘Z)";
    redoButton.toolTip=@"Redo the last change (⇧⌘Z)";
    sizeLabel=label(panel,@"Resize",NSMakeRect(19,47,245,19),12,YES);
    widthField=[self dimension:@"Width in pixels" x:19];
    heightField=[self dimension:@"Height in pixels" x:129];
    label(panel,@"×",NSMakeRect(110,72,16,19),13,NO);
    label(panel,@"px",NSMakeRect(222,72,29,19),13,NO).textColor=NSColor.secondaryLabelColor;
    label(panel,@"Adjust",NSMakeRect(19,124,119,22),14,YES);
    NSButton *reset=[self button:@"Reset all" action:@selector(reset:) parent:panel rect:NSMakeRect(176,117,94,32)];
    reset.controlSize=NSControlSizeSmall;
    NSArray *names=@[@"Brightness",@"Highlights",@"Shadows",@"Contrast",@"Whites",@"Blacks",@"Vibrance",@"Saturation"];
    for (int i=0;i<N_ADJUST;i++) {
        int y=156+i*25;
        label(panel,names[i],NSMakeRect(19,y,80,18),12,NO);
        NSSlider *s=slider(self,@selector(adjust:),-100,0);
        s.tag=i; s.frame=NSMakeRect(96,y-2,134,21); s.continuous=YES;
        s.accessibilityLabel=names[i];
        [panel addSubview:s]; sliders[i]=s;
        numbers[i]=label(panel,@"0",NSMakeRect(229,y,36,19),11,NO);
        numbers[i].alignment=NSTextAlignmentRight;
        numbers[i].textColor=NSColor.secondaryLabelColor;
    }
    mono=[NSButton checkboxWithTitle:@"Black and white" target:self action:@selector(adjust:)];
    mono.frame=NSMakeRect(18,357,230,23); [panel addSubview:mono];
    label(panel,@"Format",NSMakeRect(19,411,83,20),13,YES);
    format=[[NSPopUpButton alloc] initWithFrame:NSMakeRect(98,404,171,32) pullsDown:NO];
    [format addItemsWithTitles:@[@"JPEG",@"PNG · Lossless"]];
    format.target=self; format.action=@selector(compression:);
    [panel addSubview:format];
    [format selectItemAtIndex:original->alpha?1:0];
    label(panel,@"Quality",NSMakeRect(19,448,76,20),12,NO);
    quality=slider(self,@selector(compression:),1,TM_DEFAULT_QUALITY);
    quality.accessibilityLabel=@"JPEG quality";
    quality.frame=NSMakeRect(85,445,132,24); [panel addSubview:quality];
    qualityLabel=label(panel,@"85%",NSMakeRect(218,448,47,19),12,NO);
    qualityLabel.alignment=NSTextAlignmentRight;
    hintLabel=label(panel,@"Double-click a slider to reset it",NSMakeRect(16,471,252,17),11,NO);
    hintLabel.alignment=NSTextAlignmentCenter;
    hintLabel.textColor=NSColor.secondaryLabelColor;
    save=[self button:@"Save Copy…" action:@selector(export:) parent:panel rect:NSMakeRect(12,487,260,43)];
    save.controlSize=NSControlSizeLarge; save.keyEquivalent=@"\r";
    [self sync];
}
- (void)showPanel:(BOOL)open {
    if (open && !panel) [self buildPanel];
    if (!open && canvas->cropping) [self toggleCrop:nil];
    panel.hidden=!open;
    editButton.title=open?@"Done":@"Edit";
    NSRect b=window.contentView.bounds;
    if (open) b.size.width-=284;
    canvas.frame=b;
    canvas.needsDisplay=YES;
    [self focusCanvas];
}
- (void)toggleEdit:(id)sender {
    if (original) [self showPanel:!panel || panel.hidden];
}
- (TMState)state {
    return (TMState){canvas->edit,panel?quality.intValue:TM_DEFAULT_QUALITY,
        panel?format.indexOfSelectedItem==1:original->alpha};
}
- (void)endGesture { history.group=0; }
- (void)updateControls {
    undoButton.hidden=redoButton.hidden=canvas->cropping;
    undoButton.enabled=history.current>0;
    redoButton.enabled=history.current<history.last;
    if (magnification.enabled==canvas->cropping) magnification.enabled=!canvas->cropping;
    if (arrows.enabled==canvas->cropping) arrows.enabled=!canvas->cropping;
    save.enabled=!busy && (canvas->cropping || tm_output_ok(canvas->edit.outW,canvas->edit.outH));
    hintLabel.stringValue=!save.enabled && !busy ? @"Enter a valid size up to 100 megapixels" :
        canvas->cropping?@"Arrows move the crop. Return applies it." :
        tm_adjusted(canvas->edit.adj)?@"Hold Space on the photo to compare":@"Double-click a slider to reset it";
}
- (void)record:(int)group {
    tm_record(&history,[self state],group);
    [self updateControls];
}
- (NSUndoManager *)textUndoManager {
    if ([window.firstResponder isKindOfClass:NSTextView.class]) return window.firstResponder.undoManager;
    return nil;
}
- (void)undoChange:(id)sender { [self historyStep:-1]; }
- (void)redoChange:(id)sender { [self historyStep:1]; }
- (void)historyStep:(int)direction {
    if (!original || canvas->cropping || busy) return;
    NSUndoManager *manager=[self textUndoManager];
    if (direction<0 && manager.canUndo) { [manager undo]; return; }
    if (direction>0 && manager.canRedo) { [manager redo]; return; }
    TMState state;
    if (!tm_history_step(&history,direction,&state)) return;
    [self compare:NO]; [self focusCanvas];
    if (memcmp(&state.edit.crop,&canvas->edit.crop,sizeof(TMRect))) [canvas fit];
    canvas->edit=state.edit;
    [format selectItemAtIndex:state.png?1:0]; quality.intValue=state.quality;
    [self sync]; [self renderPreview]; canvas.needsDisplay=YES;
}
- (void)sync {
    TMEdit e=canvas->edit;
    [self updateSubtitle];
    [self updateControls];
    if (!panel) return;
    cropButton.title=canvas->cropping ? @"Apply Crop":@"Crop";
    cancelCrop.hidden=!canvas->cropping;
    save.keyEquivalent=canvas->cropping?@"":@"\r";
    cropButton.keyEquivalent=canvas->cropping?@"\r":@"";
    widthField.enabled=heightField.enabled=!canvas->cropping;
    sizeLabel.stringValue=canvas->cropping ? @"Drag to select an area":@"Resize · proportions linked";
    widthField.stringValue=@(e.outW).stringValue; heightField.stringValue=@(e.outH).stringValue;
    for (int i=0;i<N_ADJUST;i++) {
        numbers[i].intValue=sliders[i].intValue=e.adj.value[i];
        sliders[i].enabled=!e.adj.mono || i<VIBRANCE;
    }
    mono.state=e.adj.mono;
    [self compression:nil];
}
- (void)reset:(id)sender {
    if (!original) return;
    [self compare:NO];
    [self focusCanvas];
    tm_init(&canvas->edit,original->width,original->height);
    canvas->cropping=NO;
    canvas.photo=original; [canvas fit];
    if (panel) { [format selectItemAtIndex:original->alpha?1:0]; quality.intValue=TM_DEFAULT_QUALITY; }
    if (sender) [self record:0]; else tm_history_init(&history,[self state]);
    [self sync];
}
- (void)compression:(id)sender {
    quality.enabled=format.indexOfSelectedItem==0;
    qualityLabel.stringValue=quality.enabled?[NSString stringWithFormat:@"%d%%",quality.intValue]:@"—";
    if (sender) [self record:sender==quality?N_ADJUST+1:0];
}
- (void)controlTextDidEndEditing:(NSNotification *)note { [self endGesture]; }
- (void)controlTextDidChange:(NSNotification *)note {
    BOOL w=note.object==widthField;
    TMEdit *e=&canvas->edit;
    NSString *input=[note.object stringValue];
    NSInteger n=input.integerValue;
    if ([input rangeOfCharacterFromSet:NSCharacterSet.decimalDigitCharacterSet.invertedSet].location!=NSNotFound ||
        n<1 || n>65535) n=0;
    e->outW=w?(int)n:tm_linked((int)n,e->crop.h,e->crop.w);
    e->outH=w?tm_linked((int)n,e->crop.w,e->crop.h):(int)n;
    if (w) heightField.stringValue=@(e->outH).stringValue; else widthField.stringValue=@(e->outW).stringValue;
    [self record:N_ADJUST+(w?2:3)];
    [self updateSubtitle];
}
- (void)cropMoved {
    widthField.stringValue=@(canvas->selection.w).stringValue; heightField.stringValue=@(canvas->selection.h).stringValue;
}
- (void)toggleCrop:(id)sender {
    if (!original) return;
    [self compare:NO];
    if (!panel || panel.hidden) [self showPanel:YES];
    if (!canvas->cropping) canvas->selection=canvas->edit.crop;
    else {
        TMRect a=canvas->edit.crop, b=canvas->selection;
        if (a.x!=b.x || a.y!=b.y || a.w!=b.w || a.h!=b.h) {
            tm_crop(&canvas->edit,b);
            [self record:0];
        }
    }
    canvas->cropping=!canvas->cropping;
    [canvas fit]; [self sync];
    if (canvas->cropping) [self cropMoved];
    [window makeFirstResponder:canvas];
}
- (void)cancelOperation:(id)sender {
    if (canvas->cropping) { canvas->cropping=NO; [canvas fit]; [self sync]; }
    else if (panel && !panel.hidden) [self showPanel:NO];
    else [canvas fit];
}
- (void)adjust:(id)sender {
    [self compare:NO];
    TMAdjust *a=&canvas->edit.adj;
    a->mono=mono.state==NSControlStateValueOn;
    for (int i=0;i<N_ADJUST;i++) {
        numbers[i].intValue=a->value[i]=sliders[i].intValue;
        sliders[i].enabled=!a->mono || i<VIBRANCE;
    }
    [self record:[sender isKindOfClass:NSSlider.class]?(int)[sender tag]+1:0];
    [self renderPreview];
}
// Coalesce slider events. At most one adjustment is rendering at a time.
- (void)renderPreview {
    if (adjusting) { rerender=YES; return; }
    TMAdjust values=canvas->edit.adj;
    Photo *base=original;
    if (!tm_adjusted(values)) { canvas.photo=base; return; }
    adjusting=YES;
    dispatch_async(worker,^{ @autoreleasepool {
        Photo *result=[base adjust:values];
        dispatch_async(dispatch_get_main_queue(),^{
            self->adjusting=NO;
            TMAdjust now=self->canvas->edit.adj;
            if (self->original==base && now.mono==values.mono && !memcmp(now.value,values.value,sizeof(now.value)) && result) {
                if (self->afterComparison) self->afterComparison=result;
                else self->canvas.photo=result;
            }
            if (self->rerender) { self->rerender=NO; [self renderPreview]; }
        });
    }});
}
- (void)export:(id)sender {
    if (!file || busy) return;
    [self compare:NO];
    if (canvas->cropping) [self toggleCrop:nil];
    TMEdit state=canvas->edit;
    if (!tm_output_ok(state.outW,state.outH)) {
        [self notice:@"Choose a smaller or valid size" detail:@"Use positive pixel dimensions up to 65,535 per side and 100 megapixels total."];
        return;
    }
    TMState snapshot=[self state];
    BOOL png=snapshot.png;
    int q=snapshot.quality;
    NSURL *source=file;
    [self endGesture];
    NSSavePanel *picker=NSSavePanel.savePanel;
    picker.allowedContentTypes=@[png?UTTypePNG:UTTypeJPEG];
    picker.directoryURL=file.URLByDeletingLastPathComponent;
    picker.nameFieldStringValue=[NSString stringWithFormat:@"%@-edited.%@",file.lastPathComponent.stringByDeletingPathExtension,png?@"png":@"jpg"];
    [picker beginSheetModalForWindow:window completionHandler:^(NSModalResponse response) {
        if (response!=NSModalResponseOK) return;
        NSURL *dest=picker.URL;
        self->busy=YES; self->save.enabled=NO; self->save.title=@"Saving…";
        dispatch_async(self->worker,^{ @autoreleasepool {
            BOOL ok=savePhoto(source,dest,state,png,q);
            dispatch_async(dispatch_get_main_queue(),^{
                self->busy=NO; [self updateControls];
                self->save.title=ok?@"Saved":@"Save Copy…";
                if (ok) {
                    self->history.saved=snapshot;
                    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC),dispatch_get_main_queue(),^{
                        if (!self->busy) self->save.title=@"Save Copy…";
                    });
                } else [self notice:@"Couldn’t save a copy" detail:@"Choose a different name from the original. Check that the source is available, the folder is writable and the image is small enough."];
            });
        }});
    }];
}
@end

int main(void) {
    @autoreleasepool {
#ifdef TM_TEST
        started=CFAbsoluteTimeGetCurrent();
#endif
        [NSApplication sharedApplication];
        __attribute__((objc_precise_lifetime)) App *app=[App new];
        NSApp.delegate=app;
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        [NSApp run];
        (void)app;
    }
    return 0;
}
