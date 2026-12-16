// Use Launch Services to send an actual document-open event without changing file associations.
#import <Cocoa/Cocoa.h>
int main(void) {
    @autoreleasepool {
        NSString *cwd=NSFileManager.defaultManager.currentDirectoryPath;
        NSURL *app=[NSURL fileURLWithPath:[cwd stringByAppendingPathComponent:@"build/Smoke.app"]];
        NSString *fixture=[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
        if (![NSFileManager.defaultManager copyItemAtPath:[cwd stringByAppendingPathComponent:@"build/Browse"]
                                                   toPath:fixture error:NULL]) return 1;
        NSURL *doc=[NSURL fileURLWithPath:[fixture stringByAppendingPathComponent:@"Frame 2.JPG"]];
        NSString *result=[fixture stringByAppendingPathComponent:@"test-result.txt"];
        NSWorkspaceOpenConfiguration *config=NSWorkspaceOpenConfiguration.configuration;
        config.createsNewApplicationInstance=YES;
        config.arguments=@[@"--tm-ux",result];
        config.environment=@{@"TM_UX":@"1",@"TM_NOCAP":@"1",@"TM_RESULT":result};
        __block BOOL done=NO;
        __block NSRunningApplication *launched=nil;
        [NSWorkspace.sharedWorkspace openURLs:@[doc] withApplicationAtURL:app configuration:config
            completionHandler:^(NSRunningApplication *running,NSError *error) {
                if (error) NSLog(@"%@",error);
                NSLog(@"Launch Services opened %@, PID %d",running.bundleURL,running.processIdentifier);
                launched=running;
                done=YES;
            }];
        NSDate *limit=[NSDate dateWithTimeIntervalSinceNow:8];
        while ((!done || (launched && !launched.terminated)) && limit.timeIntervalSinceNow>0)
            [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.05]];
        if (launched && !launched.terminated) [launched terminate];
        NSString *status=[NSString stringWithContentsOfFile:result encoding:NSUTF8StringEncoding error:NULL];
        [NSFileManager.defaultManager removeItemAtPath:fixture error:NULL];
        if (![status isEqual:@"passed"]) { NSLog(@"Last test stage %@",status); return 1; }
        puts("Launch Services and interaction tests passed");
    }
}
