#import <Cocoa/Cocoa.h>
#import "../Source/Desk.h"
#import "../Source/Service.h"
#include <assert.h>
static BOOL spin(BOOL (^condition)(void)){
    NSDate *end=[NSDate dateWithTimeIntervalSinceNow:3];
    while(!condition() && end.timeIntervalSinceNow>0)
        [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.01]];
    return condition();
}
int main(){@autoreleasepool{
    assert(peerRule() && consoleUID()==getuid());
    TBListener *handler=[TBListener new];
    NSXPCListener *listener=NSXPCListener.anonymousListener;
    [listener setConnectionCodeSigningRequirement:peerRule()];
    listener.delegate=handler; [listener activate];
    NSXPCConnection *c=[[NSXPCConnection alloc] initWithListenerEndpoint:listener.endpoint];
    c.remoteObjectInterface=lockInterface();[c setCodeSigningRequirement:peerRule()];[c activate];
    __block NSString *err=nil;
    id<TBLockRPC> proxy=[c remoteObjectProxyWithErrorHandler:^(NSError *e){NSLog(@"%@",e);abort();}];
    [proxy start:@[@0] trial:YES reply:^(NSString *msg){dispatch_async(dispatch_get_main_queue(),^{err=msg;});}];
    assert(spin(^BOOL{return err!=nil;}));assert([err isEqual:@"设备编号无效"]);
    assert(!deskEngaged());
    [c invalidate];[listener invalidate];
    owner=[TBSession new];owner.uid=getuid();lease=continuousMS()-1;checkLease();assert(!owner);
    owner=[TBSession new];owner.uid=getuid();lease=continuousMS()+2500;limit=continuousMS()-1;checkLease();assert(!owner);
    puts("Signed XPC request, invalid target rejection and lease expiry passed");
}}
