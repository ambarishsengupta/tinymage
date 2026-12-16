// Compiled only into the test harness. Capture this window's own content.
#include "ux.inc"
static CFAbsoluteTime started;
static void measure(NSString *phase) {
    task_vm_info_data_t stats={0};
    mach_msg_type_number_t count=TASK_VM_INFO_COUNT;
    task_info(mach_task_self(),TASK_VM_INFO,(task_info_t)&stats,&count);
    NSLog(@"Peak physical footprint %.1f MiB",stats.ledger_phys_footprint_peak/1048576.);
    NSLog(@"%@ %.0f ms since main, footprint %.1f MiB, resident %.1f MiB",phase,
          (CFAbsoluteTimeGetCurrent()-started)*1000,stats.phys_footprint/1048576.,stats.resident_size/1048576.);
}
- (void)capture:(NSString *)name {
    if (getenv("TM_NOCAP")) return;
    NSView *v=window.contentView.superview;
    NSBitmapImageRep *rep=[v bitmapImageRepForCachingDisplayInRect:v.bounds];
    [v cacheDisplayInRect:v.bounds toBitmapImageRep:rep];
    [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:
        [NSString stringWithFormat:@"build/%@.png",name] atomically:YES];
}
- (void)after:(int)ms run:(dispatch_block_t)block {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,ms*NSEC_PER_MSEC),dispatch_get_main_queue(),block);
}
- (void)smoke {
    NSArray *args=NSProcessInfo.processInfo.arguments;
    NSUInteger arg=[args indexOfObject:@"--tm-ux"];
    if (arg!=NSNotFound && arg+1<args.count) {
        setenv("TM_UX","1",1);
        setenv("TM_NOCAP","1",1);
        setenv("TM_RESULT",[args[arg+1] fileSystemRepresentation],1);
    }
    [window displayIfNeeded]; measure(@"Window");
    [self testStatus:receivedOpenEvent?@"Open file event":@"Window"];
    if (getenv("TM_UX")) {
        [self after:400 run:^{ [self testBrowse]; }];
        return;
    }
    [self after:350 run:^{
        measure(@"Idle");
        if (!self->original) {
            [self capture:@"welcome"];
            [self loadFile:[NSURL fileURLWithPath:@"build/photo.jpg"]];
        }
        [self after:1250 run:^{
            assert(self->original && self->canvas.photo);
            measure(@"Viewing");
            [self capture:@"viewer"];
            [self toggleEdit:nil];
            [self after:1200 run:^{
                measure(@"Inspector");
                [self after:250 run:^{ measure(@"During edit"); }];
                [self toggleCrop:nil];
                self->canvas->selection=(TMRect){5,5,160,120};
                [self toggleCrop:nil];
                assert(self->canvas->edit.outW==160);
                self->widthField.stringValue=@"80";
                [self controlTextDidChange:[NSNotification notificationWithName:@"change" object:self->widthField]];
                assert(self->canvas->edit.outH==60);
                [self reset:nil];
                self->sliders[0].intValue=12;
                [self adjust:nil];
                [self after:1400 run:^{
                    assert(self->canvas.photo!=self->original);
                    measure(@"Editing");
                    [self capture:@"editor"];
                    [self toggleCrop:nil];
                    [self cancelOperation:nil];
                    [self reset:nil];
                    assert(!tm_changed(self->canvas->edit));
                    [NSApp terminate:nil];
                }];
            }];
        }];
    }];
}
