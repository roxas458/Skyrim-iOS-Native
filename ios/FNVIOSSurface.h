#pragma once
#import <UIKit/UIKit.h>
#import "FNVSurface.h"

// All lifecycle/attachment calls must run on the UIKit main thread.
@interface FNVIOSMetalView : UIView
@end
void fnv_ios_attach_surface(FNVIOSMetalView *view);
void fnv_ios_set_active(BOOL active);
