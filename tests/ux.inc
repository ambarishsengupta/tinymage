// Synthetic key and mouse events stay inside the smoke-test app.
- (void)testStatus:(NSString *)status {
    if (getenv("TM_RESULT")) {
        NSString *output=[NSString stringWithUTF8String:getenv("TM_RESULT")];
        [status writeToFile:output atomically:YES encoding:NSUTF8StringEncoding error:NULL];
    }
}
- (void)testKey:(int)code up:(BOOL)up {
    unichar ch=code==124?NSRightArrowFunctionKey:code==123?NSLeftArrowFunctionKey:code==49?' ':'0';
    NSString *chars=[NSString stringWithCharacters:&ch length:1];
    NSEvent *event=[NSEvent keyEventWithType:up?NSEventTypeKeyUp:NSEventTypeKeyDown location:NSZeroPoint
        modifierFlags:0 timestamp:0 windowNumber:window.windowNumber context:nil
        characters:chars charactersIgnoringModifiers:chars isARepeat:NO keyCode:code];
    [window sendEvent:event];
}
- (void)testDoubleClick:(NSSlider *)s {
    NSPoint p=[s convertPoint:NSMakePoint(50,10) toView:nil];
    static NSInteger number=0;
    for (int click=1;click<=2;click++) {
        double time=NSProcessInfo.processInfo.systemUptime;
        NSEvent *down=[NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:p modifierFlags:0
            timestamp:time windowNumber:window.windowNumber context:nil eventNumber:++number clickCount:click pressure:1];
        NSEvent *up=[NSEvent mouseEventWithType:NSEventTypeLeftMouseUp location:p modifierFlags:0
            timestamp:time+.01 windowNumber:window.windowNumber context:nil eventNumber:++number clickCount:click pressure:0];
        // The system slider tracks the first mouse-up in its own event loop.
        if (click==1) [NSApp postEvent:up atStart:YES];
        [window sendEvent:down];
        if (click==2) [window sendEvent:up];
    }
}
- (void)afterImages:(dispatch_block_t)check {
    dispatch_async(worker,^{ dispatch_async(dispatch_get_main_queue(),check); });
}
- (void)testEditor {
    [self testStatus:@"Editor"];
    assert([[self imageMenu] itemWithTitle:@"Show in Finder"]!=nil);
    [canvas zoomBy:.5]; assert(canvas.zoom==.5);
    [self toggleEdit:nil]; assert(canvas.zoom==.5);
    [self testKey:29 up:NO]; assert(canvas.zoom==1);
    for (int i=0;i<10;i++) [canvas zoomBy:.5];
    assert(canvas.zoom==.1 && [[magnification labelForSegment:1] isEqual:@"10%"]);
    [canvas fit];
    [self toggleCrop:nil];
    assert([[self imageMenu] itemWithTitle:@"Apply Crop"]!=nil);
    canvas->selection=(TMRect){4,4,100,80};
    [self testKey:124 up:NO];
    assert(canvas->selection.x==5 && !navigating);
    [self toggleCrop:nil];
    assert(canvas->edit.crop.x==5);
    [self historyStep:-1]; assert(canvas->edit.crop.x==0);
    [self historyStep:1]; assert(canvas->edit.crop.x==5);
    [self reset:canvas];
    [self historyStep:-1]; assert(canvas->edit.crop.x==5);
    [self historyStep:1]; assert(canvas->edit.crop.x==0);
    [window makeFirstResponder:widthField];
    [self testKey:123 up:NO]; assert(!navigating);
    [self focusCanvas];
    widthField.stringValue=@"0";
    [self controlTextDidChange:[NSNotification notificationWithName:@"change" object:widthField]];
    assert(!save.enabled);
    [self historyStep:-1]; assert(save.enabled && canvas->edit.outW==original->width);
    sliders[0].intValue=37; [self adjust:sliders[0]]; [self endGesture];
    sliders[1].intValue=-20; [self adjust:sliders[1]]; [self endGesture];
    [self testDoubleClick:sliders[0]];
    assert(sliders[0].intValue==0 && canvas->edit.adj.value[0]==0 && canvas->edit.adj.value[1]==-20);
    [self historyStep:-1]; assert(canvas->edit.adj.value[0]==37);
    [self historyStep:1]; assert(canvas->edit.adj.value[0]==0);
    [format selectItemAtIndex:0]; [self compression:format];
    quality.intValue=15; [self compression:quality]; [self endGesture];
    [self testDoubleClick:quality]; assert(quality.intValue==85);
    [self after:450 run:^{
        assert(self->canvas.photo!=self->original);
        [self testKey:49 up:NO]; assert(self->canvas.photo==self->original);
        [self testKey:49 up:YES]; assert(self->canvas.photo!=self->original);
        [self capture:@"ux-editor"];
        [self reset:self->canvas];
        assert(!tm_dirty(&self->history,[self state]));
        NSLog(@"Interaction tests passed");
        if (getenv("TM_RESULT")) {
            assert(self->receivedOpenEvent);
            [self testStatus:@"passed"];
        }
        [NSApp terminate:nil];
    }];
}
- (void)testBrowse {
    [self testStatus:receivedOpenEvent?@"Navigating after document event":@"Missing document event"];
    assert([file.lastPathComponent isEqual:@"Frame 2.JPG"]);
    assert(!folder && window.firstResponder==canvas);
    [self testKey:124 up:NO];
    [self afterImages:^{
        [self testStatus:@"First navigation returned"];
        assert([self->file.lastPathComponent isEqual:@"Frame 10.webp"]);
        assert(self->position==3 && self->total==3);
        [self testKey:124 up:NO];
        [self afterImages:^{
            assert([self->file.lastPathComponent isEqual:@"Frame 1.png"]);
            [self testKey:123 up:NO];
            [self afterImages:^{
                assert([self->file.lastPathComponent isEqual:@"Frame 10.webp"]);
                [self testKey:123 up:NO];
                [self afterImages:^{
                    assert([self->file.lastPathComponent isEqual:@"Frame 2.JPG"]);
                    [self testEditor];
                }];
            }];
        }];
    }];
}
