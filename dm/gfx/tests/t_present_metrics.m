// Windowless drawable stand-in: the hardware's presentation timestamps are the inputs.
#import <Foundation/Foundation.h>
#include <assert.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../nvn/nvn_present_metrics.h"
#include "../../host/private_env.h"

@interface FakeDrawable : NSObject
@property double presentedTime;
@property (copy) MTLDrawablePresentedHandler presented;
- (void)addPresentedHandler:(MTLDrawablePresentedHandler)handler;
- (void)deliver:(double)time;
@end
@implementation FakeDrawable
- (void)addPresentedHandler:(MTLDrawablePresentedHandler)handler {
    assert(!self.presented);
    self.presented = handler;
}
- (void)deliver:(double)time {
    self.presentedTime = time;
    self.presented((id<MTLDrawable>)self);
    self.presented = nil;
}
@end

static void deliver(FakeDrawable *dr, double time) {
    nvn_present_metrics_attach((id<MTLDrawable>)dr);
    assert(dr.presented);
    [dr deliver:time];
}

static void check_off(FakeDrawable *dr) {
    nvn_present_metrics_attach((id<MTLDrawable>)dr);
    assert(!dr.presented);
}

static NSString *contents(NSString *file) {
    return [NSString stringWithContentsOfFile:file encoding:NSUTF8StringEncoding error:NULL];
}

int main(void) {
    @autoreleasepool {
        NSString *dir = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
        assert(mkdir(dir.fileSystemRepresentation, 0700) == 0);
        NSString *file = [dir stringByAppendingPathComponent:@"metrics"];
        NSString *existing = [dir stringByAppendingPathComponent:@"existing"];
        NSString *link = [dir stringByAppendingPathComponent:@"link"];
        FakeDrawable *dr = [FakeDrawable new];

        assert(dm_env_private("DM_LAUNCH_METRICS_FILE"));
        nvn_present_metrics_open(NULL);
        check_off(dr);
        assert(contents(file) == nil);
        assert([@"keep" writeToFile:existing atomically:NO encoding:NSUTF8StringEncoding error:NULL]);
        nvn_present_metrics_open(existing.fileSystemRepresentation);
        check_off(dr);
        assert([contents(existing) isEqualToString:@"keep"]);
        assert(symlink(file.fileSystemRepresentation, link.fileSystemRepresentation) == 0);
        nvn_present_metrics_open(link.fileSystemRepresentation);
        check_off(dr);
        assert(contents(file) == nil);

        nvn_present_metrics_open(file.fileSystemRepresentation);
        struct stat st;
        assert(stat(file.fileSystemRepresentation, &st) == 0 && (st.st_mode & 0777) == 0600);
        deliver(dr, 0);
        assert([contents(file) isEqualToString:@""]);
        deliver(dr, 10.031250);
        assert([contents(file) isEqualToString:@"NXPM1 first 10031250\n"]);
        deliver(dr, 10.010000);
        deliver(dr, 10.093750);
        for (int i = 4; i < 120; ++i) deliver(dr, 0);
        NSString *first = @"NXPM1 first 10031250\nNXPM1 first 10010000\n"
                           "NXPM1 cadence 2 21250 62500 62500 1 117\n";
        assert([contents(file) isEqualToString:first]);

        // A second batch neither repeats the first signal nor counts a cross-batch gap.
        deliver(dr, 100);
        deliver(dr, 100);
        deliver(dr, 100.05);
        for (int i = 3; i < 120; ++i) deliver(dr, 0);
        NSString *second = [first stringByAppendingString:@"NXPM1 cadence 1 50000 50000 50000 0 117\n"];
        assert([contents(file) isEqualToString:second]);
        for (int i = 2 * 120; i < 120 * 120; ++i) deliver(dr, 0);
        check_off(dr);
        assert([contents(file) componentsSeparatedByString:@"\n"].count == 123);

        assert(unlink(link.fileSystemRepresentation) == 0);
        assert(unlink(existing.fileSystemRepresentation) == 0);
        assert(unlink(file.fileSystemRepresentation) == 0);
        assert(rmdir(dir.fileSystemRepresentation) == 0);
        puts("presentation metrics: off, private file, real timestamps, cadence and cap passed");
    }
}
