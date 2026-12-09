// Standalone physical-device surface smoke test, not a game or renderer test.
#import "FNVIOSSurface.h"
extern int fnv_ios_runtime_probe(void);

@interface SurfaceProbeController : UIViewController
@property(nonatomic,strong) UILabel *status;
@property(nonatomic,strong) FNVIOSMetalView *metalView;
@property(nonatomic,assign) BOOL started;
@end
@implementation SurfaceProbeController
- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = UIColor.blackColor;
    self.metalView = [[FNVIOSMetalView alloc] initWithFrame:CGRectZero];
    self.metalView.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:self.metalView];
    self.status = [UILabel new];
    self.status.translatesAutoresizingMaskIntoConstraints = NO;
    self.status.numberOfLines = 0;
    self.status.textAlignment = NSTextAlignmentCenter;
    self.status.textColor = UIColor.whiteColor;
    self.status.backgroundColor = [UIColor colorWithWhite:0 alpha:0.7];
    self.status.text = @"Skyrim Native — engine probe\nWaiting for Runtime";
    [self.view addSubview:self.status];
    [NSLayoutConstraint activateConstraints:@[
        [self.metalView.topAnchor constraintEqualToAnchor:self.view.topAnchor],
        [self.metalView.bottomAnchor constraintEqualToAnchor:self.view.bottomAnchor],
        [self.metalView.leadingAnchor constraintEqualToAnchor:self.view.leadingAnchor],
        [self.metalView.trailingAnchor constraintEqualToAnchor:self.view.trailingAnchor],
        [self.status.centerXAnchor constraintEqualToAnchor:self.view.centerXAnchor],
        [self.status.centerYAnchor constraintEqualToAnchor:self.view.centerYAnchor],
        [self.status.widthAnchor constraintLessThanOrEqualToAnchor:self.view.safeAreaLayoutGuide.widthAnchor]
    ]];
    fnv_ios_attach_surface(self.metalView);
}
- (void)viewDidAppear:(BOOL)animated {
    [super viewDidAppear:animated];
    if (self.started) return;
    self.started = YES;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            fnv_wait_active();
            int result = fnv_ios_runtime_probe();
            dispatch_async(dispatch_get_main_queue(), ^{
                self.status.text = result == 0
                    ? @"PASS: recompiled fixture, Win32, heap, PCM and 60 D3D9/Metal frames\nSynthetic engine probe — not Skyrim"
                    : [NSString stringWithFormat:@"FAIL: engine probe stage %d", result];
            });
        }
    });
}
@end

@interface SurfaceProbeDelegate : UIResponder <UIApplicationDelegate>
@property(nonatomic,strong) UIWindow *window;
@end
@implementation SurfaceProbeDelegate
- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options {
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = [SurfaceProbeController new];
    [self.window makeKeyAndVisible];
    return YES;
}
- (void)applicationDidBecomeActive:(UIApplication *)application { fnv_ios_set_active(YES); }
- (void)applicationWillResignActive:(UIApplication *)application { fnv_ios_set_active(NO); }
@end

int main(int argc, char **argv) {
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass(SurfaceProbeDelegate.class));
    }
}
