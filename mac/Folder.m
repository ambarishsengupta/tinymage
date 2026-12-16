#import "Folder.h"
#include <dirent.h>
#include <sys/stat.h>

@implementation Folder {
    NSString *directory;
    struct timespec modified;
    NSMutableArray<NSString *> *names;
}
- (BOOL)refresh:(NSString *)path {
    struct stat st;
    if (stat(path.fileSystemRepresentation,&st)) return NO;
    if ([path isEqual:directory] && st.st_mtimespec.tv_sec==modified.tv_sec &&
        st.st_mtimespec.tv_nsec==modified.tv_nsec) return YES;
    DIR *dir=opendir(path.fileSystemRepresentation);
    if (!dir) return NO;
    directory=[path copy]; modified=st.st_mtimespec;
    names=[NSMutableArray array];
    for (struct dirent *d; (d=readdir(dir));) {
        if (d->d_name[0]=='.' || (d->d_type!=DT_REG && d->d_type!=DT_LNK && d->d_type!=DT_UNKNOWN)) continue;
        const char *dot=strrchr(d->d_name,'.');
        if (!dot || !tm_image_extension(dot+1)) continue;
        NSString *name=[NSFileManager.defaultManager stringWithFileSystemRepresentation:d->d_name length:d->d_namlen];
        if (name) [names addObject:name];
    }
    closedir(dir);
    [names sortUsingSelector:@selector(localizedStandardCompare:)];
    return YES;
}
- (Photo *)neighborOf:(NSURL *)file direction:(int)direction target:(int)edge
                found:(NSURL *__strong *)result index:(int *)index count:(int *)count {
    NSString *path=file.URLByDeletingLastPathComponent.path;
    if (![self refresh:path]) { *count=-1; return nil; }
    NSString *here=file.lastPathComponent;
    NSUInteger pos=[names indexOfObject:here];
    if (pos==NSNotFound) {
        pos=[names indexOfObjectPassingTest:^BOOL(NSString *name, NSUInteger idx, BOOL *stop) {
            (void)idx; (void)stop;
            return [name caseInsensitiveCompare:here]==NSOrderedSame;
        }];
    }
    // Still allow browsing if the current file was moved or lacks an extension.
    if (pos==NSNotFound) {
        pos=0;
        while (pos<names.count && [names[pos] localizedStandardCompare:here]==NSOrderedAscending) pos++;
        [names insertObject:here atIndex:pos];
    }
    while (names.count>1) {
        int i=tm_destination((int)pos,(int)names.count,direction);
        if (i==(int)pos) break;
        @autoreleasepool {
            NSURL *url=[NSURL fileURLWithPath:[path stringByAppendingPathComponent:names[i]] isDirectory:NO];
            struct stat st;
            if (!stat(url.fileSystemRepresentation,&st) && S_ISREG(st.st_mode)) {
                Photo *p=[Photo read:url target:edge];
                if (p) { *result=url; *index=i+1; *count=(int)names.count; return p; }
            }
        }
        // A broken file, deleted image or missing codec should not block navigation.
        [names removeObjectAtIndex:i];
        if (i<(int)pos) pos--;
    }
    *index=(int)pos+1; *count=(int)names.count;
    return nil;
}
@end
