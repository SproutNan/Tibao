#pragma once
#import <ServiceManagement/ServiceManagement.h>
#import <Security/Security.h>
#import <SystemConfiguration/SystemConfiguration.h>
#import <unistd.h>
#import <mach/mach_time.h>
#define TB_SERVICE @"local.tibao.KeyboardGuard.Lock16"
static SMAppService *lockService(void){
    return [SMAppService daemonServiceWithPlistName:TB_SERVICE @".plist"];
}
// Both roles run the same hardened executable. Pin both ends to the exact signed build.
static NSString *peerRule(void){
    SecCodeRef code=NULL; SecStaticCodeRef sc=NULL; CFDictionaryRef info=NULL;
    if(SecCodeCopySelf(0,&code))return nil;
    if(!SecCodeCopyStaticCode(code,0,&sc)){
        SecCodeCopySigningInformation(sc,kSecCSSigningInformation,&info);
        CFRelease(sc);
    }
    CFRelease(code);
    NSDictionary *dict=CFBridgingRelease(info);
    NSData *digest=dict[(__bridge NSString *)kSecCodeInfoUnique];
    if(digest.length!=20)return nil;
    NSMutableString *rule=[NSMutableString stringWithString:@"cdhash H\""];
    for(NSUInteger i=0;i<digest.length;i++)[rule appendFormat:@"%02x",((const unsigned char *)digest.bytes)[i]];
    [rule appendString:@"\""];return rule;
}
static uid_t consoleUID(void){
    uid_t uid=0;
    CFStringRef user=SCDynamicStoreCopyConsoleUser(NULL,&uid,NULL);
    if(!user)return 0;
    CFRelease(user);return uid;
}
@protocol TBLockRPC
- (void)start:(NSArray<NSNumber *> *)ids trial:(BOOL)trial reply:(void (^)(NSString *))reply;
- (void)pulse:(void (^)(BOOL))reply;
- (void)releaseLock:(void (^)(BOOL))reply;
@end
static NSXPCInterface *lockInterface(void){
    NSXPCInterface *i=[NSXPCInterface interfaceWithProtocol:@protocol(TBLockRPC)];
    [i setClasses:[NSSet setWithObjects:NSArray.class,NSNumber.class,nil] forSelector:@selector(start:trial:reply:) argumentIndex:0 ofReply:NO];
    return i;
}
static uint64_t continuousMS(void){
    mach_timebase_info_data_t t;mach_timebase_info(&t);
    return (uint64_t)((double)mach_continuous_time()*t.numer/t.denom/1000000.);
}
@interface TBSession:NSObject<TBLockRPC>
@property uid_t uid;
@property BOOL ended;
@end
static TBSession *owner;
static uint64_t lease,limit;
static BOOL unlockSession(TBSession *session){
    if(!owner || session!=owner)return NO;
    owner=nil; lease=limit=0;return deskStop();
}
static void checkLease(void){
    uint64_t now=continuousMS();
    if(owner && (now>=lease || (limit && now>=limit) || rescue || deskDetached ||
        owner.uid!=consoleUID() || !deskIntact()))unlockSession(owner);
}
@implementation TBSession
-(void)start:(NSArray<NSNumber *> *)ids trial:(BOOL)trial reply:(void (^)(NSString *))reply{
    dispatch_async(dispatch_get_main_queue(),^{
        if(self.ended || !self.uid || self.uid!=consoleUID() || owner || !ids.count || ids.count>64){
            reply(@"会话不可用，或另一会话正在屏蔽");return;
        }
        for(id n in ids)if(![n isKindOfClass:NSNumber.class] || ![n unsignedLongLongValue]){
            reply(@"设备编号无效");return;
        }
        selection=[NSMutableSet setWithArray:ids];
        if(selection.count!=ids.count){reply(@"设备重复");return;}
        NSString *err=deskStart();
        if(!err){
            owner=self;lease=continuousMS()+2500;
            limit=trial?continuousMS()+15000:0;
        }
        reply(err?:@"");
    });
}
-(void)pulse:(void (^)(BOOL))reply{
    dispatch_async(dispatch_get_main_queue(),^{
        checkLease();BOOL active=owner==self;
        if(active)lease=continuousMS()+2500;
        reply(active);
    });
}
-(void)releaseLock:(void (^)(BOOL))reply{
    dispatch_async(dispatch_get_main_queue(),^{reply(owner!=self || unlockSession(self));});
}
@end
@interface TBListener:NSObject<NSXPCListenerDelegate>
@end
@implementation TBListener
-(BOOL)listener:(NSXPCListener *)listener shouldAcceptNewConnection:(NSXPCConnection *)c{
    if(!c.effectiveUserIdentifier || c.effectiveUserIdentifier!=consoleUID())return NO;
    TBSession *session=[TBSession new]; session.uid=c.effectiveUserIdentifier;
    c.exportedInterface=lockInterface();c.exportedObject=session;
    c.invalidationHandler=^{dispatch_async(dispatch_get_main_queue(),^{session.ended=YES;unlockSession(session);});};
    [c activate];return YES;
}
@end
static int runService(void){
    NSString *rule=peerRule();if(!rule)return 2;
    NSXPCListener *l=[[NSXPCListener alloc] initWithMachServiceName:TB_SERVICE];
    __attribute__((objc_precise_lifetime)) TBListener *delegate=[TBListener new];
    l.delegate=delegate;[l setConnectionCodeSigningRequirement:rule];[l activate];
    [NSTimer scheduledTimerWithTimeInterval:0.2 repeats:YES block:^(NSTimer *timer){
        (void)timer; @autoreleasepool {checkLease();}
    }];
    [[NSRunLoop mainRunLoop] run];[l invalidate];return 0;
}
// Main process: never opens a HID device. Bound waits even if launchd is unavailable.
static NSXPCConnection *channel;
static NSString *deskError;
static uint64_t lastAck;
static int checkServiceStatus(void){
    SMAppServiceStatus state=lockService().status;
    printf("SMAppService status %ld\n",(long)state);
    if(state!=SMAppServiceStatusEnabled || !peerRule())return 1;
    NSXPCConnection *c=[[NSXPCConnection alloc] initWithMachServiceName:TB_SERVICE options:NSXPCConnectionPrivileged];
    c.remoteObjectInterface=lockInterface();[c setCodeSigningRequirement:peerRule()];[c activate];
    dispatch_semaphore_t wait=dispatch_semaphore_create(0);
    __block BOOL ok=NO;
    id<TBLockRPC> proxy=[c remoteObjectProxyWithErrorHandler:^(NSError *e){
        NSLog(@"XPC %@",e);dispatch_semaphore_signal(wait);
    }];
    [proxy pulse:^(BOOL active){(void)active;ok=YES;dispatch_semaphore_signal(wait);}];
    BOOL success=!dispatch_semaphore_wait(wait,dispatch_time(DISPATCH_TIME_NOW,4*NSEC_PER_SEC)) && ok;
    [c invalidate];printf("Service handshake %s\n",success?"OK":"failed");return success?0:2;
}
static BOOL remoteStop(void){
    NSXPCConnection *c=channel;channel=nil;
    BOOL ok=YES;
    if(c){
        dispatch_semaphore_t done=dispatch_semaphore_create(0);
        __block BOOL released=NO;
        [[c remoteObjectProxyWithErrorHandler:^(NSError *e){(void)e;dispatch_semaphore_signal(done);}]
            releaseLock:^(BOOL r){released=r;dispatch_semaphore_signal(done);}];
        ok=!dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,700*NSEC_PER_MSEC)) && released;
        [c invalidate];
    }
    lockCount=0;deskStop();return ok;
}
static NSString *remoteStart(BOOL quick){
    if(lockService().status!=SMAppServiceStatusEnabled)return @"请先在菜单中启用锁键服务";
    NSString *rule=peerRule();if(!rule)return @"无法验证本机程序签名";
    if(!deskRegister()){remoteStop();return @"紧急快捷键已被占用";}
    channel=[[NSXPCConnection alloc] initWithMachServiceName:TB_SERVICE options:NSXPCConnectionPrivileged];
    channel.remoteObjectInterface=lockInterface();[channel setCodeSigningRequirement:rule];[channel activate];
    dispatch_semaphore_t done=dispatch_semaphore_create(0);
    __block NSString *error=@"锁键服务无响应，请检查登录项与扩展";
    id<TBLockRPC> proxy=[channel remoteObjectProxyWithErrorHandler:^(NSError *e){
        error=[NSString stringWithFormat:@"锁键服务连接失败（%ld）",(long)e.code];dispatch_semaphore_signal(done);
    }];
    [proxy start:selection.allObjects trial:quick reply:^(NSString *msg){error=msg;dispatch_semaphore_signal(done);}];
    if(dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,4*NSEC_PER_SEC))){
        remoteStop();return @"启动超时，已断开服务";
    }
    if(error.length){remoteStop();return error;}
    NSMutableArray *titles=[NSMutableArray array];
    for(NSNumber *key in selection)[titles addObject:deskProfiles[key][@"title"]?:@"键盘"];
    lastAck=continuousMS();deskLabel=[titles componentsJoinedByString:@"、"];lockCount=(unsigned)selection.count;
    return nil;
}
static void remotePulse(void){
    if(continuousMS()-lastAck>2200){rescue=true;return;}
    NSXPCConnection *c=channel;
    void (^finish)(BOOL)=^(BOOL ok){
        dispatch_async(dispatch_get_main_queue(),^{if(channel==c){if(ok)lastAck=continuousMS();else rescue=true;}});
    };
    [[c remoteObjectProxyWithErrorHandler:^(NSError *e){(void)e;finish(NO);}] pulse:finish];
}
