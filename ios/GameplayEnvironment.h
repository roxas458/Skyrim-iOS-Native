#pragma once
#import <UIKit/UIKit.h>

@interface FNVGameplayEnvironment : NSObject
@property(nonatomic,readonly) NSURL *gameRoot;
@property(nonatomic,readonly) NSURL *dataRoot;
@property(nonatomic,readonly) NSURL *saveRoot;
- (BOOL)prepare:(NSError **)error;
- (NSString *)dataStatus;
- (BOOL)importDataFolder:(NSURL *)folder error:(NSError **)error;
@end

@interface FNVInputOverlay : UIView
- (void)setInputActive:(BOOL)active;
@end
