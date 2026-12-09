#import "GameplayEnvironment.h"
#import "FNVPad.h"
#import <GameController/GameController.h>
#import <math.h>
#import <stdlib.h>
#import <sys/stat.h>
#import <unistd.h>

static NSError *envError(NSString *message) {
    return [NSError errorWithDomain:@"SkyrimNative.Environment" code:1
                            userInfo:@{NSLocalizedDescriptionKey:message}];
}
static BOOL reject(NSError **error,NSString *message) {
    if(error) *error=envError(message);
    return NO;
}
static BOOL directoryOK(NSURL *url) {
    struct stat s;
    return lstat(url.fileSystemRepresentation,&s)==0 && S_ISDIR(s.st_mode);
}
static BOOL regularNonempty(NSURL *url) {
    struct stat s;
    return lstat(url.fileSystemRepresentation,&s)==0 && S_ISREG(s.st_mode) && s.st_size>0;
}

@implementation FNVGameplayEnvironment {
    NSURL *_gameRoot, *_dataRoot, *_saveRoot, *_userRoot, *_iniRoot;
}
@synthesize gameRoot=_gameRoot,dataRoot=_dataRoot,saveRoot=_saveRoot;
- (BOOL)prepare:(NSError **)error {
    NSFileManager *fm=NSFileManager.defaultManager;
    NSURL *docs=[fm URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
    if(!docs) return reject(error,@"Documents directory unavailable.");
    _gameRoot=[docs URLByAppendingPathComponent:@"Skyrim" isDirectory:YES];
    _dataRoot=[_gameRoot URLByAppendingPathComponent:@"Data" isDirectory:YES];
    _userRoot=[docs URLByAppendingPathComponent:@"UserDocuments" isDirectory:YES];
    _saveRoot=[_userRoot URLByAppendingPathComponent:@"My Games/Skyrim/Saves" isDirectory:YES];
    _iniRoot=[_userRoot URLByAppendingPathComponent:@"My Games/Skyrim" isDirectory:YES];
    for(NSURL *u in @[_gameRoot,_userRoot,_iniRoot,_saveRoot]) {
        if(![fm createDirectoryAtURL:u withIntermediateDirectories:YES attributes:nil error:error]) return NO;
        if(!directoryOK(u)) return reject(error,@"Expected a real local directory.");
    }
    // Root paths are passed to the existing MacBeth Win32/VFS adapter.
    // Configure only before the guest thread begins, never mutate during a session.
    if(setenv("SKYRIM_ROOT",_gameRoot.fileSystemRepresentation,1)||
       setenv("SKYRIM_USER_DIR",_userRoot.fileSystemRepresentation,1)||
       setenv("FNV_SAVES_DIR",_saveRoot.fileSystemRepresentation,1)||
       setenv("FNV_PROFILE_INI_DIR",_iniRoot.fileSystemRepresentation,1))
        return reject(error,@"Could not configure guest paths.");
    return YES;
}
- (NSString *)statusFor:(NSURL *)folder {
    if(!directoryOK(folder)) return @"Data missing — select your own Skyrim Data folder.";
    NSArray<NSURL *> *items=[NSFileManager.defaultManager contentsOfDirectoryAtURL:folder
             includingPropertiesForKeys:nil options:0 error:nil];
    if(!items) return @"Data directory could not be read.";
    BOOL master=NO,archive=NO;
    NSUInteger dlc=0;
    for(NSURL *u in items) {
        if(!regularNonempty(u)) continue;
        NSString *name=u.lastPathComponent.lowercaseString;
        if([name isEqualToString:@"skyrim.esm"]) master=YES;
        if([name hasPrefix:@"skyrim - "]&&[name hasSuffix:@".bsa"]) archive=YES;
        if([@[@"dawnguard.esm",@"hearthfires.esm",@"dragonborn.esm"] containsObject:name]) ++dlc;
    }
    if(!master||!archive) return @"Data incomplete: Skyrim.esm and base BSA required.";
    return [NSString stringWithFormat:@"Data detected • DLC masters %lu/3 • not validated in-game",(unsigned long)dlc];
}
- (NSString *)dataStatus { return [self statusFor:_dataRoot]; }
- (BOOL)importDataFolder:(NSURL *)folder error:(NSError **)error {
    NSFileManager *fm=NSFileManager.defaultManager;
    if([fm fileExistsAtPath:_dataRoot.path])
        return reject(error,@"Data already exists. Keep it or move it manually using Files before importing another copy.");
    if(![folder.lastPathComponent.lowercaseString isEqualToString:@"data"])
        return reject(error,@"Select the Data folder itself, not the game executable.");
    BOOL scoped=[folder startAccessingSecurityScopedResource];
    NSFileCoordinator *coordinator=[[NSFileCoordinator alloc] initWithFilePresenter:nil];
    __block NSError *localError=nil;
    __block BOOL ok=NO;
    [coordinator coordinateReadingItemAtURL:folder options:NSFileCoordinatorReadingWithoutChanges
        error:&localError byAccessor:^(NSURL *source) {
        if(!directoryOK(source)||![[self statusFor:source] hasPrefix:@"Data detected"]) {
            localError=envError(@"Missing readable base game resources."); return;
        }
        // Reject links and special files before copying; no executable loading.
        __block NSError *scanError=nil;
        NSDirectoryEnumerator<NSURL *> *walk=[fm enumeratorAtURL:source
            includingPropertiesForKeys:@[NSURLIsSymbolicLinkKey,NSURLIsDirectoryKey,NSURLIsRegularFileKey,NSURLFileSizeKey]
            options:0 errorHandler:^BOOL(NSURL *u,NSError *e){scanError=e;return NO;}];
        if(!walk){localError=envError(@"Could not enumerate Data.");return;}
        unsigned long long bytes=0;
        NSUInteger count=0;
        for(NSURL *u in walk) {
            struct stat st;
            if(++count>250000||lstat(u.fileSystemRepresentation,&st)!=0||
               (!S_ISREG(st.st_mode)&&!S_ISDIR(st.st_mode))) {
                localError=envError(@"Data contains an unsupported file or too many entries.");return;
            }
            if(S_ISREG(st.st_mode)) {
                if(st.st_size<0||(unsigned long long)st.st_size>UINT64_MAX-bytes) {
                    localError=envError(@"Invalid file size.");return;
                }
                bytes+=(unsigned long long)st.st_size;
            }
        }
        if(scanError){localError=scanError;return;}
        NSDictionary *attrs=[fm attributesOfFileSystemForPath:self.gameRoot.path error:&localError];
        if(!attrs)return;
        unsigned long long freeBytes=[attrs[NSFileSystemFreeSize] unsignedLongLongValue];
        if(bytes>freeBytes||freeBytes-bytes<256ull*1024*1024){
            localError=envError(@"Not enough free storage for a local Data copy.");return;
        }
        NSURL *stage=[self.gameRoot URLByAppendingPathComponent:[@".import-" stringByAppendingString:NSUUID.UUID.UUIDString] isDirectory:YES];
        if(![fm copyItemAtURL:source toURL:stage error:&localError]){
            [fm removeItemAtURL:stage error:nil];return;
        }
        // Recheck the staged tree, including symlinks, before publishing it.
        scanError=nil;
        NSDirectoryEnumerator<NSURL *> *copied=[fm enumeratorAtURL:stage includingPropertiesForKeys:nil options:0
            errorHandler:^BOOL(NSURL *u,NSError *e){scanError=e;return NO;}];
        BOOL valid=copied!=nil;
        for(NSURL *u in copied){
            struct stat st;
            if(lstat(u.fileSystemRepresentation,&st)!=0||(!S_ISREG(st.st_mode)&&!S_ISDIR(st.st_mode))){
                valid=NO;break;
            }
        }
        if(!valid||scanError||![[self statusFor:stage] hasPrefix:@"Data detected"]){
            localError=scanError?:envError(@"Staged Data failed validation.");
            [fm removeItemAtURL:stage error:nil];return;
        }
        ok=[fm moveItemAtURL:stage toURL:self.dataRoot error:&localError];
        if(!ok)[fm removeItemAtURL:stage error:nil];
    }];
    if(scoped)[folder stopAccessingSecurityScopedResource];
    if(!ok&&error)*error=localError?:envError(@"Import did not complete.");
    return ok;
}
@end

// The overlay feeds the existing XInput bridge. All UI state is main-thread only;
// FNVPad.c synchronizes guest-side reads. Physical pad takes precedence when present.
@interface FNVStick : UIView
@property(nonatomic,copy) void (^changed)(float,float);
@end
@implementation FNVStick {
    UIView *_knob;
    UITouch *_touch;
}
- (instancetype)initWithFrame:(CGRect)frame {
    if((self=[super initWithFrame:frame])){
        self.backgroundColor=[UIColor colorWithWhite:0 alpha:0.35];
        self.layer.borderColor=[UIColor colorWithWhite:1 alpha:0.6].CGColor;
        self.layer.borderWidth=1;
        _knob=[UIView new];_knob.backgroundColor=[UIColor colorWithWhite:1 alpha:0.5];
        _knob.userInteractionEnabled=NO;[self addSubview:_knob];
    }return self;
}
- (void)layoutSubviews {
    [super layoutSubviews];
    self.layer.cornerRadius=MIN(self.bounds.size.width,self.bounds.size.height)/2;
    _knob.bounds=CGRectMake(0,0,30,30);_knob.layer.cornerRadius=15;
    if(!_touch)_knob.center=CGPointMake(CGRectGetMidX(self.bounds),CGRectGetMidY(self.bounds));
}
- (void)update:(UITouch *)touch {
    CGPoint p=[touch locationInView:self];
    CGPoint c=CGPointMake(CGRectGetMidX(self.bounds),CGRectGetMidY(self.bounds));
    CGFloat r=MAX(1,MIN(self.bounds.size.width,self.bounds.size.height)/2-15);
    float x=(p.x-c.x)/r,y=(p.y-c.y)/r;
    float mag=hypotf(x,y);if(mag>1){x/=mag;y/=mag;}
    _knob.center=CGPointMake(c.x+x*r,c.y+y*r);
    if(self.changed)self.changed(x,-y);
}
- (void)reset {
    _touch=nil;_knob.center=CGPointMake(CGRectGetMidX(self.bounds),CGRectGetMidY(self.bounds));
    if(self.changed)self.changed(0,0);
}
- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    if(!_touch){_touch=touches.anyObject;[self update:_touch];}
}
- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {if(_touch&&[touches containsObject:_touch])[self update:_touch];}
- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {if(_touch&&[touches containsObject:_touch])[self reset];}
- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {[self reset];}
@end

static int16_t axis(float f){return (int16_t)lrintf(fmaxf(-1,fminf(1,f))*32767);}
static uint8_t trigger(float f){return (uint8_t)lrintf(fmaxf(0,fminf(1,f))*255);}
@implementation FNVInputOverlay {
    FNVStick *_left,*_right;
    NSMutableArray<UIButton *> *_buttons;
    CADisplayLink *_poll;
    FNVPadState _touchState;
    BOOL _active;
}
- (instancetype)initWithFrame:(CGRect)frame {
    if((self=[super initWithFrame:frame])){
        self.backgroundColor=UIColor.clearColor;
        _buttons=[NSMutableArray new];
        _left=[FNVStick new];_right=[FNVStick new];
        [self addSubview:_left];[self addSubview:_right];
        __weak FNVInputOverlay *weak=self;
        _left.changed=^(float x,float y){FNVInputOverlay *s=weak;if(s){s->_touchState.lx=axis(x);s->_touchState.ly=axis(y);}};
        _right.changed=^(float x,float y){FNVInputOverlay *s=weak;if(s){s->_touchState.rx=axis(x);s->_touchState.ry=axis(y);}};
        NSArray *labels=@[@"A",@"B",@"X",@"Y",@"LB",@"RB",@"Menu"];
        int masks[]={0x1000,0x2000,0x4000,0x8000,0x0100,0x0200,0x0010};
        for(NSUInteger i=0;i<labels.count;i++){
            UIButton *b=[UIButton buttonWithType:UIButtonTypeSystem];
            [b setTitle:labels[i] forState:UIControlStateNormal];b.tag=masks[i];
            b.tintColor=UIColor.whiteColor;b.backgroundColor=[UIColor colorWithWhite:0 alpha:0.5];
            b.layer.cornerRadius=12;
            [b addTarget:self action:@selector(down:) forControlEvents:UIControlEventTouchDown];
            [b addTarget:self action:@selector(up:) forControlEvents:UIControlEventTouchUpInside|UIControlEventTouchUpOutside|UIControlEventTouchCancel];
            [self addSubview:b];[_buttons addObject:b];
        }
    }return self;
}
- (void)layoutSubviews {
    [super layoutSubviews];
    CGFloat w=self.bounds.size.width,h=self.bounds.size.height;
    CGFloat size=MIN(104,MIN(w/4,h/3));
    _left.frame=CGRectMake(14,h-size-16,size,size);
    _right.frame=CGRectMake(w-size-14,h-size-16,size,size);
    for(NSUInteger i=0;i<_buttons.count;i++){
        UIButton *b=_buttons[i];
        if(i<4)b.frame=CGRectMake(w-100+(i%2)*44,h-size-106+(i/2)*44,42,42);
        else b.frame=CGRectMake(14+(i-4)*54,12,52,36);
    }
}
- (UIView *)hitTest:(CGPoint)p withEvent:(UIEvent *)event {
    UIView *v=[super hitTest:p withEvent:event];return v==self?nil:v;
}
- (void)down:(UIButton *)b{_touchState.buttons|=(uint16_t)b.tag;}
- (void)up:(UIButton *)b{_touchState.buttons&=(uint16_t)~b.tag;}
- (void)setInputActive:(BOOL)active {
    _active=active;
    if(active&&!_poll){
        _poll=[CADisplayLink displayLinkWithTarget:self selector:@selector(poll)];
        [_poll addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    }else if(!active){
        [_poll invalidate];_poll=nil;[_left reset];[_right reset];
        memset(&_touchState,0,sizeof _touchState);fnv_pad_physical_state(NULL,0);
    }
}
- (void)poll {
    if(!_active)return;
    FNVPadState s=_touchState;
    GCExtendedGamepad *p=nil;
    for(GCController *c in GCController.controllers){if(c.extendedGamepad){p=c.extendedGamepad;break;}}
    if(p){
        memset(&s,0,sizeof s);
        s.lx=axis(p.leftThumbstick.xAxis.value);s.ly=axis(p.leftThumbstick.yAxis.value);
        s.rx=axis(p.rightThumbstick.xAxis.value);s.ry=axis(p.rightThumbstick.yAxis.value);
        s.left_trigger=trigger(p.leftTrigger.value);s.right_trigger=trigger(p.rightTrigger.value);
        if(p.buttonA.isPressed)s.buttons|=0x1000;if(p.buttonB.isPressed)s.buttons|=0x2000;
        if(p.buttonX.isPressed)s.buttons|=0x4000;if(p.buttonY.isPressed)s.buttons|=0x8000;
        if(p.leftShoulder.isPressed)s.buttons|=0x0100;if(p.rightShoulder.isPressed)s.buttons|=0x0200;
        if(p.buttonMenu.isPressed)s.buttons|=0x0010;if(p.buttonOptions.isPressed)s.buttons|=0x0020;
        if(p.leftThumbstickButton.isPressed)s.buttons|=0x0040;if(p.rightThumbstickButton.isPressed)s.buttons|=0x0080;
        if(p.dpad.up.isPressed)s.buttons|=1;if(p.dpad.down.isPressed)s.buttons|=2;
        if(p.dpad.left.isPressed)s.buttons|=4;if(p.dpad.right.isPressed)s.buttons|=8;
    }
    fnv_pad_physical_state(&s,1);
}
@end
