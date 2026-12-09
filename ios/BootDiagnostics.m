#import "BootDiagnostics.h"
#import <Foundation/Foundation.h>

static NSString *lastStage;
static NSMutableArray<NSDictionary *> *events;
static void record(NSString *stage,NSString *state,NSNumber *result){
    @synchronized(NSFileManager.class){
        if(!events)events=[NSMutableArray new];
        if(events.count>=64)[events removeObjectAtIndex:0];
        [events addObject:@{@"stage":stage,@"state":state,
                            @"uptime":@(NSProcessInfo.processInfo.systemUptime)}];
        NSURL *docs=[NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory
                         inDomains:NSUserDomainMask].firstObject;
        if(!docs)return;
        NSDictionary *report=@{@"schema":@1,@"version":@"0.7.1",
             @"mode":@"synthetic_boot_probe",@"last_stage":stage,@"state":state,
             @"result":result?:NSNull.null,@"original_game_executed":@NO,
             @"events":[events copy]};
        NSError *error=nil;
        NSData *bytes=[NSJSONSerialization dataWithJSONObject:report options:NSJSONWritingPrettyPrinted error:&error];
        if(bytes && ![bytes writeToURL:[docs URLByAppendingPathComponent:@"BootDiagnostics.json"]
                                options:NSDataWritingAtomic error:&error])
            NSLog(@"[boot] diagnostic write failed: %@",error.localizedDescription);
        NSLog(@"[boot] %@ %@",stage,state);
    }
}
void fnv_ios_boot_begin(void){
    @synchronized(NSFileManager.class){events=[NSMutableArray new];lastStage=@"begin";}
    record(@"begin",@"running",nil);
}
void fnv_ios_boot_stage(const char *stage){
    NSString *name=[NSString stringWithUTF8String:stage];
    if(!name)return;
    @synchronized(NSFileManager.class){lastStage=name;}
    record(name,@"running",nil);
}
void fnv_ios_boot_finish(int result){
    NSString *stage;
    @synchronized(NSFileManager.class){stage=lastStage?:@"unknown";}
    record(stage,result==0?@"passed":@"failed",@(result));
}
