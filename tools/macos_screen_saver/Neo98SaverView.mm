// SPDX-License-Identifier: GPL-2.0-or-later
// A Windows screen saver as the screen saver of macOS.
// The view starts Neo98 without a window, with the game machine of one
// Windows screen saver, and shows the pictures it writes (tools/host_picture.h).
// macOS runs this in a sandbox: it may read the whole disk but write only to
// its container, so the machine runs on a copy of the game machine's folder.
// Info.plist: Neo98GameMachine is that folder.
#import <Cocoa/Cocoa.h>
#import <ScreenSaver/ScreenSaver.h>
#import <QuartzCore/QuartzCore.h>
#include "../host_picture.h"
#include <copyfile.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <string>
#include <vector>

extern char **environ;

// One machine for all displays and for the preview.
namespace Machine
{
static HostPicture::Header *header;
static size_t bytes;
static pid_t child;
static NSString *folder;
static NSHashTable *views; // the views that show it, not retained

static void Stop()
{
    if (child > 0) {
        kill(child, SIGTERM);
        bool gone = false;
        for (int i = 0; i < 50 && !gone; ++i) { gone = waitpid(child, nullptr, WNOHANG) != 0; if (!gone) usleep(10000); }
        if (!gone) { kill(child, SIGKILL); waitpid(child, nullptr, 0); }
    }
    child = 0;
    if (header) munmap(header, bytes);
    header = nullptr;
    if (folder) [NSFileManager.defaultManager removeItemAtPath:folder error:nil];
    folder = nil;
}
// Two thirds of the display, as Neo98 offers it, when that is big enough.
static NSSize Desktop(NSSize screen)
{
    const int w = int(screen.width) * 2 / 3 & ~1, h = int(screen.height) * 2 / 3 & ~1;
    return w >= 800 && h >= 600 ? NSMakeSize(w, h) : screen;
}
static bool Start(NSBundle *bundle)
{
    if (child > 0 && waitpid(child, nullptr, WNOHANG) == 0) return true;
    child = 0;
    Stop();
    // What a killed saver left behind; a day old, so never one that runs.
    NSFileManager *files = NSFileManager.defaultManager;
    for (NSString *name in [files contentsOfDirectoryAtPath:NSTemporaryDirectory() error:nil]) {
        NSString *path = [NSTemporaryDirectory() stringByAppendingPathComponent:name];
        if ([name hasPrefix:@"neo98-saver-"] && [[files attributesOfItemAtPath:path error:nil].fileModificationDate timeIntervalSinceNow] < -86400)
            [files removeItemAtPath:path error:nil];
    }
    NSString *source = bundle.infoDictionary[@"Neo98GameMachine"];
    NSString *host = [bundle.bundlePath stringByAppendingPathComponent:@"Contents/Helpers/Neo98.app/Contents/MacOS/Neo98"];
    folder = [NSTemporaryDirectory() stringByAppendingPathComponent:[@"neo98-saver-" stringByAppendingString:NSUUID.UUID.UUIDString]];
    NSString *machine = [folder stringByAppendingPathComponent:@"Saver"], *picture = [folder stringByAppendingPathComponent:@"picture"];
    [NSFileManager.defaultManager createDirectoryAtPath:folder withIntermediateDirectories:YES attributes:nil error:nil];
    if (!source || copyfile(source.fileSystemRepresentation, machine.fileSystemRepresentation, nullptr,
                            COPYFILE_ALL | COPYFILE_RECURSIVE | COPYFILE_CLONE)) { Stop(); return false; }
    const NSSize screen = (NSScreen.screens.firstObject ?: NSScreen.mainScreen).frame.size, desktop = Desktop(screen);
    // The settings of the game machine, for its new place and this display.
    NSString *settings = [machine stringByAppendingPathComponent:@"settings.ini"];
    NSMutableArray *lines = [NSMutableArray array];
    for (NSString *line in [[NSString stringWithContentsOfFile:settings encoding:NSUTF8StringEncoding error:nil] componentsSeparatedByString:@"\n"])
        if (![line hasPrefix:@"machine ="] && ![line hasPrefix:@"desktop ="]) [lines addObject:line];
    [lines insertObject:[@"machine = " stringByAppendingString:machine] atIndex:0];
    [lines insertObject:[NSString stringWithFormat:@"desktop = %dx%d", int(desktop.width), int(desktop.height)] atIndex:1];
    [[lines componentsJoinedByString:@"\n"] writeToFile:settings atomically:YES encoding:NSUTF8StringEncoding error:nil];

    // Room for the whole display too: Windows takes another size when the
    // display does not offer the one wanted.
    const uint32_t one = uint32_t(MAX(screen.width, desktop.width)) * uint32_t(MAX(screen.height, desktop.height)) * 4;
    bytes = HostPicture::Pixels + size_t(one) * 2;
    const int file = open(picture.fileSystemRepresentation, O_RDWR | O_CREAT | O_TRUNC, 0600);
    void *at = file >= 0 && !ftruncate(file, off_t(bytes)) ? mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0) : MAP_FAILED;
    if (file >= 0) close(file);
    if (at == MAP_FAILED) { Stop(); return false; }
    header = static_cast<HostPicture::Header *>(at);
    header->bytes = one;
    header->magic = HostPicture::Magic;

    std::vector<std::string> values;
    for (char **e = environ; *e; ++e) if (strncmp(*e, "NEO98_", 6) && strncmp(*e, "SDL_", 4)) values.push_back(*e);
    values.push_back("SDL_VIDEODRIVER=dummy");
    values.push_back("SDL_AUDIODRIVER=dummy");
    values.push_back("NEO98_PICTURE_FILE=" + std::string(picture.fileSystemRepresentation));
    values.push_back("NEO98_LOG_DIR=" + std::string(folder.fileSystemRepresentation) + "/logs");
    values.push_back("NEO98_HOST_SCREEN=" + std::to_string(int(screen.width)) + "x" + std::to_string(int(screen.height)));
    std::vector<char *> env;
    for (auto &v : values) env.push_back(v.data());
    env.push_back(nullptr);
    char *line[] = {const_cast<char *>(host.fileSystemRepresentation), const_cast<char *>("--game-machine"),
                    const_cast<char *>(machine.fileSystemRepresentation), nullptr};
    posix_spawn_file_actions_t out;
    posix_spawn_file_actions_init(&out);
    posix_spawn_file_actions_addopen(&out, 1, [folder stringByAppendingPathComponent:@"host.log"].fileSystemRepresentation, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    posix_spawn_file_actions_adddup2(&out, 1, 2);
    const int failed = posix_spawn(&child, line[0], &out, nullptr, line, env.data());
    posix_spawn_file_actions_destroy(&out);
    if (failed) { child = 0; Stop(); return false; }
    return true;
}
static void Release(ScreenSaverView *view)
{
    [views removeObject:view];
    if (!views.count) Stop();
}
}

@interface Neo98SaverView : ScreenSaverView
@end
@implementation Neo98SaverView {
    CALayer *_picture;
    uint32_t _shown;
}
- (instancetype)initWithFrame:(NSRect)frame isPreview:(BOOL)preview
{
    if ((self = [super initWithFrame:frame isPreview:preview])) {
        self.animationTimeInterval = 1.0 / 60;
        self.wantsLayer = YES;
        self.layer.backgroundColor = CGColorGetConstantColor(kCGColorBlack);
        _picture = [CALayer layer];
        _picture.contentsGravity = kCAGravityResizeAspect;
        _picture.magnificationFilter = preview ? kCAFilterLinear : kCAFilterNearest;
        _picture.actions = @{@"contents": NSNull.null, @"bounds": NSNull.null, @"position": NSNull.null};
        [self.layer addSublayer:_picture];
        // macOS keeps the process of a saver, and does not always stop its
        // views, after the saver ends.
        [NSDistributedNotificationCenter.defaultCenter addObserver:self selector:@selector(saverWillStop:)
                                                              name:@"com.apple.screensaver.willstop" object:nil];
    }
    return self;
}
- (void)dealloc { [NSDistributedNotificationCenter.defaultCenter removeObserver:self]; }
- (void)saverWillStop:(NSNotification *)note { if (!self.isPreview) [self stopAnimation]; }
- (void)startAnimation
{
    [super startAnimation];
    if (!Machine::views) Machine::views = [NSHashTable weakObjectsHashTable];
    _shown = 0;
    if (Machine::Start([NSBundle bundleForClass:self.class])) [Machine::views addObject:self];
}
- (void)stopAnimation
{
    [super stopAnimation];
    Machine::Release(self);
}
- (void)layout { [super layout]; _picture.frame = self.layer.bounds; }
- (void)drawRect:(NSRect)rect { [NSColor.blackColor setFill]; NSRectFill(rect); }
- (void)animateOneFrame
{
    auto *header = Machine::header;
    if (!header) return;
    header->alive.fetch_add(1);
    const uint32_t frame = header->frame.load(std::memory_order_acquire);
    if (!frame || frame == _shown) return;
    const auto size = header->size[frame & 1];
    const size_t length = size_t(size.width) * size.height * 4;
    if (!length || length > header->bytes) return;
    NSData *data = [NSData dataWithBytes:reinterpret_cast<const char *>(header) + HostPicture::Pixels + (frame & 1) * size_t(header->bytes) length:length];
    CGDataProviderRef provider = CGDataProviderCreateWithCFData((__bridge CFDataRef)data);
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGImageRef image = CGImageCreate(size.width, size.height, 8, 32, size.width * 4, space,
                                     kCGBitmapByteOrder32Little | CGBitmapInfo(kCGImageAlphaNoneSkipFirst), provider, nullptr, false, kCGRenderingIntentDefault);
    _picture.contentsScale = self.window.backingScaleFactor ?: 1;
    _picture.frame = self.layer.bounds;
    _picture.contents = (__bridge id)image;
    _shown = frame;
    CGImageRelease(image);
    CGColorSpaceRelease(space);
    CGDataProviderRelease(provider);
}
- (BOOL)hasConfigureSheet { return NO; }
- (NSWindow *)configureSheet { return nil; }
@end
