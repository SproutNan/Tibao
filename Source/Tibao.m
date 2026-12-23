// Tibao · a local, non-replaying menu bar keyboard filter for macOS 12+.
#import <Cocoa/Cocoa.h>
#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>
#import <QuartzCore/QuartzCore.h>
#include <time.h>
#include "Guard.h"
#include "Observe.h"
#include "Hold.h"
#include "KeyMap.h"
#include "Desk.h"
#import "Service.h"

static TBState state;
static TBObserve watch;
static TBHold pressure;
static unsigned heldPairHits,heldGroupHits;
static bool holdProtection, pairProtection;
static CFMachPortRef tap;
static CFRunLoopSourceRef source;
static bool suspended, secure, userStopped;
static BOOL protectionWanted(void){
    return ![NSUserDefaults.standardUserDefaults boolForKey:@"ProtectionPaused"];
}
static uint64_t noticeTime, retryAt;
enum Notice { N_NONE, N_PAW, N_REMIND, N_CONFIRM, N_BACK, N_TEST_END, N_DOWN, N_REPEAT };
static enum Notice notice;

static uint64_t nowMS(void) {
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000ULL;
}
static void forgetHold(uint64_t now) {
    if(pressure.waitMask && state.mode==TB_PAW)tb_mode(&state,TB_LIVE,now);
    tb_hold_clear(&pressure);
}
static unsigned modsFor(CGEventFlags f) {
    return ((f&kCGEventFlagMaskShift)?TB_SHIFT:0) |
           ((f&kCGEventFlagMaskControl)?TB_CTRL:0) |
           ((f&kCGEventFlagMaskAlternate)?TB_OPTION:0) |
           ((f&kCGEventFlagMaskCommand)?TB_CMD:0);
}

// Runs on the same run loop as the menu. Never block, draw, or launch UI here.
static CGEventRef filter(CGEventTapProxy proxy, CGEventType type,
                         CGEventRef event, void *ctx) {
    (void)proxy; (void)ctx;
    uint64_t now=nowMS();
    if (type==kCGEventTapDisabledByTimeout || type==kCGEventTapDisabledByUserInput) {
        tb_stream_reset(&state,now); tb_watch_reset_keys(&watch,now);forgetHold(now);
        if (type==kCGEventTapDisabledByUserInput) userStopped=true;
        else if (tap && !suspended) CGEventTapEnable(tap,true);
        notice=N_DOWN;
        return event;
    }
    if (suspended || secure || userStopped) return event;
    if (watch.on) {
        if(type==kCGEventFlagsChanged)pressure.changed=now;
        if (type==kCGEventKeyDown || type==kCGEventKeyUp) {
            uint64_t t=CGEventGetTimestamp(event)/1000000ULL;
            unsigned key=(unsigned)CGEventGetIntegerValueField(event,kCGKeyboardEventKeycode);
            bool repeat=type==kCGEventKeyDown && CGEventGetIntegerValueField(event,kCGKeyboardEventAutorepeat);
            unsigned flags=modsFor(CGEventGetFlags(event));
            tb_watch_event(&watch,key,type==kCGEventKeyDown,repeat,flags,t?t:now);
            tb_hold_input(&pressure,&state.ignore,key,type==kCGEventKeyDown,repeat,flags,now);
        }
        return event;
    }
    if (state.mode==TB_PAUSED) return event;
    if (type==kCGEventLeftMouseDown || type==kCGEventRightMouseDown ||
        type==kCGEventOtherMouseDown) {
        if (state.confirmUntil) { tb_cancel_confirm(&state); state.protectUntil=now+160; }
        return event;
    }
    // Measure overlaps on the input timeline even when AppKit briefly queues events.
    uint64_t eventMS=CGEventGetTimestamp(event)/1000000ULL;
    if (eventMS && eventMS<=now && now-eventMS<1500) now=eventMS;
    unsigned key=(unsigned)CGEventGetIntegerValueField(event,kCGKeyboardEventKeycode);
    unsigned mods=modsFor(CGEventGetFlags(event));
    if (type==kCGEventFlagsChanged) {
        pressure.changed=now;
        if (key==56 || key==60) {
            bool testing=state.mode==TB_TEST;
            if (tb_shift(&state,(mods&TB_SHIFT)!=0,now)) {
                tb_hold_clear(&pressure);notice=testing ? N_TEST_END : N_BACK;
            }
        } else state.shiftCount=0;
        return event; // never trap a modifier transition
    }
    if (type!=kCGEventKeyDown && type!=kCGEventKeyUp) return event;
    bool down=type==kCGEventKeyDown;
    bool repeat=down && CGEventGetIntegerValueField(event,kCGKeyboardEventAutorepeat);
    if((holdProtection && state.mode==TB_LIVE) || state.mode==TB_TEST)
        tb_hold_input(&pressure,&state.ignore,key,down,repeat,mods,now);
    TBAction action=tb_key(&state,key,down,repeat,mods,now);
    if(!down && pressure.waitMask && tb_hold_released(&pressure,key,NULL)) {
        tb_mode(&state,TB_LIVE,now);notice=N_BACK;
    }
    if (action==TB_TRIPPED) { tb_hold_clear(&pressure);notice=N_PAW; noticeTime=now; }
    if (action==TB_CONFIRM) notice=N_CONFIRM;
    if (action==TB_REPEAT_STOP && !tb_locked(&state)) notice=N_REPEAT;
    if (action==TB_DROP && down && !repeat && tb_locked(&state) &&
        now-noticeTime>2300 && notice==N_NONE) { notice=N_REMIND; noticeTime=now; }
    return action==TB_PASS ? event : NULL;
}
static void disconnectTap(void) {
    if (tap) CGEventTapEnable(tap,false);
    if (source) {
        CFRunLoopRemoveSource(CFRunLoopGetMain(),source,kCFRunLoopCommonModes);
        CFRelease(source); source=NULL;
    }
    if (tap) { CFMachPortInvalidate(tap); CFRelease(tap); tap=NULL; }
    tb_stream_reset(&state,nowMS());forgetHold(nowMS());
}
static bool connectTap(void) {
    if (state.mode==TB_PAUSED || watch.on || deskEngaged() || userStopped || suspended || !AXIsProcessTrusted()) return false;
    if (tap && CFMachPortIsValid(tap) && CGEventTapIsEnabled(tap)) return true;
    disconnectTap();
    CGEventMask mask=CGEventMaskBit(kCGEventKeyDown) | CGEventMaskBit(kCGEventKeyUp)
        | CGEventMaskBit(kCGEventFlagsChanged) | CGEventMaskBit(kCGEventLeftMouseDown)
        | CGEventMaskBit(kCGEventRightMouseDown) | CGEventMaskBit(kCGEventOtherMouseDown);
    tap=CGEventTapCreate(kCGSessionEventTap,kCGHeadInsertEventTap,
                        kCGEventTapOptionDefault,mask,filter,NULL);
    if (!tap) return false;
    source=CFMachPortCreateRunLoopSource(NULL,tap,0);
    if (!source) { disconnectTap(); return false; }
    CFRunLoopAddSource(CFRunLoopGetMain(),source,kCFRunLoopCommonModes);
    CGEventTapEnable(tap,true);
    if (!CGEventTapIsEnabled(tap)) { disconnectTap(); return false; }
    return true;
}
static bool connectObserver(void) {
    if (deskEngaged() || state.mode!=TB_PAUSED || suspended || tap) return false;
    CGEventMask mask=CGEventMaskBit(kCGEventKeyDown)|CGEventMaskBit(kCGEventKeyUp)|CGEventMaskBit(kCGEventFlagsChanged);
    tap=CGEventTapCreate(kCGSessionEventTap,kCGHeadInsertEventTap,kCGEventTapOptionListenOnly,mask,filter,NULL);
    if(!tap) return false;
    source=CFMachPortCreateRunLoopSource(NULL,tap,0);
    if(!source) { disconnectTap();return false; }
    CFRunLoopAddSource(CFRunLoopGetMain(),source,kCFRunLoopCommonModes);
    CGEventTapEnable(tap,true);
    if(!CGEventTapIsEnabled(tap)){disconnectTap();return false;}
    return true;
}
static bool active(void) {
    return tap && !secure && !suspended && !userStopped && state.mode!=TB_PAUSED &&
           CFMachPortIsValid(tap) && CGEventTapIsEnabled(tap);
}
static bool physicalDown(unsigned k) {
    return CGEventSourceKeyState(kCGEventSourceStateHIDSystemState,(CGKeyCode)k);
}
static NSImage *symbol(NSString *name) {
    NSImage *im=[NSImage imageWithSystemSymbolName:name accessibilityDescription:nil];
    im.template=YES;
    return im;
}
static NSTextField *label(NSView *parent, NSRect frame, double size, double weight) {
    NSTextField *field=[NSTextField labelWithString:@""];
    field.frame=frame;
    field.font=[NSFont systemFontOfSize:size weight:weight];
    field.alignment=NSTextAlignmentCenter;
    [parent addSubview:field];
    return field;
}
static NSString *idleText(NSInteger t) {
    if (t==0) return @"关闭";
    if (t<60) return [NSString stringWithFormat:@"%ld 秒",(long)t];
    return [NSString stringWithFormat:@"%ld 分钟",(long)t/60];
}

@interface Tibao : NSObject <NSApplicationDelegate, NSMenuDelegate, NSWindowDelegate> {
    NSStatusItem *item;
    NSMenu *menu;
    NSPanel *hud;
    NSTextField *headline, *detail;
    NSWindow *trial, *choices;
    NSButton *boxes[TB_NKEYS];
    NSView *pages[5];
    NSSegmentedControl *tabs;
    NSTextField *listStatus,*listHint,*pageHint;
    NSTextField *trialTitle, *trialStats, *trialTime;
    NSImageView *trialIcon;
    NSInteger idle, prevIcon;
    uint64_t hideAt, nextPoll, lastUnlock;
    bool readyBefore, showingConfirm;
}
@end

@implementation Tibao
- (void)refreshIcon {
    NSInteger tag=deskEngaged()?(deskUntil?14:12):watch.on?(secure?11:13):state.mode==TB_PAUSED?10:!active()?11:(NSInteger)state.mode;
    if (tag==prevIcon) return;
    prevIcon=tag;
    NSString *name=@"pawprint.fill", *text=@"", *tip=@"缇宝 · 自动识别中";
    if (tag==12 || tag==14) {name=@"keyboard"; text=tag==14?@" 试锁":@" 已屏蔽"; tip=@"点此恢复所有键盘";}
    else if (tag==13) {name=@"eye"; text=@" 观察"; tip=@"只统计潜在误拦，按键正常通过";}
    else if (tag==10) {name=@"pawprint"; tip=@"缇宝 · 待机，点此选择保护模式";}
    else if (tag==11) { name=@"exclamationmark.triangle"; tip=@"缇宝 · 保护未生效"; }
    else if (tb_locked(&state)) { name=@"lock.fill"; text=@" 已锁"; tip=@"缇宝 · 连按三次 Shift 解锁"; }
    else if (tag==TB_TEST) { name=@"keyboard"; text=@" 试踩"; tip=@"缇宝 · 正在测试"; }
    item.button.image=symbol(name);
    if (!item.button.image && [text length]==0) text=@"缇宝";
    item.button.imagePosition=NSImageLeft;
    item.button.title=text;
    item.button.toolTip=tip;
}
- (void)show:(NSString *)title sub:(NSString *)sub duration:(uint64_t)ms {
    if (suspended) return;
    if (!hud) {
        NSRect bounds=NSMakeRect(0,0,350,82);
        hud=[[NSPanel alloc] initWithContentRect:bounds styleMask:NSWindowStyleMaskNonactivatingPanel
            backing:NSBackingStoreBuffered defer:NO];
        hud.opaque=NO;
        hud.backgroundColor=NSColor.clearColor;
        hud.level=NSStatusWindowLevel;
        hud.hasShadow=YES;
        hud.hidesOnDeactivate=NO;
        hud.ignoresMouseEvents=YES;
        hud.collectionBehavior=NSWindowCollectionBehaviorCanJoinAllSpaces |
                               NSWindowCollectionBehaviorFullScreenAuxiliary |
                               NSWindowCollectionBehaviorIgnoresCycle;
        NSVisualEffectView *view=[[NSVisualEffectView alloc] initWithFrame:bounds];
        view.material=NSVisualEffectMaterialHUDWindow;
        view.state=NSVisualEffectStateActive;
        view.blendingMode=NSVisualEffectBlendingModeBehindWindow;
        view.wantsLayer=YES;
        view.layer.cornerRadius=19;
        view.layer.masksToBounds=YES;
        hud.contentView=view;
        headline=label(view,NSMakeRect(8,42,334,23),16,NSFontWeightSemibold);
        detail=label(view,NSMakeRect(6,17,338,19),13,NSFontWeightRegular);
        detail.textColor=NSColor.secondaryLabelColor;
    }
    headline.stringValue=title; detail.stringValue=sub;
    NSRect frame=NSScreen.mainScreen.visibleFrame;
    [hud setFrameOrigin:NSMakePoint(NSMidX(frame)-175,NSMaxY(frame)-112)];
    [hud orderFrontRegardless];
    hideAt=nowMS()+ms;
    showingConfirm=false;
    [self refreshIcon];
}
- (void)hide {
    [hud orderOut:nil]; hideAt=0; showingConfirm=false;
}
- (void)lockedNotice {
    NSString *title=state.mode==TB_PAW?@"疑似猫爪踩键，已锁定":
                    state.mode==TB_IDLE?@"离开自动锁定已生效":@"已锁定普通按键";
    if(pressure.waitMask) [self show:@"检测到多键持续按压" sub:@"松开原先压住的键就会自动恢复" duration:2800];
    else [self show:title sub:@"连按三次 Shift，或点菜单栏的锁解锁" duration:3200];
}
- (void)openSettings:(id)sender {
    (void)sender;
    if (!AXIsProcessTrusted()) {
        NSDictionary *options=@{(__bridge NSString *)kAXTrustedCheckOptionPrompt:@YES};
        AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)options);
    }
    [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:
        @"x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility"]];
}
- (void)reconnect:(id)sender {
    (void)sender; userStopped=false;
    bool ok=connectTap();
    [self refreshIcon];
    if (ok) readyBefore=true;
    else {disconnectTap();retryAt=nowMS()+2000;[self refreshIcon];}
    if (!ok) [self show:@"还没有接入键盘" sub:@"请检查辅助功能权限，必要时退出后重开" duration:3500];
    else if (active()) [self show:@"键盘保护已接入" sub:@"请先在菜单里试踩 15 秒" duration:2800];
}
- (void)inputSettings:(id)sender {
    (void)sender;
    if(!CGPreflightListenEventAccess()) (void)CGRequestListenEventAccess();
    [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:
        @"x-apple.systempreferences:com.apple.preference.security?Privacy_ListenEvent"]];
}
- (void)help:(id)sender {
    (void)sender; [NSApp activateIgnoringOtherApps:YES];
    NSAlert *a=[[NSAlert alloc] init];
    a.messageText=@"缇宝键盘卫士  ·  1.6";
    a.informativeText=@"勾选要屏蔽的键盘，可多选。先试锁 15 秒。在任一键盘上按住左 Control 和左 Option（Alt），再按 Esc，或点菜单恢复全部。所选接口只检测这三个键，其他键盘仅注册此快捷键。睡眠、退出或检测到原键盘移除时也会恢复。\n\n「只观察」用只读方式比较三档规则，不拦截。只统计可能触发锁定的次数，不评估防误发、连发和空闲锁定。\n\n开启自动识别后，保守档检查 45 毫秒内压住的 4 个键。久压保护默认检查三键（0.8 秒），可选邻近双键（1.6 秒）。松开原按键后久压临时锁会自动解除。触发前的按键可能已生效。连按三次 Shift 或用菜单解锁。\n\n「按键白名单」默认只选退格。勾选的键不参与快速重叠、久压、连发限制或防误发。白名单不会解除已有的锁定。\n\n全程本地处理，不记录输入内容，不读取麦克风。自动防猫踩默认常驻。屏蔽或观察结束后恢复自动识别。手动暂停会保留到下次主动开启。";
    [a addButtonWithTitle:@"知道了"];[a runModal];
}
- (void)standby {
    if(watch.on){watch.on=false;tb_watch_reset_keys(&watch,nowMS());}
    notice=N_NONE; userStopped=false; [self hide];
    tb_mode(&state,TB_PAUSED,nowMS());disconnectTap();
}
// Temporary modes never write the user's persistent pause preference.
- (void)restoreProtection {
    if(suspended || watch.on || deskEngaged() || state.mode!=TB_PAUSED || !protectionWanted())return;
    uint64_t now=nowMS();
    tb_mode(&state,TB_LIVE,now);
    lastUnlock=now;nextPoll=0;retryAt=0;
    secure=IsSecureEventInputEnabled();
    if(!secure && !userStopped){
        if(connectTap()){readyBefore=true;NSLog(@"Tibao: automatic protection connected");}
        retryAt=now+2000;
    }
    [self refreshIcon];
}
- (NSString *)protectionStatus {
    if(state.mode==TB_PAUSED)return @"自动防猫踩已暂停";
    if(active())return @"自动防猫踩已开启";
    if(secure)return @"安全输入期间暂停识别";
    if(!AXIsProcessTrusted())return @"请在辅助功能中允许缇宝";
    return @"自动防猫踩尚未接入";
}
- (void)leaveDesk:(id)sender {
    (void)sender;
    bool ok=remoteStop();[self restoreProtection];[self refreshIcon];
    [self show:ok?@"已恢复所有键盘":@"请检查键盘"
        sub:ok?[self protectionStatus]:@"释放设备时出错，请退出缇宝并检查" duration:3100];
}
- (void)renameKeyboard:(NSMenuItem *)sender {
    NSNumber *device=sender.representedObject;
    NSDictionary *profile=deskProfiles[device], *scopes=profile[@"scopes"];
    if(!scopes.count || deskEngaged())return;
    NSUserDefaults *prefs=NSUserDefaults.standardUserDefaults;
    NSAlert *alert=[NSAlert new];
    alert.messageText=@"设置键盘昵称";
    NSString *hint=scopes[@"型号"]?@"同型号共用昵称。":@"重连后按设备恢复昵称。";
    if(scopes[@"接口"])hint=@"同型号共用昵称。当前 USB 端口可另起昵称，优先显示。";
    alert.informativeText=[NSString stringWithFormat:@"%@\n\n%@留空可清除。每项最多 24 个字符。",profile[@"detail"],hint];
    NSArray *order=scopes[@"接口"]?@[@"型号",@"接口"]:scopes.allKeys;
    NSView *form=[[NSView alloc] initWithFrame:NSMakeRect(0,0,340,order.count*38)];
    NSMutableDictionary *fields=[NSMutableDictionary dictionary];
    for(NSUInteger i=0;i<order.count;i++){
        NSString *scope=order[i];CGFloat y=(order.count-i-1)*38;
        NSTextField *caption=[NSTextField labelWithString:[scope stringByAppendingString:@"昵称"]];
        caption.frame=NSMakeRect(0,y+5,76,22);[form addSubview:caption];
        NSTextField *input=[[NSTextField alloc] initWithFrame:NSMakeRect(78,y+4,260,25)];
        input.placeholderString=[scope isEqual:@"接口"]?@"仅此接口，例如「家里」":@"例如「书桌键盘」";
        input.stringValue=[prefs stringForKey:scopes[scope]]?:@"";
        [form addSubview:input];fields[scope]=input;
    }
    alert.accessoryView=form;
    [alert addButtonWithTitle:@"保存"];[alert addButtonWithTitle:@"取消"];
    alert.window.initialFirstResponder=fields[order.firstObject];
    [NSApp activateIgnoringOtherApps:YES];
    while([alert runModal]==NSAlertFirstButtonReturn){
        BOOL valid=YES;
        for(NSTextField *f in fields.allValues){
            NSString *v=f.stringValue;
            if(v.length>24 || [v rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location!=NSNotFound)valid=NO;
        }
        if(!valid){alert.messageText=@"请使用 24 个字符以内的单行昵称";NSBeep();continue;}
        for(NSString *scope in order)saveAlias(prefs,scopes[scope],[fields[scope] stringValue]);
        [self show:@"键盘昵称已保存" sub:@"重新打开爪印菜单即可查看" duration:1800];
        break;
    }
}
- (void)chooseDevice:(NSMenuItem *)sender {
    if(deskEngaged())return;
    NSNumber *key=sender.representedObject;
    if([selection containsObject:key])[selection removeObject:key];
    else [selection addObject:key];
}
- (void)setupLock:(NSMenuItem *)sender {
    if(deskEngaged())return;
    SMAppService *svc=lockService();
    NSError *e=nil;
    deskError=nil;
    if(sender.tag==2){
        if(![svc unregisterAndReturnError:&e])deskError=e.localizedDescription;
    }else{
        if(svc.status==SMAppServiceStatusNotRegistered || svc.status==SMAppServiceStatusNotFound){
            if(![svc registerAndReturnError:&e])deskError=[NSString stringWithFormat:@"注册失败（%ld）%@",(long)e.code,e.localizedDescription];
        }
        if(svc.status==SMAppServiceStatusRequiresApproval)[SMAppService openSystemSettingsLoginItems];
    }
    if(deskError)[self show:@"服务设置失败" sub:deskError duration:6000];
}
- (void)enterDesk:(NSMenuItem *)sender {
    if(deskEngaged() || state.mode==TB_TEST || tb_locked(&state) || suspended) return;
    [self standby];
    NSString *err=remoteStart(sender.tag==15);
    deskError=err;
    if(err){
        [self restoreProtection];[self refreshIcon];
        [self show:@"未屏蔽键盘" sub:err duration:5200]; return;
    }
    bool quick=sender.tag==15;
    nextPoll=0;deskUntil=quick?nowMS()+15000:0;
    [self refreshIcon];
    [self show:quick?@"试锁 15 秒":@"已屏蔽所选键盘"
        sub:@"在任一键盘按左 Ctrl + 左 Option + Esc 恢复" duration:5000];
}
- (NSString *)counts {
    return [NSString stringWithFormat:@"保守 %u 次   ·   标准 %u 次   ·   灵敏 %u 次",
        watch.profiles[0].testHits,watch.profiles[1].testHits,watch.profiles[2].testHits];
}
- (void)stopWatch:(id)sender {
    (void)sender; [self standby];[self restoreProtection];[self refreshIcon];
    [self show:[NSString stringWithFormat:@"观察结束  ·  久压 %u 次",heldPairHits+heldGroupHits] sub:[self counts] duration:4900];
}
- (void)startWatch:(id)sender {
    (void)sender;
    if (deskEngaged() || tb_locked(&state) || state.mode==TB_TEST || suspended) return;
    [self standby];
    if(secure){[self restoreProtection];[self show:@"安全输入中，未开始观察" sub:@"退出密码输入界面后再试" duration:3400];return;}
    if(!connectObserver()){
        [self restoreProtection];[self refreshIcon];
        [self show:@"未能开始观察" sub:@"请在菜单检查输入监控权限，重开后再试" duration:3800];return;
    }
    heldPairHits=heldGroupHits=0;tb_watch_begin(&watch,nowMS());tb_watch_list(&watch,state.ignore);[self refreshIcon];
    [self show:@"只观察 10 分钟" sub:@"正常打字或截图即可，按键全部通过" duration:3500];
}
- (void)screenOff:(NSNotification *)note {
    (void)note;
    if(deskEngaged()){remoteStop();[self hide];[self restoreProtection];[self refreshIcon];}
}
- (void)displayChoices {
    unsigned counts[5]={0};
    for (unsigned i=0;i<sizeof(tb_rows)/sizeof(tb_rows[0]);i++) {
        const TBPickRow *row=&tb_rows[i];
        for(unsigned j=0;j<row->count;j++){
            unsigned key=row->keys[j].code;
            bool on=tb_ignored(&state.ignore,key);
            boxes[key].state=on;
            counts[row->page]+=on;
        }
    }
    NSString *names[]={@"常用键",@"字母与符号",@"功能键",@"数字小键盘",@"其他布局"};
    for(NSInteger p=0;p<5;p++) {
        NSString *title=counts[p]?[NSString stringWithFormat:@"%@  %u",names[p],counts[p]]:names[p];
        [tabs setLabel:title forSegment:p];
    }
    listStatus.stringValue=[NSString stringWithFormat:@"已保存  ·  共 %u 个键",tb_choice_count(&state.ignore)];
    bool skips=tb_ignored(&state.ignore,36) || tb_ignored(&state.ignore,76) ||
               tb_ignored(&state.ignore,12) || tb_ignored(&state.ignore,13);
    listHint.stringValue=skips?@"注意，勾选的回车、Q 或 W 也会跳过对应的回车、⌘Q 或 ⌘W 防误发确认。":
        tb_ignored(&state.ignore,51)?@"退格可持续删除，缇宝踩住它时也一样。需要完全屏蔽内置键盘时，请勾选并屏蔽内置键盘。":
        @"勾选后立即生效。已按住的键请先松开再试。清空后，所有普通键都按原规则检测。";
}
- (void)saveList:(TBWhitelist)next {
    if (memcmp(&next,&state.ignore,sizeof next)==0) return;
    tb_apply_list(&state,next);
    tb_hold_apply_list(&pressure,&next,nowMS());
    [NSUserDefaults.standardUserDefaults setObject:[NSData dataWithBytes:next.bits length:sizeof next.bits]
                                             forKey:@"WhitelistV1"];
    // Keep the previous counts in the 10-minute observation; apply the new
    // policy to subsequent key downs, including in all three shadow profiles.
    if (watch.on) tb_watch_list(&watch,next);
    [self displayChoices];
}
- (void)checkKey:(NSButton *)sender {
    TBWhitelist next=state.ignore;
    tb_choose(&next,(unsigned)sender.tag,sender.state==1);
    [self saveList:next];
}
- (void)resetKeys:(id)sender { (void)sender; [self saveList:tb_default_list()]; }
- (void)clearKeys:(id)sender { (void)sender; [self saveList:(TBWhitelist){0}]; }
- (void)doneKeys:(id)sender {
    (void)sender;
    [choices orderOut:nil];
    if (NSApp.isActive && state.mode!=TB_TEST) [NSApp deactivate];
}
- (void)switchPage:(id)sender {
    (void)sender;
    NSInteger selected=tabs.selectedSegment;
    if(selected<0 || selected>=5) return;
    for(NSInteger i=0;i<5;i++) [pages[i] setHidden:(selected!=i)];
    NSString *notes[]={
        @"MacBook 上标有 delete 的键是 ⌫ 退格。向前删除是独立键位。",
        @"按美式 QWERTY 键位排列，同一个键的大小写和符号共享设置。",
        @"仅处理作为 F1 至 F20 发送的按键。亮度、音量等系统操作由 macOS 处理。",
        @"外接键盘的数字小键盘与主键区独立设置。",
        @"适用于部分 ISO 和日文 JIS 键盘。具体键位取决于系统布局。"};
    pageHint.stringValue=notes[selected];
}
- (void)showKeys:(id)sender {
    (void)sender;
    if (!choices) {
        choices=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,716,410)
             styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable
             backing:NSBackingStoreBuffered defer:NO];
        choices.title=@"缇宝  ·  按键白名单"; choices.releasedWhenClosed=NO;
        choices.delegate=self;
        NSView *root=choices.contentView;
        NSTextField *heading=label(root,NSMakeRect(28,362,640,28),20,NSFontWeightSemibold);
        heading.alignment=NSTextAlignmentLeft;
        heading.stringValue=@"自动识别时，忽略哪些键？";
        NSTextField *lead=label(root,NSMakeRect(28,332,666,23),13,NSFontWeightRegular);
        lead.alignment=NSTextAlignmentLeft;
        lead.stringValue=@"勾选的键不参与快速重叠、多键久压或单键连发限制。键盘已锁定或试踩时，仍会拦截。";
        tabs=[NSSegmentedControl segmentedControlWithLabels:@[@"常用键",@"字母与符号",@"功能键",@"数字小键盘",@"其他布局"]
                trackingMode:NSSegmentSwitchTrackingSelectOne target:self action:@selector(switchPage:)];
        tabs.frame=NSMakeRect(24,287,668,34);
        [root addSubview:tabs]; tabs.selectedSegment=0;
        for(unsigned p=0;p<5;p++){
            pages[p]=[[NSView alloc] initWithFrame:NSMakeRect(26,139,664,137)];
            [root addSubview:pages[p]];
        }
        for(unsigned i=0;i<sizeof(tb_rows)/sizeof(tb_rows[0]);i++){
            const TBPickRow *row=&tb_rows[i];
            double step=660.0/row->columns;
            for(unsigned j=0;j<row->count;j++){
                unsigned k=row->keys[j].code;
                NSString *title=[NSString stringWithUTF8String:row->keys[j].name];
                NSButton *b=[NSButton checkboxWithTitle:title target:self action:@selector(checkKey:)];
                b.tag=k;
                b.frame=NSMakeRect(2+j*step,107.0-34.0*row->row,step-1,24);
                b.toolTip=[NSString stringWithFormat:@"%@  ·  macOS 键码 %u",title,k];
                [pages[row->page] addSubview:b]; boxes[k]=b;
            }
        }
        pageHint=label(root,NSMakeRect(28,108,660,20),12,NSFontWeightRegular);
        pageHint.alignment=NSTextAlignmentLeft; pageHint.textColor=NSColor.secondaryLabelColor;
        listHint=label(root,NSMakeRect(28,81,664,22),13,NSFontWeightMedium);
        listHint.alignment=NSTextAlignmentLeft;
        listStatus=label(root,NSMakeRect(348,26,218,21),13,NSFontWeightRegular);
        listStatus.textColor=NSColor.secondaryLabelColor;
        NSButton *reset=[NSButton buttonWithTitle:@"恢复默认（仅退格）" target:self action:@selector(resetKeys:)];
        NSButton *clear=[NSButton buttonWithTitle:@"全部清空" target:self action:@selector(clearKeys:)];
        NSButton *done=[NSButton buttonWithTitle:@"完成" target:self action:@selector(doneKeys:)];
        reset.frame=NSMakeRect(20,18,168,36); clear.frame=NSMakeRect(192,18,108,36);
        done.frame=NSMakeRect(580,18,114,36);
        [root addSubview:reset]; [root addSubview:clear]; [root addSubview:done];
        [choices center]; [self switchPage:nil];
    }
    [self displayChoices];
    [NSApp activateIgnoringOtherApps:YES];
    [choices makeKeyAndOrderFront:nil];
}
- (void)startTrial:(id)sender {
    (void)sender;
    if (!active() || state.mode!=TB_LIVE) return;
    if (!trial) {
        trial=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,430,270)
            styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable
            backing:NSBackingStoreBuffered defer:NO];
        trial.title=@"缇宝  ·  试踩键盘";
        trial.releasedWhenClosed=NO;
        trial.delegate=self;
        NSView *root=trial.contentView;
        trialIcon=[[NSImageView alloc] initWithFrame:NSMakeRect(195,200,40,40)];
        trialIcon.imageScaling=NSImageScaleProportionallyUpOrDown;
        [root addSubview:trialIcon];
        trialTitle=label(root,NSMakeRect(10,160,410,29),20,NSFontWeightSemibold);
        label(root,NSMakeRect(8,130,414,22),14,NSFontWeightRegular).stringValue=
            @"先正常打字，再用四根手指同时按下 A、S、D、F。";
        trialStats=label(root,NSMakeRect(10,95,410,22),14,NSFontWeightMedium);
        trialTime=label(root,NSMakeRect(5,66,420,20),13,NSFontWeightRegular);
        trialTime.textColor=NSColor.secondaryLabelColor;
        NSButton *end=[NSButton buttonWithTitle:@"结束试踩" target:self action:@selector(endTrial:)];
        end.frame=NSMakeRect(155,16,120,36);
        [root addSubview:end];
        [trial center];
    }
    [self hide]; notice=N_NONE;
    tb_hold_clear(&pressure);tb_mode(&state,TB_TEST,nowMS());
    [self refreshIcon];
    [self updateTrial];
    [NSApp activateIgnoringOtherApps:YES];
    [trial makeKeyAndOrderFront:nil];
}
- (void)updateTrial {
    uint64_t now=nowMS();
    unsigned seconds=now<state.testEnd ? (unsigned)((state.testEnd-now+999)/1000):0;
    trialIcon.image=symbol(state.testHits?@"checkmark.circle.fill":@"pawprint.fill");
    trialIcon.contentTintColor=state.testHits?NSColor.systemGreenColor:NSColor.controlAccentColor;
    trialTitle.stringValue=state.testHits?@"检测到了疑似踩键":@"试试缇宝的爪子";
    trialStats.stringValue=[NSString stringWithFormat:@"检测 %u 次    ·    白名单忽略 %u 次    ·    疑似踩键 %u 次",
        state.testPresses,state.testIgnored,state.testHits];
    trialTime.stringValue=[NSString stringWithFormat:@"试踩期间拦截普通按键    ·    %u 秒后结束",seconds];
}
- (void)endTrial:(id)sender {
    (void)sender; notice=N_NONE;
    tb_hold_clear(&pressure);if (state.mode==TB_TEST) tb_mode(&state,TB_LIVE,nowMS());
    [trial orderOut:nil];
    if (NSApp.isActive && !choices.isVisible) [NSApp deactivate];
    lastUnlock=nowMS();
    [self refreshIcon];
    if (active()) [self show:@"试踩结束，已恢复自动识别"
        sub:[NSString stringWithFormat:@"检测 %u 次，忽略 %u 次，疑似踩键 %u 次",state.testPresses,state.testIgnored,state.testHits] duration:3300];
}
- (BOOL)windowShouldClose:(id)sender {
    if (sender==choices) { [self doneKeys:nil]; return NO; }
    if (sender==trial) { [self endTrial:nil]; return NO; }
    return YES;
}
- (void)changeLock:(id)sender {
    (void)sender; notice=N_NONE;
    tb_hold_clear(&pressure);
    if (tb_locked(&state)) {
        tb_mode(&state,TB_LIVE,nowMS());
        lastUnlock=nowMS();
        [self show:@"键盘已解锁" sub:@"已恢复自动识别" duration:1500];
    } else if (active() && state.mode==TB_LIVE) {
        tb_mode(&state,TB_MANUAL,nowMS());
        noticeTime=nowMS(); [self lockedNotice];
    }
    [self refreshIcon];
}
- (void)togglePause:(id)sender {
    (void)sender;
    if(watch.on || deskEngaged() || state.mode==TB_TEST)return;
    BOOL pause=state.mode!=TB_PAUSED;
    [NSUserDefaults.standardUserDefaults setBool:pause forKey:@"ProtectionPaused"];
    [self standby];
    if(!pause){
        [self restoreProtection];
        if(!AXIsProcessTrusted())[self openSettings:nil];
    }
    [self refreshIcon];
    [self show:[self protectionStatus] sub:pause?@"暂停状态会保留，点爪印可恢复":@"许可生效后将自动接入" duration:2400];
}
- (void)toggleLogin:(id)sender {
    (void)sender;
    SMAppService *login=SMAppService.mainAppService;
    NSError *error=nil;
    if(login.status==SMAppServiceStatusEnabled)[login unregisterAndReturnError:&error];
    else if(login.status!=SMAppServiceStatusRequiresApproval)[login registerAndReturnError:&error];
    if(login.status==SMAppServiceStatusRequiresApproval)[SMAppService openSystemSettingsLoginItems];
    if(error)[self show:@"未能更改登录项" sub:error.localizedDescription duration:4400];
}
- (void)toggleSensitivity:(id)sender {
    NSInteger profile=[(NSMenuItem *)sender tag];
    state.conservative=profile==0; state.sensitive=profile==2;
    [NSUserDefaults.standardUserDefaults setInteger:profile forKey:@"Profile11"];
}
- (void)toggleConfirm:(id)sender {
    (void)sender; state.confirm=!state.confirm; tb_cancel_confirm(&state);
    [NSUserDefaults.standardUserDefaults setBool:state.confirm forKey:@"Confirm"];
    if (state.confirm) [self show:@"已开启防误发" sub:@"停打 5 秒后，回车、⌘W、⌘Q 需按两次" duration:3100];
}
- (void)toggleHolds:(id)sender {
    (void)sender;holdProtection=!holdProtection;tb_hold_clear(&pressure);
    [NSUserDefaults.standardUserDefaults setBool:!holdProtection forKey:@"SkipSustained"];
    if(holdProtection)[self show:@"已开启多键久压保护" sub:pairProtection?@"三键稳定 0.8 秒，或相邻两键稳定 1.6 秒":@"三个或更多普通键稳定压住 0.8 秒时触发" duration:3100];
}
- (void)togglePair:(id)sender {
    (void)sender;pairProtection=!pairProtection;tb_hold_clear(&pressure);
    [NSUserDefaults.standardUserDefaults setBool:pairProtection forKey:@"IncludePair"];
    if(pairProtection)[self show:@"已加入相邻双键久压" sub:@"两个邻近的普通键稳定压住 1.6 秒时触发" duration:3000];
}
- (void)toggleRepeat:(id)sender {
    (void)sender; state.limitRepeat=!state.limitRepeat;
    [NSUserDefaults.standardUserDefaults setBool:state.limitRepeat forKey:@"LimitRepeat"];
    if (state.limitRepeat) [self show:@"已开启防长按" sub:@"停打 5 秒后，首次按住文字键不会连发" duration:3000];
}
- (void)setIdle:(NSMenuItem *)sender {
    idle=sender.tag;
    [NSUserDefaults.standardUserDefaults setInteger:idle forKey:@"Idle"];
    lastUnlock=nowMS();
}
- (void)quit:(id)sender {
    (void)sender; remoteStop();disconnectTap(); [NSApp terminate:nil];
}
- (NSMenuItem *)add:(NSString *)title action:(SEL)action icon:(NSString *)image {
    NSMenuItem *row=[[NSMenuItem alloc] initWithTitle:title action:action keyEquivalent:@""];
    row.target=self; row.enabled=(action!=NULL);
    if (image) row.image=symbol(image);
    [menu addItem:row]; return row;
}
- (void)menuNeedsUpdate:(NSMenu *)m {
    if (m!=menu) return;
    [m removeAllItems];
    bool ok=active(), locked=tb_locked(&state);
    NSString *caption=@"缇宝  ·  自动防猫踩已开启";
    if (deskEngaged()) caption=[NSString stringWithFormat:@"%@ · %@",deskUntil?@"试锁中":@"已屏蔽",deskLabel];
    else if (watch.on) caption=secure?@"安全输入中，观察暂停":@"只观察  ·  不拦截任何按键";
    else if (state.mode==TB_PAUSED) caption=@"缇宝  ·  自动防猫踩已暂停";
    else if (secure) caption=@"安全输入中，保护暂不可用";
    else if (!ok) caption=[self protectionStatus];
    else if (pressure.waitMask) caption=@"临时锁定  ·  松开原按键自动恢复";
    else if (locked) caption=@"已锁定  ·  连按三次 Shift 解锁";
    else if (state.mode==TB_TEST) caption=@"缇宝  ·  试踩中";
    [self add:caption action:NULL icon:nil];
    [m addItem:NSMenuItem.separatorItem];
    if (deskEngaged()) {
        [self add:@"任一键盘上按左 Ctrl + 左 Option (Alt) + Esc 解锁" action:NULL icon:nil];
        [self add:@"恢复所有键盘" action:@selector(leaveDesk:) icon:@"lock.open"];
    } else if(watch.on) {
        [self add:[self counts] action:NULL icon:nil];
        [self add:@"结束观察" action:@selector(stopWatch:) icon:@"stop.circle"];
    } else if (!locked && state.mode!=TB_TEST) {
        SMAppServiceStatus status=lockService().status;
        if(deskError)[self add:[@"上次错误 · " stringByAppendingString:deskError] action:NULL icon:nil];
        if(status!=SMAppServiceStatusEnabled)
            [self add:status==SMAppServiceStatusRequiresApproval?@"在登录项与扩展中允许锁键服务…":@"启用锁键服务…" action:@selector(setupLock:) icon:@"gearshape"];
        else [self add:@"锁键服务已获批准" action:NULL icon:@"checkmark.circle"];
        if(status==SMAppServiceStatusEnabled || status==SMAppServiceStatusRequiresApproval)
            [self add:@"注销锁键服务" action:@selector(setupLock:) icon:nil].tag=2;
        NSDictionary *devices=deskList();
        if(!selection)selection=[NSMutableSet set];
        [selection intersectSet:[NSSet setWithArray:devices.allKeys]];
        [self add:devices.count?@"选择要屏蔽的键盘（可多选）":@"未发现可独立屏蔽的键盘" action:NULL icon:nil];
        NSMenu *rename=[NSMenu new];
        for(NSNumber *key in [devices.allKeys sortedArrayUsingSelector:@selector(compare:)]){
            NSMenuItem *row=[self add:devices[key] action:@selector(chooseDevice:) icon:nil];
            row.representedObject=key;
            row.toolTip=deskProfiles[key][@"detail"];
            NSMenuItem *edit=[rename addItemWithTitle:devices[key] action:@selector(renameKeyboard:) keyEquivalent:@""];
            edit.target=self;edit.representedObject=key;edit.toolTip=row.toolTip;
            row.state=[selection containsObject:key]?NSControlStateValueOn:NSControlStateValueOff;
        }
        if(devices.count){
            NSMenuItem *nick=[self add:@"设置键盘昵称" action:NULL icon:@"pencil"];
            nick.submenu=rename;nick.enabled=YES;
        }
        [self add:@"左 Ctrl + 左 Option (Alt) + Esc 恢复全部" action:NULL icon:nil];
        NSMenuItem *trialLock=[self add:@"试锁所选键盘 15 秒" action:@selector(enterDesk:) icon:@"timer"];
        trialLock.tag=15; trialLock.enabled=selection.count>0;
        [self add:[NSString stringWithFormat:@"屏蔽所选键盘（%lu）",(unsigned long)selection.count] action:@selector(enterDesk:) icon:@"lock"].enabled=selection.count>0;
        [m addItem:NSMenuItem.separatorItem];
        [self add:@"只观察 10 分钟" action:@selector(startWatch:) icon:@"eye"];
        [self add:@"输入监控设置…" action:@selector(inputSettings:) icon:@"gearshape"];
    }
    if (!deskEngaged() && watch.hasData && !locked && state.mode!=TB_TEST) {
        [self add:[NSString stringWithFormat:@"观察  ·  检测 %u 次，忽略 %u 次",watch.profiles[0].testPresses,watch.profiles[0].testIgnored] action:NULL icon:nil];
        if(!watch.on) [self add:[self counts] action:NULL icon:nil];
        [self add:[NSString stringWithFormat:@"久压  ·  相邻双键 %u 次，三键及以上 %u 次",heldPairHits,heldGroupHits] action:NULL icon:nil];
    }
    if (deskEngaged() || watch.on) {
        // Never show mutually incompatible modes while dedicated protection is on.
    } else if (state.mode==TB_TEST) {
        [self add:@"结束试踩" action:@selector(endTrial:) icon:@"stop.circle"];
    } else if (state.mode==TB_PAUSED) {
        [m addItem:NSMenuItem.separatorItem];
        [self add:@"恢复自动防猫踩（所有键盘）" action:@selector(togglePause:) icon:@"play.fill"];
    } else if (!ok) {
        if (!secure) {
            [self add:@"打开辅助功能设置…" action:@selector(openSettings:) icon:@"gearshape"];
            [self add:@"重新连接键盘" action:@selector(reconnect:) icon:@"arrow.clockwise"];
        }
        if (locked) [self add:@"取消锁定" action:@selector(changeLock:) icon:@"lock.open"];
        [self add:@"暂停自动防猫踩" action:@selector(togglePause:) icon:@"pause.circle"];
    } else {
        [self add:locked?@"解锁键盘":@"立即锁定所有键盘" action:@selector(changeLock:)
            icon:locked?@"lock.open":@"lock.fill"];
        if (!locked) {
            [self add:@"试踩 15 秒…" action:@selector(startTrial:) icon:@"keyboard"];
            [m addItem:NSMenuItem.separatorItem];
            NSMenuItem *row=[self add:[NSString stringWithFormat:@"空闲自动锁定  ·  %@",idleText(idle)] action:NULL icon:@"timer"];
            NSMenu *sub=[[NSMenu alloc] initWithTitle:@"空闲自动锁定"];
            NSInteger times[]={0,30,60,180,300};
            for (unsigned i=0;i<5;i++) {
                NSMenuItem *v=[[NSMenuItem alloc] initWithTitle:idleText(times[i]) action:@selector(setIdle:) keyEquivalent:@""];
                v.target=self; v.tag=times[i]; v.state=(times[i]==idle); [sub addItem:v];
            }
            row.submenu=sub; row.enabled=YES;
            NSInteger selected=state.conservative?0:state.sensitive?2:1;
            NSString *names[]={@"保守  ·  四键",@"标准  ·  邻近三键",@"灵敏  ·  相邻双键"};
            NSMenuItem *profile=[self add:[NSString stringWithFormat:@"识别灵敏度  ·  %@",names[selected]] action:NULL icon:@"slider.horizontal.3"];
            NSMenu *profiles=[[NSMenu alloc] initWithTitle:@"识别灵敏度"];
            for(NSInteger i=0;i<3;i++){
                NSMenuItem *it=[[NSMenuItem alloc] initWithTitle:names[i] action:@selector(toggleSensitivity:) keyEquivalent:@""];
                it.target=self;it.tag=i;it.state=i==selected;[profiles addItem:it];
            }
            profile.submenu=profiles;profile.enabled=YES;
            [self add:@"多键久压保护" action:@selector(toggleHolds:) icon:nil].state=holdProtection;
            if(holdProtection)[self add:@"同时保护相邻双键久压" action:@selector(togglePair:) icon:nil].state=pairProtection;
            [self add:@"防误发  ·  回车、⌘W、⌘Q" action:@selector(toggleConfirm:) icon:nil].state=state.confirm;
            [self add:@"防长按  ·  空闲后限制连发" action:@selector(toggleRepeat:) icon:nil].state=state.limitRepeat;
            [m addItem:NSMenuItem.separatorItem];
            [self add:@"暂停自动防猫踩" action:@selector(togglePause:) icon:@"pause.circle"];
        }
    }
    [m addItem:NSMenuItem.separatorItem];
    [self add:[NSString stringWithFormat:@"按键白名单  ·  %u 个…",tb_choice_count(&state.ignore)]
        action:@selector(showKeys:) icon:@"checklist"];
    SMAppServiceStatus login=SMAppService.mainAppService.status;
    [self add:login==SMAppServiceStatusRequiresApproval?@"登录时启动（待批准）…":@"登录时启动" action:@selector(toggleLogin:) icon:nil].state=(login==SMAppServiceStatusEnabled);
    [self add:@"使用说明与隐私…" action:@selector(help:) icon:@"questionmark.circle"];
    [self add:@"退出缇宝" action:@selector(quit:) icon:@"power"];
}
- (void)sessionOut:(NSNotification *)notification {
    (void)notification;
    suspended=true; [self hide]; notice=N_NONE;
    remoteStop();if(watch.on)[self standby];
    if (state.mode==TB_TEST) [self endTrial:nil];
    disconnectTap(); [self refreshIcon];
}
- (void)sessionIn:(NSNotification *)notification {
    (void)notification;
    suspended=false; nextPoll=retryAt=0; lastUnlock=nowMS();
    [self restoreProtection];
    [self tick:nil];
}
- (void)focusChanged:(NSNotification *)notification {
    (void)notification;
    if (state.confirmUntil) { tb_cancel_confirm(&state); state.protectUntil=nowMS()+160; }
}
- (void)tick:(NSTimer *)timer {
    (void)timer;
    uint64_t now=nowMS();
    if (suspended) return;
    if (deskEngaged()) {
        if (rescue || deskDetached || (deskUntil && now>=deskUntil)) {
            [self leaveDesk:nil];
        } else {
            if(now>=nextPoll){remotePulse();nextPoll=now+500;}
            if(hideAt && now>=hideAt)[self hide];
            return;
        }
    }
    if (watch.on && (now>=watch.end || userStopped || !tap || !CFMachPortIsValid(tap) || !CGEventTapIsEnabled(tap))){
        [self stopWatch:nil];
    }
    if (now>=nextPoll) {
        nextPoll=now+500;
        bool wasSecure=secure;
        secure=IsSecureEventInputEnabled();
        if (secure!=wasSecure) {
            tb_stream_reset(&state,now);tb_watch_reset_keys(&watch,now);forgetHold(now); [self hide]; notice=N_NONE;
        }
        if (tap && (userStopped || !CFMachPortIsValid(tap) || !CGEventTapIsEnabled(tap))) disconnectTap();
        if (tap && !watch.on && now>=retryAt) {
            retryAt=now+4000;
            if (!AXIsProcessTrusted()) disconnectTap();
        }
        if (!tap && !secure && !userStopped && state.mode!=TB_PAUSED && now>=retryAt) {
            retryAt=now+2000;
            [self reconnectIfAllowed];
        }
        if (state.mode==TB_LIVE && active() && idle>0 && now>=lastUnlock && now-lastUnlock>=1000*(uint64_t)idle &&
            CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateCombinedSessionState,
                kCGAnyInputEventType)>=(double)idle) {
            tb_hold_clear(&pressure);tb_mode(&state,TB_IDLE,now);
            noticeTime=now; [self lockedNotice];
        }
        [self refreshIcon];
    }
    if (!secure && pressure.waitMask && active() && tb_hold_released(&pressure,255,physicalDown)) {
        tb_mode(&state,TB_LIVE,now);notice=N_BACK;
    }
    if (!secure && pressure.count>=(watch.on || pairProtection?2u:3u) && (watch.on || (active() &&
        ((state.mode==TB_LIVE && holdProtection) || state.mode==TB_TEST)))) {
        unsigned flags=modsFor(CGEventSourceFlagsState(kCGEventSourceStateHIDSystemState));
        int held=tb_hold_poll(&pressure,now,flags,physicalDown);
        if(held && watch.on){
            if(held==2)heldPairHits++;else heldGroupHits++;
        } else if(held && state.mode==TB_TEST && holdProtection && (held==3 || pairProtection)) {
            state.testHits++;
        } else if(held && state.mode==TB_LIVE && (held==3 || pairProtection)) {
            tb_hold_arm(&pressure,physicalDown);
            if(pressure.waitMask) {
                state.trips++;tb_mode(&state,TB_PAW,now);
                notice=N_NONE;noticeTime=now;
                [self lockedNotice];
            }
        }
    }
    if (state.mode==TB_TEST) {
        if (!active() || now>=state.testEnd) [self endTrial:nil];
        else [self updateTrial];
    }
    if (notice!=N_NONE) {
        enum Notice n=notice; notice=N_NONE;
        if (watch.on) { [self refreshIcon]; }
        else if (n==N_TEST_END) [self endTrial:nil];
        else if (n==N_DOWN) {
            [self refreshIcon];
            [self show:active()?@"键盘连接已恢复":@"保护已中断" sub:active()?@"请检查刚才的按键":@"请点菜单栏图标重新连接" duration:3100];
        } else if (active()) {
            if ((n==N_PAW || n==N_REMIND) && tb_locked(&state)) [self lockedNotice];
            if (n==N_BACK) {
                lastUnlock=now;
                [self show:@"键盘已解锁" sub:@"已恢复自动识别" duration:1500];
            }
            if (n==N_REPEAT && state.mode==TB_LIVE)
                [self show:@"已阻止长按连发" sub:@"如需连续输入，请松开再按住" duration:2000];
            if (n==N_CONFIRM && state.confirmUntil>now) {
                [self show:@"已拦住第一次按键" sub:@"如需执行，请在 1.8 秒内松开再按一次" duration:state.confirmUntil-now];
                showingConfirm=true;
            }
        }
    }
    if ((hideAt && now>=hideAt) || (showingConfirm && !state.confirmUntil)) [self hide];
}
- (void)reconnectIfAllowed {
    if (connectTap()) {
        lastUnlock=nowMS();NSLog(@"Tibao: automatic protection reconnected");
        if (tb_locked(&state)) [self lockedNotice];
        else if (!readyBefore) [self show:@"缇宝已就位" sub:@"点菜单栏的爪印，先试踩 15 秒" duration:2800];
        readyBefore=true;
    }
}
- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    (void)notification;
    prevIcon=-1;
    NSUserDefaults *d=NSUserDefaults.standardUserDefaults;
    NSData *saved=[d dataForKey:@"WhitelistV1"];
    tb_apply_list(&state,tb_load_list(saved.bytes,saved.length));
    idle=[d integerForKey:@"Idle"];
    if (idle!=30 && idle!=60 && idle!=180 && idle!=300) idle=0;
    NSInteger prof=[d integerForKey:@"Profile11"];
    state.conservative=prof!=1 && prof!=2;state.sensitive=prof==2;
    state.confirm=[d boolForKey:@"Confirm"];
    state.limitRepeat=[d boolForKey:@"LimitRepeat"];
    holdProtection=![d boolForKey:@"SkipSustained"];pairProtection=[d boolForKey:@"IncludePair"];
    tb_mode(&state,TB_PAUSED,nowMS());
    item=[NSStatusBar.systemStatusBar statusItemWithLength:NSVariableStatusItemLength];
    menu=[[NSMenu alloc] initWithTitle:@"缇宝"];
    menu.delegate=self; menu.autoenablesItems=NO;
    [self menuNeedsUpdate:menu];
    item.menu=menu;
    NSNotificationCenter *nc=NSWorkspace.sharedWorkspace.notificationCenter;
    [nc addObserver:self selector:@selector(sessionOut:) name:NSWorkspaceSessionDidResignActiveNotification object:nil];
    [nc addObserver:self selector:@selector(sessionIn:) name:NSWorkspaceSessionDidBecomeActiveNotification object:nil];
    [nc addObserver:self selector:@selector(sessionOut:) name:NSWorkspaceWillSleepNotification object:nil];
    [nc addObserver:self selector:@selector(screenOff:) name:NSWorkspaceScreensDidSleepNotification object:nil];
    [nc addObserver:self selector:@selector(sessionIn:) name:NSWorkspaceDidWakeNotification object:nil];
    [nc addObserver:self selector:@selector(focusChanged:) name:NSWorkspaceDidActivateApplicationNotification object:nil];
    [self restoreProtection];
    [self refreshIcon];
    [self tick:nil];
    if([NSProcessInfo.processInfo.arguments containsObject:@"--setup-lock-service"])[self setupLock:nil];
    if(!deskError)[self show:[self protectionStatus] sub:active()?@"手动屏蔽结束后自动恢复识别":@"点菜单栏图标查看保护状态" duration:3200];
    NSTimer *timer=[NSTimer timerWithTimeInterval:0.15 target:self selector:@selector(tick:) userInfo:nil repeats:YES];
    timer.tolerance=0.035;
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
}
- (BOOL)applicationShouldHandleReopen:(NSApplication *)app hasVisibleWindows:(BOOL)visible {
    (void)app; (void)visible;
    if (deskEngaged()) [self leaveDesk:nil];
    else if (state.mode==TB_TEST) [trial makeKeyAndOrderFront:nil];
    else if (tb_locked(&state) && active()) [self changeLock:nil];
    else [item.button performClick:nil];
    return NO;
}
- (void)applicationWillTerminate:(NSNotification *)notification {
    (void)notification; remoteStop(); disconnectTap();
}
@end

int main(void) {
    @autoreleasepool {
        if(geteuid()==0)return runService();
        if([NSProcessInfo.processInfo.arguments containsObject:@"--check-lock-service"])return checkServiceStatus();
        NSArray *args=NSProcessInfo.processInfo.arguments;
        if([args containsObject:@"--login-on"] || [args containsObject:@"--login-status"]){
            SMAppService *login=SMAppService.mainAppService;NSError *error=nil;
            if([args containsObject:@"--login-on"] && login.status==SMAppServiceStatusEnabled){
                if(![login unregisterAndReturnError:&error]){NSLog(@"%@",error);return 1;}
            }
            if([args containsObject:@"--login-on"] && (login.status==SMAppServiceStatusNotRegistered || login.status==SMAppServiceStatusNotFound))
                [login registerAndReturnError:&error];
            NSLog(@"Login status %ld %@",(long)login.status,error?:@"");
            return login.status==SMAppServiceStatusEnabled?0:1;
        }
        if([args containsObject:@"--unregister-lock"]){
            NSError *error=nil;
            if(![lockService() unregisterAndReturnError:&error]){NSLog(@"%@",error);return 1;}
            return 0;
        }
        NSApplication *app=[NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyAccessory];
        __attribute__((objc_precise_lifetime)) Tibao *delegate=[Tibao new];
        app.delegate=delegate;
        [app run];
    }
    return 0;
}
