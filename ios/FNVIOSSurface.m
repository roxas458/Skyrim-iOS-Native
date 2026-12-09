#import "FNVIOSSurface.h"
#import <pthread.h>
#import <math.h>

@implementation FNVIOSMetalView
+ (Class)layerClass { return CAMetalLayer.class; }
@end

static FNVIOSMetalView *surfaceView;
static pthread_mutex_t activeLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t activeChanged = PTHREAD_COND_INITIALIZER;
static BOOL surfaceActive;

static void onMain(dispatch_block_t block) {
    if (NSThread.isMainThread) block();
    else dispatch_sync(dispatch_get_main_queue(), block);
}

void fnv_ios_attach_surface(FNVIOSMetalView *view) {
    NSCAssert(NSThread.isMainThread, @"UIKit attachment must be on main");
    surfaceView = view;
}

void fnv_ios_set_active(BOOL active) {
    NSCAssert(NSThread.isMainThread, @"UIKit lifecycle must be on main");
    pthread_mutex_lock(&activeLock);
    surfaceActive = active;
    pthread_cond_broadcast(&activeChanged);
    pthread_mutex_unlock(&activeLock);
}

void fnv_wait_active(void) {
    // Guest render thread only. Blocking main would deadlock lifecycle events.
    if (NSThread.isMainThread) {
        NSCAssert(NO, @"Render thread must not be UIKit main");
        return;
    }
    pthread_mutex_lock(&activeLock);
    while (!surfaceActive) pthread_cond_wait(&activeChanged, &activeLock);
    pthread_mutex_unlock(&activeLock);
}

static BOOL validSize(CGSize size) {
    return isfinite(size.width) && isfinite(size.height)
        && size.width >= 1 && size.height >= 1
        && size.width <= 16384 && size.height <= 16384;
}

CAMetalLayer *fnv_surface(id<MTLDevice> device, CGSize size) {
    if (!device || !validSize(size)) return nil;
    __block CAMetalLayer *result = nil;
    onMain(^{
        if (!surfaceView) return;
        CAMetalLayer *layer = (CAMetalLayer *)surfaceView.layer;
        layer.device = device;
        layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
        layer.framebufferOnly = NO;
        layer.maximumDrawableCount = 3;
        layer.allowsNextDrawableTimeout = YES;
        layer.contentsGravity = kCAGravityResizeAspect;
        layer.drawableSize = size;
        CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        if (srgb) {
            layer.colorspace = srgb;
            CGColorSpaceRelease(srgb);
        }
        result = layer;
    });
    return result;
}

void fnv_resize_surface(CGSize size) {
    if (!validSize(size)) return;
    onMain(^{
        if (surfaceView) ((CAMetalLayer *)surfaceView.layer).drawableSize = size;
    });
}

void *fnv_host_view(void) {
    __block void *result = NULL;
    onMain(^{ result = (__bridge void *)surfaceView; });
    return result;
}
