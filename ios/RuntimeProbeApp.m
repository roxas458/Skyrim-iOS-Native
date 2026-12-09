// Standalone physical-device surface smoke test, not a game or renderer test.
#import "FNVIOSSurface.h"
#import "GameplayEnvironment.h"
#import "FNVNativeMedia.h"
#import "BootDiagnostics.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
extern int fnv_ios_runtime_probe(void);

@interface SurfaceProbeController : UIViewController <UIDocumentPickerDelegate>
@property(nonatomic,strong) UILabel *status;
@property(nonatomic,strong) FNVIOSMetalView *metalView;
@property(nonatomic,assign) BOOL started;
@property(nonatomic,strong) FNVGameplayEnvironment *environment;
@property(nonatomic,strong) FNVInputOverlay *controls;
@property(nonatomic,strong) UILabel *dataLabel;
@property(nonatomic,strong) UIButton *importButton;
@property(nonatomic,strong) UIButton *testButton;
@property(nonatomic,assign) BOOL importing;
@property(nonatomic,assign) BOOL environmentReady;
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
    self.status.text=@"Skyrim Native 0.7.1\nRuntime test only — original game not yet launchable";
    self.environment=[FNVGameplayEnvironment new];
    NSError *error=nil;
    self.environmentReady=[self.environment prepare:&error];
    self.dataLabel=[UILabel new];self.dataLabel.textColor=UIColor.whiteColor;
    self.dataLabel.font=[UIFont systemFontOfSize:13];self.dataLabel.numberOfLines=0;
    self.dataLabel.textAlignment=NSTextAlignmentCenter;
    self.dataLabel.text=self.environmentReady?[self.environment dataStatus]:error.localizedDescription;
    self.importButton=[UIButton buttonWithType:UIButtonTypeSystem];
    [self.importButton setTitle:@"Import Data folder" forState:UIControlStateNormal];
    [self.importButton addTarget:self action:@selector(selectData) forControlEvents:UIControlEventTouchUpInside];
    self.testButton=[UIButton buttonWithType:UIButtonTypeSystem];
    [self.testButton setTitle:@"Run boot diagnostics" forState:UIControlStateNormal];
    [self.testButton addTarget:self action:@selector(runProbe) forControlEvents:UIControlEventTouchUpInside];
    self.importButton.enabled=self.environmentReady;
    self.testButton.enabled=self.environmentReady;
    UIStackView *stack=[[UIStackView alloc] initWithArrangedSubviews:@[self.dataLabel,self.importButton,self.testButton]];
    stack.axis=UILayoutConstraintAxisVertical;stack.spacing=4;stack.alignment=UIStackViewAlignmentCenter;
    stack.translatesAutoresizingMaskIntoConstraints=NO;[self.view addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [stack.centerXAnchor constraintEqualToAnchor:self.view.centerXAnchor],
        [stack.topAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.topAnchor constant:8],
        [stack.widthAnchor constraintLessThanOrEqualToAnchor:self.view.safeAreaLayoutGuide.widthAnchor multiplier:0.85]
    ]];
    self.controls=[FNVInputOverlay new];self.controls.translatesAutoresizingMaskIntoConstraints=NO;
    self.controls.hidden=YES;[self.view addSubview:self.controls];
    [NSLayoutConstraint activateConstraints:@[
        [self.controls.topAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.topAnchor],
        [self.controls.bottomAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.bottomAnchor],
        [self.controls.leadingAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.leadingAnchor],
        [self.controls.trailingAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.trailingAnchor]
    ]];
}
- (void)selectData {
    if(self.importing||self.started||!self.environmentReady)return;
    UIDocumentPickerViewController *picker=[[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[UTTypeFolder] asCopy:NO];
    picker.delegate=self;picker.allowsMultipleSelection=NO;
    [self presentViewController:picker animated:YES completion:nil];
}
- (void)documentPicker:(UIDocumentPickerViewController *)controller didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls {
    NSURL *folder=urls.firstObject;if(!folder||self.importing||self.started)return;
    self.importing=YES;self.importButton.enabled=NO;self.testButton.enabled=NO;
    self.dataLabel.text=@"Copying Data into the app's local storage…";
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0), ^{
        NSError *error=nil;BOOL ok=[self.environment importDataFolder:folder error:&error];
        dispatch_async(dispatch_get_main_queue(), ^{
            self.importing=NO;self.importButton.enabled=YES;self.testButton.enabled=YES;
            self.dataLabel.text=ok?[self.environment dataStatus]:(error.localizedDescription?:@"Import failed.");
        });
    });
}
- (void)runProbe {
    if (self.started||self.importing||!self.environmentReady) return;
    self.started = YES;
    self.importButton.hidden=YES;self.testButton.hidden=YES;
    self.controls.hidden=NO;[self.controls setInputActive:YES];
    self.status.text=@"Synthetic engine test — brief quiet stereo tone, then move either stick or use a gamepad";

    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            fnv_wait_active();
            fnv_ios_boot_begin();
            int result = fnv_ios_runtime_probe();
            fnv_ios_boot_finish(result);
            dispatch_async(dispatch_get_main_queue(), ^{
                [self.controls setInputActive:NO];self.controls.hidden=YES;
                self.status.text = result == 0
                    ? @"PASS: PE map, bound import, native dispatch, audio, saves, Metal\nBootDiagnostics.json saved in Files\nSynthetic engine probe — not Skyrim"
                    : [NSString stringWithFormat:@"FAIL: engine probe code %d — see BootDiagnostics.json in Files", result];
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
- (void)applicationDidBecomeActive:(UIApplication *)application {
    fnv_ios_set_active(YES);
    fnv_media_active(1);
    SurfaceProbeController *c=(SurfaceProbeController *)self.window.rootViewController;
    if(!c.controls.hidden)[c.controls setInputActive:YES];
}
- (void)applicationWillResignActive:(UIApplication *)application {
    SurfaceProbeController *c=(SurfaceProbeController *)self.window.rootViewController;
    [c.controls setInputActive:NO];fnv_ios_set_active(NO);fnv_media_active(0);
}
@end

int main(int argc, char **argv) {
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass(SurfaceProbeDelegate.class));
    }
}
