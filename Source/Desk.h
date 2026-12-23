#ifndef TIBAO_DESK_H
#define TIBAO_DESK_H
#import <IOKit/hid/IOHIDManager.h>
#import <IOKit/hid/IOHIDDevice.h>
#include "DevicePolicy.h"

#include "Escape.h"
#import <Carbon/Carbon.h>
#import <IOKit/IOKitLib.h>
// All updates run on the main run loop. Each seized interface has its own chord.
typedef struct { IOHIDDeviceRef dev; unsigned mask; } DeskLock;
static DeskLock locks[64];
static unsigned lockCount;
static bool rescue;
// On unseized keyboards reserve just the emergency shortcut during a lock.
static EventHotKeyRef deskHotKey;
static EventHandlerRef deskHandler;
static const EventHotKeyID deskShortcut={'TBao',1};
static OSStatus deskHotEvent(EventHandlerCallRef next,EventRef event,void *context){
    (void)next;(void)context;
    EventHotKeyID key={0};
    if(GetEventParameter(event,kEventParamDirectObject,typeEventHotKeyID,NULL,sizeof key,NULL,&key)!=noErr ||
       key.signature!=deskShortcut.signature || key.id!=deskShortcut.id || !lockCount)
        return eventNotHandledErr;
    rescue=true;
    return noErr;
}
static bool deskRegister(void){
    EventTypeSpec type={kEventClassKeyboard,kEventHotKeyPressed};
    if(InstallApplicationEventHandler(deskHotEvent,1,&type,NULL,&deskHandler)!=noErr)return false;
    return RegisterEventHotKey(kVK_Escape,controlKey|optionKey,deskShortcut,GetApplicationEventTarget(),0,&deskHotKey)==noErr;
}
static NSString *deskLabel;
static NSMutableSet<NSNumber *> *selection;
static IOHIDManagerRef deskManager;

static CFSetRef deskOriginal;
static uint64_t deskUntil;
static bool deskDetached;
static bool deskEngaged(void) { return lockCount>0; }
static void deskRemoval(void *data, IOReturn result, void *sender, IOHIDDeviceRef dev) {
    (void)data; (void)result; (void)sender;
    if (deskOriginal && CFSetContainsValue(deskOriginal,dev)) deskDetached=true;
}
static bool deskIntact(void) {
    if (deskDetached || !deskManager || !deskOriginal) return false;
    CFSetRef current=IOHIDManagerCopyDevices(deskManager);
    if (!current) return false;
    const void *items[64];
    CFIndex count=CFSetGetCount(deskOriginal);
    bool intact=count>0 && count<=64;
    if (intact) {
        CFSetGetValues(deskOriginal,items);
        for(CFIndex i=0;i<count;i++) if(!CFSetContainsValue(current,items[i])) { intact=false;break; }
    }
    CFRelease(current);
    return intact;
}
static bool deskStop(void) {
    bool ok=true;
    if(deskHotKey){UnregisterEventHotKey(deskHotKey);deskHotKey=NULL;}
    if(deskHandler){RemoveEventHandler(deskHandler);deskHandler=NULL;}
    while(lockCount) {
        DeskLock *l=&locks[--lockCount];
        IOHIDDeviceUnscheduleFromRunLoop(l->dev,CFRunLoopGetMain(),kCFRunLoopCommonModes);
        IOHIDDeviceRegisterInputValueCallback(l->dev,NULL,NULL);
        if(IOHIDDeviceClose(l->dev,kIOHIDOptionsTypeSeizeDevice)!=kIOReturnSuccess)ok=false;
        CFRelease(l->dev); *l=(DeskLock){0};
    }
    rescue=false; deskLabel=nil;
    if (deskManager) {
        IOHIDManagerUnscheduleFromRunLoop(deskManager,CFRunLoopGetMain(),kCFRunLoopCommonModes);
        CFRelease(deskManager); deskManager=NULL;
    }
    if (deskOriginal) { CFRelease(deskOriginal);deskOriginal=NULL; }
    deskUntil=0; deskDetached=false;
    return ok;
}
static id deskProp(IOHIDDeviceRef dev, NSString *key) {
    return (__bridge id)IOHIDDeviceGetProperty(dev,(__bridge CFStringRef)key);
}
static int deskNumber(IOHIDDeviceRef dev, NSString *key) {
    id p=deskProp(dev,key);
    return [p isKindOfClass:[NSNumber class]]?[(NSNumber *)p intValue]:-1;
}
static TBRole deskRole(IOHIDDeviceRef dev) {
    id prod=deskProp(dev,@"Product"), bus=deskProp(dev,@"Transport");
    if(![prod isKindOfClass:[NSString class]] || ![bus isKindOfClass:[NSString class]])return TB_OTHER;
    NSArray *pairs=deskProp(dev,@"DeviceUsagePairs");
    if(![pairs isKindOfClass:NSArray.class])return TB_OTHER;
    bool keyboard=false, pointer=false;
    for(NSDictionary *pair in pairs){
        if(![pair isKindOfClass:NSDictionary.class])return TB_OTHER;
        int page=[pair[@"DeviceUsagePage"] intValue], usage=[pair[@"DeviceUsage"] intValue];
        if(page==1 && usage==6)keyboard=true;
        if((page==1 && (usage==1 || usage==2)) || page==13)pointer=true;
    }
    TBDevice spec={[(NSString *)prod UTF8String],[(NSString *)bus UTF8String],
        deskNumber(dev,@"VendorID"),deskNumber(dev,@"Built-In"),
        deskNumber(dev,@"PrimaryUsagePage")==1 && deskNumber(dev,@"PrimaryUsage")==6 &&
        keyboard, pointer};
    return tb_device_role(spec);
}
static NSNumber *deskID(IOHIDDeviceRef d) {
    uint64_t n=0;
    io_service_t service=IOHIDDeviceGetService(d);
    if(!service || IORegistryEntryGetRegistryEntryID(service,&n)!=KERN_SUCCESS || !n)return nil;
    return @(n);
}
static IOHIDManagerRef deskCreate(void){
    IOHIDManagerRef m=IOHIDManagerCreate(NULL,0);
    if(m) IOHIDManagerSetDeviceMatching(m,(__bridge CFDictionaryRef)@{@"DeviceUsagePage":@1,@"DeviceUsage":@6});
    return m;
}
#import "Names.h"
static NSDictionary *deskScopes(IOHIDDeviceRef d,TBRole role){
    return nameScopes(role==TB_INTERNAL,deskProp(d,@"Product"),deskProp(d,@"Transport"),
                      deskNumber(d,@"VendorID"),deskNumber(d,@"ProductID"),
                      deskProp(d,@"SerialNumber"),deskProp(d,@"LocationID"));
}
static NSDictionary *deskProfiles;
static NSDictionary *deskList(void){
    deskProfiles=@{};
    IOHIDManagerRef m=deskCreate();
    if(!m)return @{};
    NSSet *set=CFBridgingRelease(IOHIDManagerCopyDevices(m));
    NSMutableDictionary *profiles=[NSMutableDictionary dictionary];
    NSMutableDictionary *rows=[NSMutableDictionary dictionary];
    for(id obj in set){
        IOHIDDeviceRef d=(__bridge IOHIDDeviceRef)obj;
        TBRole role=deskRole(d);
        NSNumber *key=deskID(d);
        if(!key || role==TB_OTHER)continue;
        NSString *name=deskProp(d,@"Product");
        if(role==TB_INTERNAL)name=@"Mac 内置键盘";
        else if([name localizedCaseInsensitiveContainsString:@"receiver"])name=[name stringByAppendingString:@"（接收器接口）"];
        NSDictionary *scopes=deskScopes(d,role);
        NSUserDefaults *prefs=NSUserDefaults.standardUserDefaults;
        NSString *scope=activeScope(scopes,prefs);
        NSString *alias=[prefs stringForKey:scopes[scope]];
        NSString *port=scopes[@"接口"]?[NSString stringWithFormat:@" · 端口 %X",(unsigned)deskNumber(d,@"LocationID")]:@"";
        NSString *detail=[NSString stringWithFormat:@"%@ · %@%@ · #%llX",name,deskProp(d,@"Transport"),port,key.unsignedLongLongValue];
        NSString *title=alias.length?[NSString stringWithFormat:@"%@〔%@〕 · %@",alias,scope,name]:name;
        profiles[key]=@{@"scopes":scopes,@"detail":detail,@"title":title};
        rows[key]=title;
    }
    for(NSNumber *key in profiles){
        NSString *title=profiles[key][@"title"];
        for(NSNumber *other in profiles){
            if(![key isEqual:other] && [title isEqual:profiles[other][@"title"]]){
                rows[key]=[NSString stringWithFormat:@"%@ · #%llX",title,key.unsignedLongLongValue];break;
            }
        }
    }
    deskProfiles=[profiles copy];
    CFRelease(m);return rows;
}
static void deskInput(void *ctx,IOReturn result,void *sender,IOHIDValueRef value){
    DeskLock *l=ctx;
    (void)sender; if(!l || !l->dev)return;
    if(result!=kIOReturnSuccess || !value){rescue=true;return;}
    IOHIDElementRef e=IOHIDValueGetElement(value);
    if(IOHIDElementGetUsagePage(e)==7 && deskChord(&l->mask,IOHIDElementGetUsage(e),IOHIDValueGetIntegerValue(value)!=0))
        rescue=true;
}
static NSString *deskStart(void){
    if(deskEngaged() || !selection.count || selection.count>64)return @"请先选择键盘";
    deskManager=deskCreate();
    if(!deskManager)return @"无法枚举键盘";
    IOHIDManagerRegisterDeviceRemovalCallback(deskManager,deskRemoval,NULL);
    IOHIDManagerScheduleWithRunLoop(deskManager,CFRunLoopGetMain(),kCFRunLoopCommonModes);
    deskOriginal=IOHIDManagerCopyDevices(deskManager);
    NSString *failure=@"设备发生变化，请重新选择";
    if(!deskIntact()){deskStop();return failure;}
    NSMutableArray *names=[NSMutableArray array];
    for(id obj in (__bridge NSSet *)deskOriginal){
        IOHIDDeviceRef d=(__bridge IOHIDDeviceRef)obj;
        NSNumber *key=deskID(d);
        if(!key || ![selection containsObject:key])continue;
        TBRole role=deskRole(d);
        if(role==TB_OTHER || lockCount>=64)break;
        IOHIDDeviceRef local=IOHIDDeviceCreate(NULL,IOHIDDeviceGetService(d));
        if(!local)break;
        if(![key isEqual:deskID(local)] || deskRole(local)!=role){CFRelease(local);break;}
        IOReturn r=IOHIDDeviceOpen(local,kIOHIDOptionsTypeSeizeDevice);
        if(r!=kIOReturnSuccess){
            CFRelease(local);
            if(r==kIOReturnNotPermitted){failure=@"系统拒绝访问，请检查输入监控（0xe00002e2）";break;}
            if(r==kIOReturnNotPrivileged){failure=@"服务缺少独占权限（0xe00002c1）";break;}
            failure=[NSString stringWithFormat:@"无法独占键盘（0x%08x）",(unsigned)r];break;
        }
        DeskLock *l=&locks[lockCount++];l->dev=local;
        NSArray *elements=CFBridgingRelease(IOHIDDeviceCopyMatchingElements(local,NULL,0));
        unsigned keys=0;
        for(id item in elements){
            IOHIDElementRef e=(__bridge IOHIDElementRef)item;
            if(IOHIDElementGetUsagePage(e)==7 && IOHIDElementGetType(e)<=kIOHIDElementTypeInput_ScanCodes)
                keys|=deskBit(IOHIDElementGetUsage(e));
        }
        if(keys!=7){deskStop();return @"无法确认紧急解锁键，已取消屏蔽";}
        NSMutableArray *matches=[NSMutableArray array];
        for(NSNumber *u in @[@224,@226,@41])
            [matches addObject:@{@"UsagePage":@7,@"Usage":u}];
        IOHIDDeviceSetInputValueMatchingMultiple(local,(__bridge CFArrayRef)matches);
        IOHIDDeviceRegisterInputValueCallback(local,deskInput,l);
        IOHIDDeviceScheduleWithRunLoop(local,CFRunLoopGetMain(),kCFRunLoopCommonModes);
        [names addObject:deskProfiles[key][@"title"] ?: (role==TB_INTERNAL?@"Mac 内置键盘":deskProp(d,@"Product"))];
    }
    if(lockCount!=selection.count || !deskIntact()){deskStop();return failure;}
    deskLabel=[names componentsJoinedByString:@"、"];
    return nil;
}
#endif
