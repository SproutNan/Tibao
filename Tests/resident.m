#import <Cocoa/Cocoa.h>
#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>
#define AXIsProcessTrusted() false
#define IsSecureEventInputEnabled() false
#define main tibao_app_main
#import "../Source/Tibao.m"
#undef main
#include <assert.h>
@interface TestTibao:Tibao
@end
@implementation TestTibao
-(void)show:(NSString *)t sub:(NSString *)sub duration:(uint64_t)d{}
-(void)openSettings:(id)sender{}
-(void)refreshIcon{}
@end
int main(){@autoreleasepool{
    TestTibao *t=[TestTibao new];
    NSUserDefaults *prefs=NSUserDefaults.standardUserDefaults;
    [prefs removeObjectForKey:@"ProtectionPaused"];
    [t standby];[t restoreProtection];assert(state.mode==TB_LIVE && !active());
    [t reconnect:nil];assert(state.mode==TB_LIVE);
    [t standby];lockCount=1;[t restoreProtection];assert(state.mode==TB_PAUSED);
    [t leaveDesk:nil];assert(state.mode==TB_LIVE);
    [t standby];watch.on=true;[t restoreProtection];assert(state.mode==TB_PAUSED);
    [t stopWatch:nil];assert(state.mode==TB_LIVE);
    [t standby];lockCount=1;[t sessionOut:nil];assert(state.mode==TB_PAUSED && !deskEngaged());
    [t sessionIn:nil];assert(state.mode==TB_LIVE);
    [t togglePause:nil];assert(!protectionWanted() && state.mode==TB_PAUSED);
    [t restoreProtection];assert(state.mode==TB_PAUSED);
    [t standby];lockCount=1;[t leaveDesk:nil];assert(state.mode==TB_PAUSED);
    [t sessionOut:nil];[t sessionIn:nil];assert(state.mode==TB_PAUSED);
    [t togglePause:nil];assert(protectionWanted() && state.mode==TB_LIVE);
    [prefs removeObjectForKey:@"ProtectionPaused"];
    puts("Default protection, permission retry, observation, desk release, sleep and explicit pause passed");
}}
